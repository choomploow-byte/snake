#include "network/Network.h"

#include "diagnostics/Error.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <condition_variable>
#include <chrono>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace snake::network {

#ifdef _WIN32

namespace {

struct InternetHandle {
    HINTERNET value = nullptr;
    InternetHandle() = default;
    explicit InternetHandle(HINTERNET handle) : value(handle) {}
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    InternetHandle(InternetHandle&& other) noexcept : value(other.value) { other.value = nullptr; }
    InternetHandle& operator=(InternetHandle&& other) noexcept {
        if (this != &other) {
            if (value) WinHttpCloseHandle(value);
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
};

struct ParsedUrl {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), result.data(), count);
    return result;
}

std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                          nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        result.data(), count, nullptr, nullptr);
    return result;
}

[[noreturn]] void networkFailure(const SourceLocation& location, const std::string& action,
                                 DWORD code = GetLastError()) {
    const std::string category = code == ERROR_WINHTTP_TIMEOUT ? "timeout" : "network";
    throw SnakeError(ErrorKind::Network, location,
                     action + " failed (Windows error " + std::to_string(code) + ").", category);
}

ParsedUrl parseUrl(const std::string& url, bool websocket, const SourceLocation& location) {
    std::string crackUrl = url;
    std::string originalScheme;
    if (const auto separator = url.find("://"); separator != std::string::npos) {
        originalScheme = url.substr(0, separator);
    }
    if (websocket && originalScheme == "ws") crackUrl.replace(0, 2, "http");
    if (websocket && originalScheme == "wss") crackUrl.replace(0, 3, "https");
    const std::wstring wide = widen(crackUrl);
    if (wide.empty()) {
        throw SnakeError(ErrorKind::Network, location, "Network URL must be valid non-empty UTF-8.");
    }
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwSchemeLength = static_cast<DWORD>(-1);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &components)) networkFailure(location, "URL parsing");

    const std::wstring crackedScheme(components.lpszScheme, components.dwSchemeLength);
    const std::string scheme = websocket ? originalScheme : narrow(crackedScheme);
    const bool secure = scheme == "https" || scheme == "wss";
    const bool validScheme = websocket ? (scheme == "ws" || scheme == "wss")
                                       : (scheme == "http" || scheme == "https");
    if (!validScheme) {
        throw SnakeError(ErrorKind::Network, location,
                         websocket ? "WebSocket URLs must use ws:// or wss://."
                                   : "HTTP URLs must use http:// or https://.");
    }
    ParsedUrl result;
    result.host.assign(components.lpszHostName, components.dwHostNameLength);
    result.path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength) {
        result.path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }
    if (result.path.empty()) result.path = L"/";
    result.port = components.nPort;
    result.secure = secure;
    return result;
}

DWORD checkedTimeout(std::int64_t timeout, const SourceLocation& location) {
    if (timeout < 1 || timeout > 300000) {
        throw SnakeError(ErrorKind::Network, location,
                         "Network timeout must be from 1 through 300000 milliseconds.");
    }
    return static_cast<DWORD>(timeout);
}

Value responseHeaders(HINTERNET request) {
    DWORD bytes = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                        nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes == 0) return Value::dictionary();
    std::wstring raw(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                             raw.data(), &bytes, WINHTTP_NO_HEADER_INDEX)) {
        return Value::dictionary();
    }
    raw.resize(bytes / sizeof(wchar_t));
    while (!raw.empty() && raw.back() == L'\0') raw.pop_back();
    Value result = Value::dictionary();
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(result.data);
    std::size_t start = raw.find(L"\r\n");
    start = start == std::wstring::npos ? raw.size() : start + 2;
    while (start < raw.size()) {
        const std::size_t end = raw.find(L"\r\n", start);
        const std::wstring line = raw.substr(start, end == std::wstring::npos ? raw.size() - start : end - start);
        if (line.empty()) break;
        const std::size_t colon = line.find(L':');
        if (colon != std::wstring::npos) {
            std::string key = narrow(line.substr(0, colon));
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            std::size_t valueStart = colon + 1;
            while (valueStart < line.size() && (line[valueStart] == L' ' || line[valueStart] == L'\t')) ++valueStart;
            std::string value = narrow(line.substr(valueStart));
            auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                      [&](const auto& entry) { return entry.first == key; });
            if (found == dictionary->entries.end()) dictionary->entries.emplace_back(std::move(key), Value::string(std::move(value)));
            else found->second = Value::string(std::get<std::string>(found->second.data) + ", " + value);
        }
        if (end == std::wstring::npos) break;
        start = end + 2;
    }
    return result;
}

