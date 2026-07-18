#include "network/HttpRuntime.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "json/Json.h"
#include "network/Network.h"
#include "runtime/AsyncRuntime.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <thread>

namespace snake::http_runtime {

namespace {

constexpr std::int64_t kDefaultTimeoutMilliseconds = 10000;

std::mutex mocksMutex;
std::vector<std::pair<std::string, Value>> mocks;

const std::string& stringValue(const Value& value, const SourceLocation& location,
                               const std::string& context) {
    if (value.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected str, got " + value.typeName() + ".");
    }
    return std::get<std::string>(value.data);
}

std::int64_t intValue(const Value& value, const SourceLocation& location,
                      const std::string& context) {
    if (value.type != ValueType::Int) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected int, got " + value.typeName() + ".");
    }
    return std::get<std::int64_t>(value.data);
}

void requireCount(const std::vector<Value>& args, std::size_t count,
                  const NamedValues& named, const SourceLocation& location,
                  const std::string& method) {
    if (args.size() != count || !named.empty()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         method + " expected " + std::to_string(count) + " positional argument(s).");
    }
}

void setHeader(Value& headers, std::string key, std::string value,
               const SourceLocation& location) {
    if (headers.type != ValueType::Dict) {
        throw SnakeError(ErrorKind::Type, location, "HTTP headers must be a dict.");
    }
    std::transform(key.begin(), key.end(), key.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(headers.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& item) { return item.first == key; });
    if (found == dictionary->entries.end()) dictionary->entries.emplace_back(std::move(key), Value::string(std::move(value)));
    else found->second = Value::string(std::move(value));
}

std::string base64(const std::string& input) {
    static constexpr char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (std::size_t index = 0; index < input.size(); index += 3) {
        const unsigned value = (static_cast<unsigned char>(input[index]) << 16) |
            (index + 1 < input.size() ? static_cast<unsigned char>(input[index + 1]) << 8 : 0) |
            (index + 2 < input.size() ? static_cast<unsigned char>(input[index + 2]) : 0);
        result.push_back(alphabet[(value >> 18) & 63]);
        result.push_back(alphabet[(value >> 12) & 63]);
        result.push_back(index + 1 < input.size() ? alphabet[(value >> 6) & 63] : '=');
        result.push_back(index + 2 < input.size() ? alphabet[value & 63] : '=');
    }
    return result;
}

bool matchesPattern(const std::string& pattern, const std::string& url) {
    const auto wildcard = pattern.find('*');
    if (wildcard == std::string::npos) return pattern == url;
    const std::string prefix = pattern.substr(0, wildcard);
    const std::string suffix = pattern.substr(wildcard + 1);
    return url.size() >= prefix.size() + suffix.size() && url.starts_with(prefix) && url.ends_with(suffix);
}

std::optional<Value> findMock(const std::string& url, bool testMode) {
    if (!testMode) return std::nullopt;
    std::lock_guard lock(mocksMutex);
    for (auto it = mocks.rbegin(); it != mocks.rend(); ++it) {
        if (matchesPattern(it->first, url)) return it->second;
    }
    return std::nullopt;
}

Value dictionaryField(const Value& value, const std::string& key) {
    if (value.type != ValueType::Dict) return Value::none();
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& entry) { return entry.first == key; });
    return found == dictionary->entries.end() ? Value::none() : found->second;
}

class HttpResponse final : public NativeResource {
public:
    HttpResponse(std::int64_t status, Value headers, std::string body)
        : status_(status), headers_(std::move(headers)), body_(std::move(body)) {}

