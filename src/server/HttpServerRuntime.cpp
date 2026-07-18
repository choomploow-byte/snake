#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include "server/HttpServerRuntime.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "json/Json.h"
#include "operations/OperationsRuntime.h"
#include "runtime/AsyncRuntime.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace snake::server_runtime {

#ifdef _WIN32

namespace {

constexpr std::size_t kMaxRequestBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaxPendingConnections = 128;

[[noreturn]] void serverError(const SourceLocation& location, const std::string& message) {
    throw SnakeError(ErrorKind::Network, location, message, "network");
}

void requireCount(const std::vector<Value>& args, std::size_t count,
                  const NamedValues& named, const SourceLocation& location,
                  const std::string& method) {
    if (args.size() != count || !named.empty()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         method + " expected " + std::to_string(count) + " positional argument(s).");
    }
}

std::string stringValue(const Value& value, const SourceLocation& location,
                        const std::string& context) {
    if (value.type != ValueType::Str) throw SnakeError(ErrorKind::Type, location, context + " expected str.");
    return std::get<std::string>(value.data);
}

std::int64_t intValue(const Value& value, const SourceLocation& location,
                      const std::string& context) {
    if (value.type != ValueType::Int) throw SnakeError(ErrorKind::Type, location, context + " expected int.");
    return std::get<std::int64_t>(value.data);
}

void setDictionary(Value& dictionaryValue, const std::string& key, Value value) {
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& item) { return item.first == key; });
    if (found == dictionary->entries.end()) dictionary->entries.emplace_back(key, std::move(value));
    else found->second = std::move(value);
}

class ServerResponse final : public NativeResource,
                             public std::enable_shared_from_this<ServerResponse> {
public:
    ServerResponse(std::int64_t status, std::string body, std::string contentType)
        : status_(status), body_(std::move(body)), contentType_(std::move(contentType)) {}
    std::string kind() const override { return "http_server_response"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        if (method == "start_stream") {
            requireCount(args, 1, named, location, "response.start_stream");
            status_ = intValue(args[0], location, "stream status");
            contentType_ = "text/event-stream";
            streaming_ = true;
            return Value::native(shared_from_this());
        }
        if (method == "write_event") {
            requireCount(args, 2, named, location, "response.write_event");
            if (!streaming_) throw SnakeError(ErrorKind::Runtime, location, "write_event requires start_stream first.");
            body_ += "event: " + stringValue(args[0], location, "SSE event name") + "\n";
            body_ += "data: " + (args[1].type == ValueType::Str
                                      ? std::get<std::string>(args[1].data)
                                      : json::stringify(args[1], location)) + "\n\n";
            return Value::native(shared_from_this());
        }
        if (method == "header") {
            requireCount(args, 2, named, location, "response.header");
            headers_.emplace_back(stringValue(args[0], location, "response header name"),
                                  stringValue(args[1], location, "response header value"));
            return Value::native(shared_from_this());
        }
        throw SnakeError(ErrorKind::Name, location,
                         "http_server_response has no method '" + std::string(method) + "'.");
    }

    std::int64_t status() const { return status_; }
    const std::string& body() const { return body_; }
    const std::string& contentType() const { return contentType_; }
    const auto& headers() const { return headers_; }
    void startStreaming() { contentType_ = "text/event-stream"; streaming_ = true; }

private:
    std::int64_t status_ = 200;
    std::string body_;
    std::string contentType_;
    bool streaming_ = false;
    std::vector<std::pair<std::string, std::string>> headers_;
};

class ServerRequest final : public NativeResource {
public:
    ServerRequest(std::string method, std::string path, Value headers, std::string body,
                  std::unordered_map<std::string, std::string> params)
        : method_(std::move(method)), path_(std::move(path)), headers_(std::move(headers)),
          body_(std::move(body)), params_(std::move(params)) {}
    std::string kind() const override { return "http_server_request"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        if (method == "param") {
            requireCount(args, 1, named, location, "request.param");
            const auto found = params_.find(stringValue(args[0], location, "path parameter"));
            if (found == params_.end()) throw SnakeError(ErrorKind::Name, location, "Request has no such path parameter.");
            return Value::string(found->second);
        }
        if (method == "json") {
            requireCount(args, 0, named, location, "request.json");
            return json::parse(body_, location);
        }
        throw SnakeError(ErrorKind::Name, location,
                         "http_server_request has no method '" + std::string(method) + "'.");
    }