std::wstring requestHeaders(const Value& value, const SourceLocation& location) {
    if (value.type != ValueType::Dict) {
        throw SnakeError(ErrorKind::Type, location, "HTTP headers expected dict, got " + value.typeName() + ".");
    }
    std::wstring result;
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
    for (const auto& [key, item] : dictionary->entries) {
        if (item.type != ValueType::Str) {
            throw SnakeError(ErrorKind::Type, location, "HTTP header '" + key + "' must have a str value.");
        }
        if (key.find_first_of("\r\n:") != std::string::npos ||
            std::get<std::string>(item.data).find_first_of("\r\n") != std::string::npos) {
            throw SnakeError(ErrorKind::Network, location, "HTTP headers cannot contain line breaks.");
        }
        result += widen(key) + L": " + widen(std::get<std::string>(item.data)) + L"\r\n";
    }
    return result;
}

struct WebSocketConnection {
    InternetHandle session;
    InternetHandle connection;
    InternetHandle socket;
    bool open = true;
};

std::mutex socketsMutex;
std::unordered_map<std::int64_t, std::unique_ptr<WebSocketConnection>> sockets;
std::int64_t nextSocket = 1;

struct AsyncHttpRequest {
    std::int64_t id = 0;
    std::string method;
    std::string url;
    std::string body;
    HttpOptions options;
    SourceLocation location;
    Value result;
    std::exception_ptr error;
    bool running = false;
    bool done = false;
    bool cancelled = false;
};

std::mutex httpMutex;
std::condition_variable httpCondition;
std::deque<std::shared_ptr<AsyncHttpRequest>> httpQueue;
std::unordered_map<std::int64_t, std::shared_ptr<AsyncHttpRequest>> httpRequests;
std::vector<std::thread> httpWorkers;
std::int64_t nextHttpRequest = 1;
bool httpStopping = false;

void httpWorker() {
    while (true) {
        std::shared_ptr<AsyncHttpRequest> request;
        {
            std::unique_lock lock(httpMutex);
            httpCondition.wait(lock, [] { return httpStopping || !httpQueue.empty(); });
            if (httpStopping && httpQueue.empty()) return;
            request = httpQueue.front();
            httpQueue.pop_front();
            if (request->cancelled) {
                request->done = true;
                continue;
            }
            request->running = true;
        }
        Value result;
        std::exception_ptr error;
        try {
            result = httpRequest(request->method, request->url, request->body,
                                 request->options, request->location);
        } catch (...) {
            error = std::current_exception();
        }
        {
            std::lock_guard lock(httpMutex);
            if (!request->cancelled) {
                request->result = std::move(result);
                request->error = std::move(error);
            }
            request->running = false;
            request->done = true;
        }
        httpCondition.notify_all();
    }
}

void ensureHttpWorkers() {
    std::lock_guard lock(httpMutex);
    if (!httpWorkers.empty()) return;
    httpStopping = false;
    for (int i = 0; i < 4; ++i) httpWorkers.emplace_back(httpWorker);
}