    std::string kind() const override { return "http_response"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        requireCount(args, 0, named, location, "http_response." + std::string(method));
        if (method == "ok") return Value::boolean(status_ >= 200 && status_ <= 299);
        if (method == "json") return json::parse(body_, location);
        if (method == "events") {
            ValueList events;
            std::istringstream lines(body_);
            std::string line;
            std::string eventName = "message";
            std::string data;
            const auto flush = [&]() {
                if (data.empty() && eventName == "message") return;
                if (!data.empty() && data.back() == '\n') data.pop_back();
                Value event = Value::dictionary();
                auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(event.data);
                dictionary->entries.emplace_back("name", Value::string(eventName));
                dictionary->entries.emplace_back("data", Value::string(data));
                events.push_back(std::move(event));
                eventName = "message";
                data.clear();
            };
            while (std::getline(lines, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) { flush(); continue; }
                if (line.starts_with("event:")) {
                    eventName = line.substr(6);
                    if (!eventName.empty() && eventName.front() == ' ') eventName.erase(0, 1);
                } else if (line.starts_with("data:")) {
                    std::string value = line.substr(5);
                    if (!value.empty() && value.front() == ' ') value.erase(0, 1);
                    data += value + '\n';
                }
            }
            flush();
            return Value::list(std::move(events));
        }
        throw SnakeError(ErrorKind::Name, location,
                         "http_response has no method '" + std::string(method) + "'.");
    }

    std::optional<Value> property(std::string_view name,
                                  const SourceLocation&) const override {
        if (name == "status") return Value::integer(status_);
        if (name == "headers") return headers_;
        if (name == "body") return Value::string(body_);
        return std::nullopt;
    }

private:
    std::int64_t status_;
    Value headers_;
    std::string body_;
};

struct RequestConfig {
    std::string method;
    std::string url;
    Value headers = Value::dictionary();
    std::string body;
    std::vector<std::pair<std::string, std::string>> query;
    std::int64_t timeoutMilliseconds = kDefaultTimeoutMilliseconds;
    int retries = 0;
    double backoffSeconds = 0.5;
    bool allowUnsafeRetry = false;
};

Value executeRequest(const RequestConfig& config, bool testMode,
                     const SourceLocation& location) {
    std::string url = config.url;
    for (std::size_t index = 0; index < config.query.size(); ++index) {
        url += (url.find('?') == std::string::npos ? '?' : '&');
        url += urlEncode(config.query[index].first) + "=" + urlEncode(config.query[index].second);
    }
    if (auto mocked = findMock(url, testMode)) return response(*mocked, location);

    const bool idempotent = config.method == "GET" || config.method == "PUT" ||
                            config.method == "DELETE";
    const int retries = idempotent || config.allowUnsafeRetry ? config.retries : 0;
    for (int attempt = 0;; ++attempt) {
        try {
            network::HttpOptions options;
            options.headers = config.headers;
            options.timeoutMilliseconds = config.timeoutMilliseconds;
            Value raw = network::httpRequest(config.method, url, config.body, options, location);
            const auto object = std::get<std::shared_ptr<ValueObject>>(raw.data);
            const auto status = std::get<std::int64_t>(object->at("status").data);
            if (status >= 500 && attempt < retries) {
                std::this_thread::sleep_for(std::chrono::duration<double>(
                    config.backoffSeconds * std::pow(2.0, static_cast<double>(attempt))));
                continue;
            }
            return response(std::move(raw), location);
        } catch (const SnakeError&) {
            if (attempt >= retries) throw;
            std::this_thread::sleep_for(std::chrono::duration<double>(
                config.backoffSeconds * std::pow(2.0, static_cast<double>(attempt))));
        }
    }
}

