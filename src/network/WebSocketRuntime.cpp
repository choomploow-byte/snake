#include "network/WebSocketRuntime.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "network/Network.h"
#include "runtime/AsyncRuntime.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace snake::websocket_runtime {

namespace {

class WebSocket final : public NativeResource,
                        public std::enable_shared_from_this<WebSocket> {
public:
    explicit WebSocket(std::int64_t handle)
        : handle_(handle), lastActivity_(std::chrono::steady_clock::now()) {}

    ~WebSocket() override { close(); }

    std::string kind() const override { return "websocket"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        if (!named.empty()) {
            throw SnakeError(ErrorKind::Syntax, location,
                             "websocket methods do not accept named arguments.");
        }
        if (method == "is_open") {
            requireCount(args, 0, location, method);
            return Value::boolean(isOpen());
        }
        if (method == "send_text") {
            requireCount(args, 1, location, method);
            requireString(args[0], location, "websocket.send_text text");
            network::websocketSendText(handle_, std::get<std::string>(args[0].data), location);
            touch();
            return Value::none();
        }
        if (method == "send_binary") {
            requireCount(args, 1, location, method);
            network::websocketSendBinary(handle_, args[0], location);
            touch();
            return Value::none();
        }
        if (method == "start_receive") {
            requireCount(args, 0, location, method);
            return startReceive(location);
        }
        if (method == "on_message" || method == "on_close" || method == "on_pong") {
            requireCount(args, 1, location, method);
            if (args[0].type != ValueType::Function) {
                throw SnakeError(ErrorKind::Type, location,
                                 "websocket callback expected fn, got " + args[0].typeName() + ".");
            }
            if (method == "on_message") onMessage_ = args[0];
            else if (method == "on_close") onClose_ = args[0];
            else onPong_ = args[0];
            return Value::native(shared_from_this());
        }
        if (method == "set_heartbeat") {
            requireCount(args, 1, location, method);
            if (!args[0].isNumeric()) throw SnakeError(ErrorKind::Type, location, "Heartbeat interval expected int or float.");
            heartbeatSeconds_ = numericAsDouble(args[0]);
            if (heartbeatSeconds_ < 1.0 || heartbeatSeconds_ > 3600.0) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "Heartbeat interval must be from 1 through 3600 seconds.");
            }
            return Value::native(shared_from_this());
        }
        if (method == "set_max_payload") {
            requireCount(args, 1, location, method);
            if (args[0].type != ValueType::Int) throw SnakeError(ErrorKind::Type, location, "Payload limit expected int.");
            const auto limit = std::get<std::int64_t>(args[0].data);
            if (limit < 1 || limit > 16 * 1024 * 1024) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "WebSocket payload limit must be from 1 byte through 16 MiB.");
            }
            maxPayloadBytes_ = static_cast<std::size_t>(limit);
            return Value::native(shared_from_this());
        }
        if (method == "close") {
            if (args.size() > 2) throw SnakeError(ErrorKind::Runtime, location, "websocket.close expected optional code and reason.");
            closeCode_ = args.empty() ? 1000 : requireInt(args[0], location, "websocket close code");
            closeReason_ = args.size() < 2 ? "closed" : requireString(args[1], location, "websocket close reason");
            closeWithLocation(location);
            return Value::none();
        }
        throw SnakeError(ErrorKind::Name, location,
                         "websocket has no method '" + std::string(method) + "'.");
    }

    bool isOpen() const {
        return open_ && network::websocketIsOpen(handle_);
    }

    Value startReceive(const SourceLocation& location) {
        const auto handle = handle_;
        const auto limit = maxPayloadBytes_;
        return async::start([handle, limit, location] {
            return network::websocketReceive(handle, limit, location);
        }, location);
    }

    void pump(Interpreter& interpreter, const SourceLocation& location) {
        if (!isOpen()) {
            fireClose(interpreter, location);
            return;
        }
        if (onMessage_.type == ValueType::None && onClose_.type == ValueType::None &&
            onPong_.type == ValueType::None) return;

        if (pendingReceive_.type == ValueType::None) pendingReceive_ = startReceive(location);
        const auto pending = async::requireAwaitable(pendingReceive_, location, "websocket receive");
        if (pending->isDone()) {
            try {
                Value message = pending->await(location);
                pendingReceive_ = Value::none();
                touch();
                const auto object = std::get<std::shared_ptr<ValueObject>>(message.data);
                const std::string kind = std::get<std::string>(object->at("kind").data);
                if (kind == "close") {
                    open_ = false;
                    if (const auto code = object->find("code"); code != object->end() &&
                        code->second.type == ValueType::Int) {
                        closeCode_ = std::get<std::int64_t>(code->second.data);
                    }
                    if (const auto reason = object->find("reason"); reason != object->end() &&
                        reason->second.type == ValueType::Str &&
                        !std::get<std::string>(reason->second.data).empty()) {
                        closeReason_ = std::get<std::string>(reason->second.data);
                    } else {
                        closeReason_ = "remote close";
                    }
                    fireClose(interpreter, location);
                } else if (onMessage_.type == ValueType::Function) {
                    (void)interpreter.callFunctionValue(onMessage_, {message}, location);
                }
            } catch (const SnakeError& error) {
                pendingReceive_ = Value::none();
                open_ = false;
                closeCode_ = 1006;
                closeReason_ = error.what();
                fireClose(interpreter, location);
            }
        }

        if (heartbeatSeconds_ > 0.0 && isOpen()) {
            const auto grace = std::chrono::duration<double>(heartbeatSeconds_ * 2.0);
            if (std::chrono::steady_clock::now() - lastActivity_ > grace) {
                closeCode_ = 1006;
                closeReason_ = "heartbeat grace period expired";
                closeWithLocation(location);
                fireClose(interpreter, location);
            }
        }
    }

    void close() noexcept override {
        try {
            closeWithLocation(SourceLocation("<websocket cleanup>", 1, 1));
        } catch (...) {
        }
    }