    std::optional<Value> property(std::string_view name, const SourceLocation&) const override {
        if (name == "method") return Value::string(method_);
        if (name == "path") return Value::string(path_);
        if (name == "headers") return headers_;
        if (name == "body") return Value::string(body_);
        return std::nullopt;
    }

private:
    std::string method_;
    std::string path_;
    Value headers_;
    std::string body_;
    std::unordered_map<std::string, std::string> params_;
};

struct Route {
    std::string method;
    std::string pattern;
    Value callback;
};

struct ParsedRequest {
    std::string method;
    std::string path;
    Value headers = Value::dictionary();
    std::string body;
};

Value readRequest(SOCKET socketValue, const SourceLocation& location) {
    DWORD timeout = 10000;
    setsockopt(socketValue, SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    std::string request;
    std::array<char, 16384> buffer{};
    std::size_t expected = std::string::npos;
    while (request.size() < kMaxRequestBytes) {
        const int count = recv(socketValue, buffer.data(), static_cast<int>(buffer.size()), 0);
        if (count <= 0) break;
        request.append(buffer.data(), static_cast<std::size_t>(count));
        const auto end = request.find("\r\n\r\n");
        if (end != std::string::npos) {
            if (expected == std::string::npos) {
                std::size_t contentLength = 0;
                std::istringstream headerLines(request.substr(0, end));
                std::string line;
                while (std::getline(headerLines, line)) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    std::string lower = line;
                    std::transform(lower.begin(), lower.end(), lower.begin(),
                                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                    if (lower.starts_with("content-length:")) {
                        try {
                            contentLength = static_cast<std::size_t>(std::stoull(line.substr(line.find(':') + 1)));
                        } catch (const std::exception&) {
                            serverError(location, "Malformed HTTP Content-Length header.");
                        }
                    }
                }
                if (contentLength > kMaxRequestBytes) serverError(location, "HTTP request body exceeds 8 MiB.");
                expected = end + 4 + contentLength;
            }
            if (request.size() >= expected) break;
        }
    }
    if (request.size() >= kMaxRequestBytes) serverError(location, "HTTP request exceeds 8 MiB.");
    const auto headerEnd = request.find("\r\n\r\n");
    const auto requestLineEnd = request.find("\r\n");
    if (headerEnd == std::string::npos || requestLineEnd == std::string::npos) serverError(location, "Malformed HTTP request.");
    std::istringstream requestLine(request.substr(0, requestLineEnd));
    std::string method;
    std::string path;
    std::string version;
    requestLine >> method >> path >> version;
    if (method.empty() || path.empty() || !version.starts_with("HTTP/")) serverError(location, "Malformed HTTP request line.");
    Value headers = Value::dictionary();
    std::istringstream headerLines(request.substr(requestLineEnd + 2, headerEnd - requestLineEnd - 2));
    std::string line;
    while (std::getline(headerLines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon);
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        std::string value = line.substr(colon + 1);
        const auto first = value.find_first_not_of(" \t");
        if (first != std::string::npos) value.erase(0, first);
        setDictionary(headers, name, Value::string(value));
    }
    ValueObject parsed;
    parsed.emplace("method", Value::string(method));
    parsed.emplace("path", Value::string(path.substr(0, path.find('?'))));
    parsed.emplace("headers", headers);
    parsed.emplace("body", Value::string(request.substr(headerEnd + 4)));
    return Value::object(std::move(parsed));
}

bool matchRoute(const std::string& pattern, const std::string& path,
                std::unordered_map<std::string, std::string>& params) {
    std::istringstream patternParts(pattern);
    std::istringstream pathParts(path);
    std::string patternPart;
    std::string pathPart;
    while (true) {
        const bool hasPattern = static_cast<bool>(std::getline(patternParts, patternPart, '/'));
        const bool hasPath = static_cast<bool>(std::getline(pathParts, pathPart, '/'));
        if (hasPattern != hasPath) return false;
        if (!hasPattern) return true;
        if (patternPart.starts_with(':')) params[patternPart.substr(1)] = pathPart;
        else if (patternPart != pathPart) return false;
    }
}

std::string statusText(std::int64_t status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 500: return "Internal Server Error";
    default: return "Response";
    }
}