class HttpRequest final : public NativeResource,
                          public std::enable_shared_from_this<HttpRequest> {
public:
    HttpRequest(std::string method, std::string url) {
        config_.method = std::move(method);
        config_.url = std::move(url);
    }

    std::string kind() const override { return "http_request"; }

    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override {
        if (method == "header") {
            requireCount(args, 2, named, location, "http_request.header");
            setHeader(config_.headers, stringValue(args[0], location, "header name"),
                      stringValue(args[1], location, "header value"), location);
            return Value::native(shared_from_this());
        }
        if (method == "query") {
            requireCount(args, 2, named, location, "http_request.query");
            config_.query.emplace_back(stringValue(args[0], location, "query key"), args[1].display());
            return Value::native(shared_from_this());
        }
        if (method == "json_body") {
            requireCount(args, 1, named, location, "http_request.json_body");
            config_.body = json::stringify(args[0], location);
            setHeader(config_.headers, "content-type", "application/json", location);
            return Value::native(shared_from_this());
        }
        if (method == "form_body") {
            requireCount(args, 1, named, location, "http_request.form_body");
            if (args[0].type != ValueType::Dict) {
                throw SnakeError(ErrorKind::Type, location, "http_request.form_body expected dict.");
            }
            const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(args[0].data);
            std::ostringstream body;
            for (std::size_t i = 0; i < dictionary->entries.size(); ++i) {
                if (i) body << '&';
                body << urlEncode(dictionary->entries[i].first) << '='
                     << urlEncode(dictionary->entries[i].second.display());
            }
            config_.body = body.str();
            setHeader(config_.headers, "content-type", "application/x-www-form-urlencoded", location);
            return Value::native(shared_from_this());
        }
        if (method == "timeout") {
            requireCount(args, 1, named, location, "http_request.timeout");
            config_.timeoutMilliseconds = intValue(args[0], location, "timeout");
            if (config_.timeoutMilliseconds < 1 || config_.timeoutMilliseconds > 300000) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "HTTP timeout must be from 1 through 300000 milliseconds.");
            }
            return Value::native(shared_from_this());
        }
        if (method == "retry") {
            if (args.size() != 2 || named.size() > 1 ||
                (!named.empty() && !named.contains("allow_unsafe"))) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "http_request.retry expects count, backoff_seconds, and optional allow_unsafe=bool.");
            }
            config_.retries = static_cast<int>(intValue(args[0], location, "retry count"));
            if (!args[1].isNumeric()) throw SnakeError(ErrorKind::Type, location, "Retry backoff expected int or float.");
            config_.backoffSeconds = numericAsDouble(args[1]);
            if (const auto unsafe = named.find("allow_unsafe"); unsafe != named.end()) {
                if (unsafe->second.type != ValueType::Bool) throw SnakeError(ErrorKind::Type, location, "allow_unsafe expected bool.");
                config_.allowUnsafeRetry = std::get<bool>(unsafe->second.data);
            }
            if (config_.retries < 0 || config_.retries > 10 || config_.backoffSeconds < 0.0 || config_.backoffSeconds > 60.0) {
                throw SnakeError(ErrorKind::Runtime, location, "HTTP retry count must be 0..10 and backoff 0..60 seconds.");
            }
            return Value::native(shared_from_this());
        }
        if (method == "basic_auth") {
            requireCount(args, 2, named, location, "http_request.basic_auth");
            const std::string credentials = stringValue(args[0], location, "user") + ":" +
                                            stringValue(args[1], location, "password");
            setHeader(config_.headers, "authorization", "Basic " + base64(credentials), location);
            return Value::native(shared_from_this());
        }
        if (method == "bearer_auth") {
            requireCount(args, 1, named, location, "http_request.bearer_auth");
            setHeader(config_.headers, "authorization",
                      "Bearer " + stringValue(args[0], location, "token"), location);
            return Value::native(shared_from_this());
        }
        if (method == "send") {
            requireCount(args, 0, named, location, "http_request.send");
            const RequestConfig copy = config_;
            const bool testMode = interpreter.testMode();
            return async::start([copy, testMode, location] {
                return executeRequest(copy, testMode, location);
            }, location);
        }
        throw SnakeError(ErrorKind::Name, location,
                         "http_request has no method '" + std::string(method) + "'.");
    }

private:
    RequestConfig config_;
};

std::string normalizedMethod(std::string method, const SourceLocation& location) {
    std::transform(method.begin(), method.end(), method.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    static const std::vector<std::string> valid = {"GET", "POST", "PUT", "PATCH", "DELETE"};
    if (std::find(valid.begin(), valid.end(), method) == valid.end()) {
        throw SnakeError(ErrorKind::Network, location,
                         "HTTP method must be GET, POST, PUT, PATCH, or DELETE.");
    }
    return method;
}

} // namespace

Value request(const std::string& method, const std::string& url,
              const SourceLocation& location) {
    return Value::native(std::make_shared<HttpRequest>(normalizedMethod(method, location), url));
}