WebSocketConnection& requireSocket(std::int64_t handle, const SourceLocation& location) {
    const auto found = sockets.find(handle);
    if (found == sockets.end() || !found->second->open) {
        throw SnakeError(ErrorKind::Network, location, "WebSocket handle is closed or unknown.");
    }
    return *found->second;
}

} // namespace

Value httpRequest(const std::string& method, const std::string& url, const std::string& body,
                  const HttpOptions& options, const SourceLocation& location) {
    if (method != "GET" && method != "POST" && method != "PUT" &&
        method != "PATCH" && method != "DELETE") {
        throw SnakeError(ErrorKind::Network, location,
                         "HTTP method must be GET, POST, PUT, PATCH, or DELETE.");
    }
    const ParsedUrl parsed = parseUrl(url, false, location);
    const DWORD timeout = checkedTimeout(options.timeoutMilliseconds, location);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);
    const auto checkDeadline = [&]() {
        if (std::chrono::steady_clock::now() > deadline) {
            throw SnakeError(ErrorKind::Network, location,
                             "HTTP request exceeded its configured timeout.", "timeout");
        }
    };
    InternetHandle session(WinHttpOpen(L"Snake/0.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.value) networkFailure(location, "Opening HTTP session");
    WinHttpSetTimeouts(session.value, timeout, timeout, timeout, timeout);
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(session.value, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
    InternetHandle connection(WinHttpConnect(session.value, parsed.host.c_str(), parsed.port, 0));
    if (!connection.value) networkFailure(location, "Connecting HTTP client");
    const std::wstring methodWide = widen(method);
    const DWORD flags = parsed.secure ? WINHTTP_FLAG_SECURE : 0;
    InternetHandle request(WinHttpOpenRequest(connection.value, methodWide.c_str(), parsed.path.c_str(),
                                              nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.value) networkFailure(location, "Opening HTTP request");
    const std::wstring headers = requestHeaders(options.headers, location);
    LPVOID bodyData = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
    if (!WinHttpSendRequest(request.value, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headers.empty() ? 0 : static_cast<DWORD>(-1), bodyData,
                            static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0)) {
        networkFailure(location, "Sending HTTP request");
    }
    if (!WinHttpReceiveResponse(request.value, nullptr)) networkFailure(location, "Receiving HTTP response");
    checkDeadline();

    DWORD status = 0;
    DWORD statusBytes = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusBytes, WINHTTP_NO_HEADER_INDEX)) {
        networkFailure(location, "Reading HTTP status");
    }
    std::string responseBody;
    while (true) {
        checkDeadline();
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.value, &available)) networkFailure(location, "Reading HTTP response");
        if (available == 0) break;
        if (responseBody.size() + available > options.maxResponseBytes) {
            throw SnakeError(ErrorKind::Network, location, "HTTP response exceeds the configured payload limit.");
        }
        const std::size_t offset = responseBody.size();
        responseBody.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request.value, responseBody.data() + offset, available, &read)) {
            networkFailure(location, "Reading HTTP response body");
        }
        responseBody.resize(offset + read);
        checkDeadline();
    }

    ValueObject response;
    response.emplace("status", Value::integer(status));
    response.emplace("headers", responseHeaders(request.value));
    response.emplace("body", Value::string(std::move(responseBody)));
    return Value::object(std::move(response));
}

std::int64_t startHttpRequest(const std::string& method, const std::string& url,
                              const std::string& body, const HttpOptions& options,
                              const SourceLocation& location) {
    ensureHttpWorkers();
    auto request = std::make_shared<AsyncHttpRequest>();
    {
        std::lock_guard lock(httpMutex);
        if (httpQueue.size() >= 128) {
            throw SnakeError(ErrorKind::Network, location,
                             "The asynchronous HTTP queue is full; wait for or cancel existing requests.");
        }
        if (httpRequests.size() >= 1024) {
            throw SnakeError(ErrorKind::Network, location,
                             "Too many HTTP handles are retained; collect results or cancel requests.");
        }
        request->id = nextHttpRequest++;
        request->method = method;
        request->url = url;
        request->body = body;
        request->options = options;
        request->location = location;
        httpRequests.emplace(request->id, request);
        httpQueue.push_back(request);
    }
    httpCondition.notify_one();
    return request->id;
}