void sendAll(SOCKET socketValue, const std::string& response) {
    std::size_t sent = 0;
    while (sent < response.size()) {
        const int count = send(socketValue, response.data() + sent,
                               static_cast<int>(response.size() - sent), 0);
        if (count <= 0) return;
        sent += static_cast<std::size_t>(count);
    }
}

class HttpServer;

class RouteGroup final : public NativeResource {
public:
    RouteGroup(std::shared_ptr<HttpServer> server, std::string prefix)
        : server_(std::move(server)), prefix_(std::move(prefix)) {}
    std::string kind() const override { return "http_route_group"; }
    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override;
private:
    std::shared_ptr<HttpServer> server_;
    std::string prefix_;
};

class HttpServer final : public NativeResource,
                         public std::enable_shared_from_this<HttpServer> {
public:
    ~HttpServer() override { close(); }
    std::string kind() const override { return "http_server"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        if (method == "route") {
            requireCount(args, 3, named, location, "http_server.route");
            addRoute(stringValue(args[0], location, "route method"),
                     stringValue(args[1], location, "route path"), args[2], "", location);
            return Value::native(shared_from_this());
        }
        if (method == "group") {
            requireCount(args, 1, named, location, "http_server.group");
            return Value::native(std::make_shared<RouteGroup>(shared_from_this(),
                stringValue(args[0], location, "route group prefix")));
        }
        if (method == "listen") {
            if (args.empty() || args.size() > 2 || !named.empty()) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "http_server.listen expects port and optional host.");
            }
            listenOn(intValue(args[0], location, "listen port"),
                     args.size() == 2 ? stringValue(args[1], location, "listen host") : "127.0.0.1",
                     location);
            return Value::none();
        }
        if (method == "stop" || method == "close") {
            requireCount(args, 0, named, location, "http_server.stop");
            close();
            return Value::none();
        }
        if (method == "is_listening") {
            requireCount(args, 0, named, location, "http_server.is_listening");
            return Value::boolean(active_);
        }
        throw SnakeError(ErrorKind::Name, location,
                         "http_server has no method '" + std::string(method) + "'.");
    }

    std::optional<Value> property(std::string_view name, const SourceLocation&) const override {
        if (name == "port") return Value::integer(port_);
        return std::nullopt;
    }

    void addRoute(std::string method, std::string path, Value callback,
                  const std::string& prefix, const SourceLocation& location) {
        if (callback.type != ValueType::Function) throw SnakeError(ErrorKind::Type, location, "HTTP route handler expected fn.");
        std::transform(method.begin(), method.end(), method.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        if (!path.starts_with('/')) throw SnakeError(ErrorKind::Type, location, "HTTP route paths begin with '/'.");
        routes_.push_back(Route{std::move(method), prefix + path, std::move(callback)});
    }

    void listenOn(std::int64_t port, const std::string& host, const SourceLocation& location) {
        if (active_) throw SnakeError(ErrorKind::Runtime, location, "HTTP server is already listening.");
        if (port < 0 || port > 65535) throw SnakeError(ErrorKind::Type, location, "HTTP port must be 0..65535.");
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) serverError(location, "Could not initialize Winsock.");
        winsockStarted_ = true;
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener_ == INVALID_SOCKET) serverError(location, "Could not create HTTP listener socket.");
        BOOL reuse = TRUE;
        setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<u_short>(port));
        if (inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1) serverError(location, "HTTP listen host must be an IPv4 address.");
        if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR ||
            ::listen(listener_, SOMAXCONN) == SOCKET_ERROR) {
            serverError(location, "Could not bind the HTTP listener.");
        }
        u_long nonBlocking = 1;
        ioctlsocket(listener_, FIONBIO, &nonBlocking);
        int size = sizeof(address);
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        active_ = true;
    }

    bool active() const { return active_; }

    void pump(Interpreter& interpreter, const SourceLocation& location) {
        if (!active_) return;
        for (int accepted = 0; accepted < 16; ++accepted) {
            if (pending_.size() >= kMaxPendingConnections) break;
            SOCKET client = accept(listener_, nullptr, nullptr);
            if (client == INVALID_SOCKET) break;
            Pending pending;
            pending.socket = client;
            try {
                pending.read = async::start([client, location] { return readRequest(client, location); }, location);
                pending_.push_back(std::move(pending));
            } catch (const SnakeError&) {
                const std::string body = "server busy";
                const std::string wire = "HTTP/1.1 503 Service Unavailable\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
                    std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                sendAll(client, wire);
                ::shutdown(client, SD_BOTH);
                closesocket(client);
                break;
            }
        }

        for (auto iterator = pending_.begin(); iterator != pending_.end();) {
            const auto read = async::requireAwaitable(iterator->read, location, "HTTP server request");
            if (!read->isDone()) { ++iterator; continue; }
            try {
                const Value parsed = read->await(location);
                const auto object = std::get<std::shared_ptr<ValueObject>>(parsed.data);
                const std::string method = std::get<std::string>(object->at("method").data);
                const std::string path = std::get<std::string>(object->at("path").data);
                const Route* route = nullptr;
                std::unordered_map<std::string, std::string> params;
                for (const auto& candidate : routes_) {
                    std::unordered_map<std::string, std::string> candidateParams;
                    if (candidate.method == method && matchRoute(candidate.pattern, path, candidateParams)) {
                        route = &candidate;
                        params = std::move(candidateParams);
                        break;
                    }
                }
                Value responseValue;
                if (!route) {
                    responseValue = textResponse(404, "not found", location);
                } else {
                    Value requestValue = Value::native(std::make_shared<ServerRequest>(
                        method, path, object->at("headers"), std::get<std::string>(object->at("body").data),
                        std::move(params)));
                    responseValue = interpreter.callFunctionValue(route->callback, {requestValue}, location);
                }
                if (responseValue.type != ValueType::Native) {
                    throw SnakeError(ErrorKind::Type, location, "HTTP route handler must return an HTTP response.");
                }
                const auto response = std::dynamic_pointer_cast<ServerResponse>(
                    std::get<std::shared_ptr<NativeResource>>(responseValue.data));
                if (!response) throw SnakeError(ErrorKind::Type, location, "HTTP route returned the wrong native resource.");
                std::ostringstream wire;
                wire << "HTTP/1.1 " << response->status() << ' ' << statusText(response->status()) << "\r\n"
                     << "Content-Type: " << response->contentType() << "\r\n"
                     << "Content-Length: " << response->body().size() << "\r\n"
                     << "Connection: close\r\n";
                for (const auto& [name, value] : response->headers()) wire << name << ": " << value << "\r\n";
                wire << "\r\n" << response->body();
                sendAll(iterator->socket, wire.str());
                operations::incrementMetric("http.requests", 1.0, location);
            } catch (const std::exception& error) {
                const std::string body = "internal server error";
                const std::string wire = "HTTP/1.1 500 Internal Server Error\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
                    std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                sendAll(iterator->socket, wire);
                interpreter.errors() << "HTTP route error: " << error.what() << '\n';
            }
            ::shutdown(iterator->socket, SD_BOTH);
            closesocket(iterator->socket);
            iterator = pending_.erase(iterator);
        }
    }

    void close() noexcept override {
        active_ = false;
        if (listener_ != INVALID_SOCKET) {
            closesocket(listener_);
            listener_ = INVALID_SOCKET;
        }
        for (auto& pending : pending_) {
            if (pending.read.type == ValueType::Native) {
                try { async::cancel(pending.read, SourceLocation("<server cleanup>", 1, 1)); } catch (...) {}
            }
            ::shutdown(pending.socket, SD_BOTH);
            closesocket(pending.socket);
        }
        pending_.clear();
        if (winsockStarted_) {
            WSACleanup();
            winsockStarted_ = false;
        }
    }