Value start(const std::string& method, const std::string& url,
            const std::string& body, const Value& headers,
            std::int64_t timeoutMilliseconds, bool testMode,
            const SourceLocation& location) {
    RequestConfig config;
    config.method = normalizedMethod(method, location);
    config.url = url;
    config.body = body;
    config.headers = headers;
    config.timeoutMilliseconds = timeoutMilliseconds;
    return async::start([config, testMode, location] {
        return executeRequest(config, testMode, location);
    }, location);
}

Value response(Value raw, const SourceLocation& location) {
    Value status;
    Value headers;
    Value body;
    if (raw.type == ValueType::Object) {
        const auto object = std::get<std::shared_ptr<ValueObject>>(raw.data);
        if (const auto found = object->find("status"); found != object->end()) status = found->second;
        if (const auto found = object->find("headers"); found != object->end()) headers = found->second;
        if (const auto found = object->find("body"); found != object->end()) body = found->second;
    } else if (raw.type == ValueType::Dict) {
        status = dictionaryField(raw, "status");
        headers = dictionaryField(raw, "headers");
        body = dictionaryField(raw, "body");
    } else if (raw.type == ValueType::Native) {
        return raw;
    } else {
        throw SnakeError(ErrorKind::Type, location,
                         "HTTP mock response expected object or dict.");
    }
    if (status.type == ValueType::None) status = Value::integer(200);
    if (headers.type == ValueType::None) headers = Value::dictionary();
    if (body.type == ValueType::None) body = Value::string("");
    if (status.type != ValueType::Int || headers.type != ValueType::Dict || body.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location,
                         "HTTP response requires int status, dict headers, and str body.");
    }
    return Value::native(std::make_shared<HttpResponse>(std::get<std::int64_t>(status.data),
                                                        std::move(headers),
                                                        std::get<std::string>(body.data)));
}

Value result(const Value& awaitable, const SourceLocation& location) {
    return async::await(awaitable, location);
}

bool isDone(const Value& awaitable, const SourceLocation& location) {
    return async::requireAwaitable(awaitable, location, "net.http.is_done")->isDone();
}

void cancel(const Value& awaitable, const SourceLocation& location) {
    async::cancel(awaitable, location);
}

void mock(const std::string& pattern, Value mockResponse, bool testMode,
          const SourceLocation& location) {
    if (!testMode) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "net.http.mock is available only while SNK test is running.");
    }
    (void)response(mockResponse, location);
    std::lock_guard lock(mocksMutex);
    mocks.emplace_back(pattern, std::move(mockResponse));
}

void clearMocks() {
    std::lock_guard lock(mocksMutex);
    mocks.clear();
}

std::string urlEncode(const std::string& value) {
    std::ostringstream output;
    output << std::uppercase << std::hex;
    for (unsigned char ch : value) {
        if (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            output << static_cast<char>(ch);
        } else {
            output << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(ch);
        }
    }
    return output.str();
}

std::string buildUrl(const std::string& base, const Value& pathSegments,
                     const Value& query, const SourceLocation& location) {
    if (pathSegments.type != ValueType::List || query.type != ValueType::Dict) {
        throw SnakeError(ErrorKind::Type, location,
                         "net.url.build expects a list of path segments and a query dict.");
    }
    std::string result = base;
    const auto segments = std::get<std::shared_ptr<ValueList>>(pathSegments.data);
    for (const auto& segment : *segments) {
        if (segment.type != ValueType::Str) throw SnakeError(ErrorKind::Type, location, "URL path segments must be str.");
        if (!result.ends_with('/')) result.push_back('/');
        result += urlEncode(std::get<std::string>(segment.data));
    }
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(query.data);
    for (std::size_t i = 0; i < dictionary->entries.size(); ++i) {
        result.push_back(result.find('?') == std::string::npos ? '?' : '&');
        result += urlEncode(dictionary->entries[i].first) + "=" +
                  urlEncode(dictionary->entries[i].second.display());
    }
    return result;
}

} // namespace snake::http_runtime