bool httpRequestDone(std::int64_t handle, const SourceLocation& location) {
    std::lock_guard lock(httpMutex);
    const auto found = httpRequests.find(handle);
    if (found == httpRequests.end()) {
        throw SnakeError(ErrorKind::Network, location, "Unknown asynchronous HTTP handle.");
    }
    return found->second->done;
}

Value takeHttpResult(std::int64_t handle, const SourceLocation& location) {
    std::shared_ptr<AsyncHttpRequest> request;
    {
        std::lock_guard lock(httpMutex);
        const auto found = httpRequests.find(handle);
        if (found == httpRequests.end()) {
            throw SnakeError(ErrorKind::Network, location, "Unknown asynchronous HTTP handle.");
        }
        request = found->second;
        if (!request->done) {
            throw SnakeError(ErrorKind::Network, location,
                             "HTTP result is not ready. Use net.http.is_done() or task.await_http().");
        }
        httpRequests.erase(found);
    }
    if (request->cancelled) {
        throw SnakeError(ErrorKind::Network, location, "Asynchronous HTTP request was cancelled.");
    }
    if (request->error) std::rethrow_exception(request->error);
    return request->result;
}

void cancelHttpRequest(std::int64_t handle, const SourceLocation& location) {
    std::lock_guard lock(httpMutex);
    const auto found = httpRequests.find(handle);
    if (found == httpRequests.end()) {
        throw SnakeError(ErrorKind::Network, location, "Unknown asynchronous HTTP handle.");
    }
    found->second->cancelled = true;
    if (!found->second->running) found->second->done = true;
}