private:
    static void requireCount(const std::vector<Value>& args, std::size_t count,
                             const SourceLocation& location, std::string_view method) {
        if (args.size() != count) {
            throw SnakeError(ErrorKind::Runtime, location,
                             "websocket." + std::string(method) + " expected " +
                                 std::to_string(count) + " argument(s).");
        }
    }

    static std::string requireString(const Value& value, const SourceLocation& location,
                                     const std::string& context) {
        if (value.type != ValueType::Str) throw SnakeError(ErrorKind::Type, location, context + " expected str.");
        return std::get<std::string>(value.data);
    }

    static std::int64_t requireInt(const Value& value, const SourceLocation& location,
                                   const std::string& context) {
        if (value.type != ValueType::Int) throw SnakeError(ErrorKind::Type, location, context + " expected int.");
        return std::get<std::int64_t>(value.data);
    }

    void touch() { lastActivity_ = std::chrono::steady_clock::now(); }

    void closeWithLocation(const SourceLocation& location) {
        if (!open_) return;
        if (pendingReceive_.type == ValueType::Native) async::cancel(pendingReceive_, location);
        network::websocketClose(handle_, location);
        open_ = false;
    }

    void fireClose(Interpreter& interpreter, const SourceLocation& location) {
        if (closeNotified_ || onClose_.type != ValueType::Function) return;
        closeNotified_ = true;
        (void)interpreter.callFunctionValue(onClose_,
                                            {Value::integer(closeCode_), Value::string(closeReason_)},
                                            location);
    }

    std::int64_t handle_ = 0;
    std::size_t maxPayloadBytes_ = 1024 * 1024;
    bool open_ = true;
    bool closeNotified_ = false;
    std::int64_t closeCode_ = 1000;
    std::string closeReason_ = "closed";
    double heartbeatSeconds_ = 0.0;
    std::chrono::steady_clock::time_point lastActivity_;
    Value onMessage_ = Value::none();
    Value onClose_ = Value::none();
    Value onPong_ = Value::none();
    Value pendingReceive_ = Value::none();
};

std::mutex resourcesMutex;
std::vector<std::weak_ptr<WebSocket>> resources;

Value makeSocket(std::int64_t handle) {
    auto socket = std::make_shared<WebSocket>(handle);
    {
        std::lock_guard lock(resourcesMutex);
        resources.push_back(socket);
    }
    return Value::native(std::move(socket));
}

} // namespace

Value startConnect(const std::string& url, std::int64_t timeoutMilliseconds,
                   const SourceLocation& location) {
    return async::start([url, timeoutMilliseconds, location] {
        return makeSocket(network::websocketConnect(url, timeoutMilliseconds, location));
    }, location);
}

void pump(Interpreter& interpreter, const SourceLocation& location) {
    std::vector<std::shared_ptr<WebSocket>> active;
    {
        std::lock_guard lock(resourcesMutex);
        resources.erase(std::remove_if(resources.begin(), resources.end(),
                                       [&](const auto& weak) {
                                           if (auto resource = weak.lock()) {
                                               active.push_back(std::move(resource));
                                               return false;
                                           }
                                           return true;
                                       }), resources.end());
    }
    for (const auto& resource : active) resource->pump(interpreter, location);
}

void shutdown() {
    std::vector<std::shared_ptr<WebSocket>> active;
    {
        std::lock_guard lock(resourcesMutex);
        for (const auto& weak : resources) {
            if (auto resource = weak.lock()) active.push_back(std::move(resource));
        }
        resources.clear();
    }
    for (const auto& resource : active) resource->close();
}

} // namespace snake::websocket_runtime