private:
    struct Pending { SOCKET socket = INVALID_SOCKET; Value read = Value::none(); };
    SOCKET listener_ = INVALID_SOCKET;
    bool winsockStarted_ = false;
    bool active_ = false;
    std::int64_t port_ = 0;
    std::vector<Route> routes_;
    std::vector<Pending> pending_;
};

Value RouteGroup::invoke(Interpreter&, std::string_view method,
                         const std::vector<Value>& args, const NamedValues& named,
                         const SourceLocation& location) {
    if (method != "route") throw SnakeError(ErrorKind::Name, location, "http_route_group supports route() only.");
    requireCount(args, 3, named, location, "http_route_group.route");
    server_->addRoute(stringValue(args[0], location, "route method"),
                      stringValue(args[1], location, "route path"), args[2], prefix_, location);
    return Value::native(server_);
}

std::mutex serversMutex;
std::vector<std::weak_ptr<HttpServer>> servers;

} // namespace

Value create(const SourceLocation&) {
    auto server = std::make_shared<HttpServer>();
    {
        std::lock_guard lock(serversMutex);
        servers.push_back(server);
    }
    return Value::native(std::move(server));
}

Value textResponse(std::int64_t status, const std::string& text,
                   const SourceLocation& location) {
    if (status < 100 || status > 599) throw SnakeError(ErrorKind::Type, location, "HTTP response status must be 100..599.");
    return Value::native(std::make_shared<ServerResponse>(status, text, "text/plain; charset=utf-8"));
}