std::int64_t websocketConnect(const std::string& url, std::int64_t timeoutMilliseconds,
                              const SourceLocation& location) {
    const ParsedUrl parsed = parseUrl(url, true, location);
    const DWORD timeout = checkedTimeout(timeoutMilliseconds, location);
    auto websocket = std::make_unique<WebSocketConnection>();
    websocket->session = InternetHandle(WinHttpOpen(L"Snake/0.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!websocket->session.value) networkFailure(location, "Opening WebSocket session");
    WinHttpSetTimeouts(websocket->session.value, timeout, timeout, timeout, timeout);
    websocket->connection = InternetHandle(WinHttpConnect(websocket->session.value, parsed.host.c_str(), parsed.port, 0));
    if (!websocket->connection.value) networkFailure(location, "Connecting WebSocket");
    const DWORD flags = parsed.secure ? WINHTTP_FLAG_SECURE : 0;
    InternetHandle request(WinHttpOpenRequest(websocket->connection.value, L"GET", parsed.path.c_str(), nullptr,
                                              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.value) networkFailure(location, "Opening WebSocket upgrade request");
    if (!WinHttpSetOption(request.value, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
        networkFailure(location, "Preparing WebSocket upgrade");
    }
    if (!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) {
        networkFailure(location, "Completing WebSocket handshake");
    }
    HINTERNET upgraded = WinHttpWebSocketCompleteUpgrade(request.value, 0);
    if (!upgraded) networkFailure(location, "Completing WebSocket upgrade");
    websocket->socket = InternetHandle(upgraded);

    std::lock_guard lock(socketsMutex);
    const std::int64_t id = nextSocket++;
    sockets.emplace(id, std::move(websocket));
    return id;
}

bool websocketIsOpen(std::int64_t handle) {
    std::lock_guard lock(socketsMutex);
    const auto found = sockets.find(handle);
    return found != sockets.end() && found->second->open;
}

void websocketSendText(std::int64_t handle, const std::string& text,
                       const SourceLocation& location) {
    std::lock_guard lock(socketsMutex);
    auto& socket = requireSocket(handle, location);
    if (text.size() > 1024 * 1024) throw SnakeError(ErrorKind::Network, location, "WebSocket text exceeds 1 MiB.");
    const DWORD result = WinHttpWebSocketSend(socket.socket.value, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                               const_cast<char*>(text.data()), static_cast<DWORD>(text.size()));
    if (result != ERROR_SUCCESS) networkFailure(location, "Sending WebSocket text", result);
}

void websocketSendBinary(std::int64_t handle, const Value& bytes,
                         const SourceLocation& location) {
    if (bytes.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location, "WebSocket binary data expected list, got " + bytes.typeName() + ".");
    }
    std::vector<unsigned char> buffer;
    const auto list = std::get<std::shared_ptr<ValueList>>(bytes.data);
    if (list->size() > 1024 * 1024) throw SnakeError(ErrorKind::Network, location, "WebSocket binary payload exceeds 1 MiB.");
    buffer.reserve(list->size());
    for (const auto& item : *list) {
        if (item.type != ValueType::Int || std::get<std::int64_t>(item.data) < 0 || std::get<std::int64_t>(item.data) > 255) {
            throw SnakeError(ErrorKind::Type, location, "WebSocket binary lists contain int bytes from 0 through 255.");
        }
        buffer.push_back(static_cast<unsigned char>(std::get<std::int64_t>(item.data)));
    }
    std::lock_guard lock(socketsMutex);
    auto& socket = requireSocket(handle, location);
    const DWORD result = WinHttpWebSocketSend(socket.socket.value, WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE,
                                               buffer.data(), static_cast<DWORD>(buffer.size()));
    if (result != ERROR_SUCCESS) networkFailure(location, "Sending WebSocket binary data", result);
}

Value websocketReceive(std::int64_t handle, std::size_t maxPayloadBytes,
                       const SourceLocation& location) {
    if (maxPayloadBytes == 0 || maxPayloadBytes > 16 * 1024 * 1024) {
        throw SnakeError(ErrorKind::Network, location, "WebSocket payload limit must be from 1 byte through 16 MiB.");
    }
    std::lock_guard lock(socketsMutex);
    auto& socket = requireSocket(handle, location);
    std::vector<unsigned char> data;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type = WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE;
    while (true) {
        std::array<unsigned char, 16384> chunk{};
        DWORD read = 0;
        const DWORD result = WinHttpWebSocketReceive(socket.socket.value, chunk.data(),
                                                      static_cast<DWORD>(chunk.size()), &read, &type);
        if (result != ERROR_SUCCESS) networkFailure(location, "Receiving WebSocket message", result);
        if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
            socket.open = false;
            USHORT closeStatus = WINHTTP_WEB_SOCKET_EMPTY_CLOSE_STATUS;
            std::array<unsigned char, 256> reasonBuffer{};
            DWORD reasonBytes = 0;
            std::string reason;
            const DWORD closeResult = WinHttpWebSocketQueryCloseStatus(
                socket.socket.value, &closeStatus, reasonBuffer.data(),
                static_cast<DWORD>(reasonBuffer.size()), &reasonBytes);
            if (closeResult == ERROR_SUCCESS && reasonBytes > 0) {
                reason.assign(reasonBuffer.begin(), reasonBuffer.begin() + reasonBytes);
                if (!isValidUtf8(reason)) reason = "remote close reason was not valid UTF-8";
            }
            ValueObject message;
            message.emplace("kind", Value::string("close"));
            message.emplace("text", Value::string(""));
            message.emplace("data", Value::list({}));
            message.emplace("bytes", Value::list({}));
            message.emplace("code", Value::integer(closeStatus));
            message.emplace("reason", Value::string(std::move(reason)));
            return Value::object(std::move(message));
        }
        if (data.size() + read > maxPayloadBytes) {
            socket.open = false;
            WinHttpWebSocketClose(socket.socket.value, WINHTTP_WEB_SOCKET_INVALID_PAYLOAD_CLOSE_STATUS,
                                  nullptr, 0);
            throw SnakeError(ErrorKind::Network, location, "WebSocket message exceeds the configured payload limit.");
        }
        data.insert(data.end(), chunk.begin(), chunk.begin() + read);
        if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
            type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) break;
    }
    ValueObject message;
    if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
        std::string text(data.begin(), data.end());
        if (!isValidUtf8(text)) throw SnakeError(ErrorKind::Network, location, "WebSocket text message is not valid UTF-8.");
        message.emplace("kind", Value::string("text"));
        message.emplace("text", Value::string(std::move(text)));
        message.emplace("data", Value::list({}));
        message.emplace("bytes", Value::list({}));
    } else {
        ValueList bytes;
        bytes.reserve(data.size());
        for (unsigned char byte : data) bytes.push_back(Value::integer(byte));
        message.emplace("kind", Value::string("binary"));
        message.emplace("text", Value::string(""));
        Value byteList = Value::list(std::move(bytes));
        message.emplace("data", byteList);
        message.emplace("bytes", byteList);
    }
    return Value::object(std::move(message));
}

void websocketClose(std::int64_t handle, const SourceLocation& location) {
    std::lock_guard lock(socketsMutex);
    auto& socket = requireSocket(handle, location);
    const DWORD result = WinHttpWebSocketClose(socket.socket.value, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS,
                                                nullptr, 0);
    socket.open = false;
    if (result != ERROR_SUCCESS) networkFailure(location, "Closing WebSocket", result);
}

void shutdown() {
    {
        std::lock_guard lock(httpMutex);
        httpStopping = true;
        for (auto& [id, request] : httpRequests) {
            (void)id;
            request->cancelled = true;
        }
    }
    httpCondition.notify_all();
    for (auto& worker : httpWorkers) {
        if (worker.joinable()) worker.join();
    }
    {
        std::lock_guard lock(httpMutex);
        httpWorkers.clear();
        httpQueue.clear();
        httpRequests.clear();
        httpStopping = false;
    }
    std::lock_guard lock(socketsMutex);
    for (auto& [id, socket] : sockets) {
        (void)id;
        if (socket->open) {
            WinHttpWebSocketClose(socket->socket.value, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS,
                                  nullptr, 0);
            socket->open = false;
        }
    }
    sockets.clear();
}

#else

Value httpRequest(const std::string&, const std::string&, const std::string&, const HttpOptions&,
                  const SourceLocation& location) {
    throw SnakeError(ErrorKind::Network, location, "Networking is currently supported on Windows only.");
}
std::int64_t startHttpRequest(const std::string&, const std::string&, const std::string&, const HttpOptions&, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "Networking is currently supported on Windows only."); }
bool httpRequestDone(std::int64_t, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "Networking is unavailable."); }
Value takeHttpResult(std::int64_t, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "Networking is unavailable."); }
void cancelHttpRequest(std::int64_t, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "Networking is unavailable."); }
std::int64_t websocketConnect(const std::string&, std::int64_t, const SourceLocation& location) {
    throw SnakeError(ErrorKind::Network, location, "WebSockets are currently supported on Windows only.");
}
bool websocketIsOpen(std::int64_t) { return false; }
void websocketSendText(std::int64_t, const std::string&, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "WebSockets are unavailable."); }
void websocketSendBinary(std::int64_t, const Value&, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "WebSockets are unavailable."); }
Value websocketReceive(std::int64_t, std::size_t, const SourceLocation& location) { throw SnakeError(ErrorKind::Network, location, "WebSockets are unavailable."); }
void websocketClose(std::int64_t, const SourceLocation&) {}
void shutdown() {}

#endif

} // namespace snake::network