Value jsonResponse(std::int64_t status, const Value& data,
                   const SourceLocation& location) {
    if (status < 100 || status > 599) throw SnakeError(ErrorKind::Type, location, "HTTP response status must be 100..599.");
    return Value::native(std::make_shared<ServerResponse>(status, json::stringify(data, location), "application/json"));
}

Value streamResponse(std::int64_t status, const SourceLocation& location) {
    if (status < 100 || status > 599) throw SnakeError(ErrorKind::Type, location, "HTTP response status must be 100..599.");
    auto response = std::make_shared<ServerResponse>(status, "", "text/event-stream");
    response->startStreaming();
    return Value::native(std::move(response));
}

void pump(Interpreter& interpreter, const SourceLocation& location) {
    std::vector<std::shared_ptr<HttpServer>> active;
    {
        std::lock_guard lock(serversMutex);
        servers.erase(std::remove_if(servers.begin(), servers.end(), [&](const auto& weak) {
            if (auto server = weak.lock()) { active.push_back(std::move(server)); return false; }
            return true;
        }), servers.end());
    }
    for (const auto& server : active) server->pump(interpreter, location);
}

bool hasActiveServers() {
    std::lock_guard lock(serversMutex);
    return std::any_of(servers.begin(), servers.end(), [](const auto& weak) {
        const auto server = weak.lock();
        return server && server->active();
    });
}

void shutdown() {
    std::vector<std::shared_ptr<HttpServer>> active;
    {
        std::lock_guard lock(serversMutex);
        for (const auto& weak : servers) if (auto server = weak.lock()) active.push_back(std::move(server));
        servers.clear();
    }
    for (const auto& server : active) server->close();
}

#else

Value create(const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "HTTP server is supported on Windows only."); }
Value textResponse(std::int64_t, const std::string&, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "HTTP server is unavailable."); }
Value jsonResponse(std::int64_t, const Value&, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "HTTP server is unavailable."); }
Value streamResponse(std::int64_t, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "HTTP server is unavailable."); }
void pump(Interpreter&, const SourceLocation&) {}
bool hasActiveServers() { return false; }
void shutdown() {}

#endif

} // namespace snake::server_runtime
