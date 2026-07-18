#include "discord/DiscordRuntime.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "json/Json.h"
#include "network/HttpRuntime.h"
#include "network/Network.h"
#include "network/WebSocketRuntime.h"
#include "runtime/AsyncRuntime.h"
#include "monocypher-ed25519.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <memory>
#include <mutex>
#include <map>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace snake::discord_runtime {

namespace {

std::vector<std::uint8_t> decodeHex(const std::string& value, std::size_t expected,
                                    const SourceLocation& location,
                                    const std::string& context) {
    if (value.size() != expected * 2) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " must contain " + std::to_string(expected * 2) + " hexadecimal characters.");
    }
    const auto nibble = [&](char ch) -> std::uint8_t {
        if (ch >= '0' && ch <= '9') return static_cast<std::uint8_t>(ch - '0');
        if (ch >= 'a' && ch <= 'f') return static_cast<std::uint8_t>(ch - 'a' + 10);
        if (ch >= 'A' && ch <= 'F') return static_cast<std::uint8_t>(ch - 'A' + 10);
        throw SnakeError(ErrorKind::Type, location, context + " contains a non-hexadecimal character.");
    };
    std::vector<std::uint8_t> result(expected);
    for (std::size_t index = 0; index < expected; ++index) {
        result[index] = static_cast<std::uint8_t>((nibble(value[index * 2]) << 4) | nibble(value[index * 2 + 1]));
    }
    return result;
}

Value property(const Value& value, std::string_view name, const SourceLocation& location) {
    if (value.type != ValueType::Native) {
        throw SnakeError(ErrorKind::Type, location, "discord.verify_interaction expected an HTTP server request.");
    }
    const auto resource = std::get<std::shared_ptr<NativeResource>>(value.data);
    if (!resource) throw SnakeError(ErrorKind::Runtime, location, "HTTP server request is closed.");
    const auto result = resource->property(name, location);
    if (!result) throw SnakeError(ErrorKind::Type, location, "HTTP server request has no " + std::string(name) + " property.");
    return *result;
}

std::string header(const Value& headers, const std::string& name,
                   const SourceLocation& location) {
    if (headers.type != ValueType::Dict) throw SnakeError(ErrorKind::Type, location, "HTTP request headers must be a dict.");
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(headers.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& entry) { return entry.first == name; });
    if (found == dictionary->entries.end() || found->second.type != ValueType::Str) return {};
    return std::get<std::string>(found->second.data);
}

constexpr const char* kDiscordApi = "https://discord.com/api/v10";
constexpr const char* kDiscordGateway = "wss://gateway.discord.gg/?v=10&encoding=json";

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
    if (value.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected str, got " + value.typeName() + ".");
    }
    return std::get<std::string>(value.data);
}

Value field(const Value& value, const std::string& name, const SourceLocation& location,
            bool required = true) {
    if (value.type == ValueType::Object) {
        const auto object = std::get<std::shared_ptr<ValueObject>>(value.data);
        if (const auto found = object->find(name); found != object->end()) return found->second;
    } else if (value.type == ValueType::Dict) {
        const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                        [&](const auto& item) { return item.first == name; });
        if (found != dictionary->entries.end()) return found->second;
    }
    if (!required) return Value::none();
    throw SnakeError(ErrorKind::Type, location,
                     "Discord value is missing required field '" + name + "'.", "discord_api");
}

void dictionarySet(Value& dictionaryValue, const std::string& key, Value value) {
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& item) { return item.first == key; });
    if (found == dictionary->entries.end()) dictionary->entries.emplace_back(key, std::move(value));
    else found->second = std::move(value);
}

Value discordRequest(const std::string& method, const std::string& url,
                     const Value& payload, const std::string& token,
                     const SourceLocation& location) {
    network::HttpOptions options;
    options.timeoutMilliseconds = 15000;
    options.headers = Value::dictionary();
    if (!token.empty()) {
        dictionarySet(options.headers, "authorization", Value::string("Bot " + token));
    }
    dictionarySet(options.headers, "content-type", Value::string("application/json"));
    const std::string body = payload.type == ValueType::None ? "" : json::stringify(payload, location);
    for (int attempt = 0; attempt < 6; ++attempt) {
        const Value raw = network::httpRequest(method, url, body, options, location);
        const auto object = std::get<std::shared_ptr<ValueObject>>(raw.data);
        const auto status = std::get<std::int64_t>(object->at("status").data);
        if (status == 429) {
            if (attempt == 5) {
                throw SnakeError(ErrorKind::Network, location,
                                 "Discord rate-limit lockout persisted after retries.", "rate_limited");
            }
            double retrySeconds = 1.0;
            try {
                const Value data = json::parse(std::get<std::string>(object->at("body").data), location);
                const Value retry = field(data, "retry_after", location, false);
                if (retry.isNumeric()) retrySeconds = std::min(60.0, numericAsDouble(retry));
            } catch (const SnakeError&) {
            }
            std::this_thread::sleep_for(std::chrono::duration<double>(retrySeconds));
            continue;
        }
        if (status < 200 || status > 299) {
            throw SnakeError(ErrorKind::Network, location,
                             "Discord API returned HTTP " + std::to_string(status) + ".", "discord_api");
        }
        return http_runtime::response(raw, location);
    }
    throw SnakeError(ErrorKind::Internal, location, "Discord request retry loop ended unexpectedly.");
}

Value contentPayload(const std::string& text) {
    Value payload = Value::dictionary();
    dictionarySet(payload, "content", Value::string(text));
    return payload;
}

Value messagePayload(const Value& message, const SourceLocation& location,
                     const std::string& context) {
    if (message.type == ValueType::Str) {
        return contentPayload(std::get<std::string>(message.data));
    }
    if (message.type != ValueType::Dict) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected str or dict, got " + message.typeName() + ".");
    }
    Value payload = Value::dictionary();
    const auto source = std::get<std::shared_ptr<ValueDictionary>>(message.data);
    for (const auto& [key, value] : source->entries) dictionarySet(payload, key, value);

    const Value content = field(payload, "content", location, false);
    if (content.type != ValueType::None && content.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location, context + " content field expected str.");
    }
    const Value embeds = field(payload, "embeds", location, false);
    if (embeds.type != ValueType::None && embeds.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location, context + " embeds field expected list.");
    }
    const Value components = field(payload, "components", location, false);
    if (components.type != ValueType::None && components.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location, context + " components field expected list.");
    }
    return payload;
}

std::string payloadText(const Value& payload) {
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(payload.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [](const auto& item) { return item.first == "content"; });
    if (found == dictionary->entries.end() || found->second.type != ValueType::Str) return {};
    return std::get<std::string>(found->second.data);
}

std::string gatewayCloseDescription(std::int64_t code) {
    switch (code) {
    case 4000: return "unknown gateway error";
    case 4001: return "unknown gateway opcode";
    case 4002: return "gateway decode error";
    case 4003: return "gateway was not authenticated";
    case 4004: return "authentication failed; reset the bot token in the Discord Developer Portal";
    case 4005: return "gateway was already authenticated";
    case 4007: return "invalid gateway sequence";
    case 4008: return "gateway rate limit reached";
    case 4009: return "gateway session timed out";
    case 4010: return "invalid gateway shard";
    case 4011: return "Discord requires this bot to use sharding";
    case 4012: return "invalid Discord Gateway API version";
    case 4013: return "invalid gateway intents";
    case 4014: return "disallowed gateway intent; enable the required privileged intent in the Discord Developer Portal";
    default: return "gateway connection closed";
    }
}

bool fatalGatewayClose(std::int64_t code) {
    return code == 4004 || (code >= 4010 && code <= 4014);
}

Value normalizeSlashOptions(const Value& options, const SourceLocation& location) {
    if (options.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location, "Slash command options expected list.");
    }
    static const std::unordered_map<std::string, std::int64_t> optionTypes{
        {"string", 3}, {"str", 3}, {"integer", 4}, {"int", 4},
        {"boolean", 5}, {"bool", 5}, {"user", 6}, {"channel", 7},
    };
    ValueList normalized;
    const auto values = std::get<std::shared_ptr<ValueList>>(options.data);
    normalized.reserve(values->size());
    for (const Value& option : *values) {
        if (option.type != ValueType::Dict) {
            throw SnakeError(ErrorKind::Type, location, "Each slash command option must be a dict.");
        }
        (void)stringValue(field(option, "name", location), location, "Slash option name");
        (void)stringValue(field(option, "description", location), location, "Slash option description");
        const Value type = field(option, "type", location);
        std::int64_t typeCode = 0;
        if (type.type == ValueType::Str) {
            std::string typeName = std::get<std::string>(type.data);
            std::transform(typeName.begin(), typeName.end(), typeName.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            const auto found = optionTypes.find(typeName);
            if (found == optionTypes.end()) {
                throw SnakeError(ErrorKind::Type, location,
                                 "Slash option type must be string, int, bool, user, or channel.");
            }
            typeCode = found->second;
        } else if (type.type == ValueType::Int) {
            typeCode = std::get<std::int64_t>(type.data);
            if (typeCode < 3 || typeCode > 7) {
                throw SnakeError(ErrorKind::Type, location,
                                 "Discord slash option type code must be between 3 and 7.");
            }
        } else {
            throw SnakeError(ErrorKind::Type, location, "Slash option type expected str or int.");
        }
        const Value required = field(option, "required", location, false);
        if (required.type != ValueType::None && required.type != ValueType::Bool) {
            throw SnakeError(ErrorKind::Type, location, "Slash option required field expected bool.");
        }
        Value copy = Value::dictionary();
        const auto source = std::get<std::shared_ptr<ValueDictionary>>(option.data);
        for (const auto& [key, value] : source->entries) dictionarySet(copy, key, value);
        dictionarySet(copy, "type", Value::integer(typeCode));
        normalized.push_back(std::move(copy));
    }
    return Value::list(std::move(normalized));
}

class DiscordClient final : public NativeResource,
                            public std::enable_shared_from_this<DiscordClient> {
public:
    DiscordClient(std::string token, bool mock)
        : token_(std::move(token)), mock_(mock) {}

    ~DiscordClient() override { close(); }
    std::string kind() const override { return mock_ ? "discord_mock_client" : "discord_client"; }

    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override {
        const std::string methodName(method);
        if (methodName.starts_with("on_")) {
            requireCount(args, 1, named, location, "discord_client." + methodName);
            if (args[0].type != ValueType::Function) throw SnakeError(ErrorKind::Type, location, "Discord event callback expected fn.");
            callbacks_[methodName.substr(3)] = args[0];
            return Value::native(shared_from_this());
        }
        if (method == "send") {
            requireCount(args, 2, named, location, "discord_client.send");
            return send(interpreter, "send", stringValue(args[0], location, "channel id"),
                        args[1], Value::none(), location);
        }
        if (method == "reply") {
            requireCount(args, 2, named, location, "discord_client.reply");
            const std::string channel = stringValue(field(args[0], "channel_id", location), location, "message channel_id");
            return send(interpreter, "reply", channel, args[1], args[0], location);
        }
        if (method == "respond" || method == "update") {
            requireCount(args, 2, named, location, "discord_client." + std::string(method));
            const std::string id = stringValue(field(args[0], "id", location), location, "interaction id");
            const std::string interactionToken = stringValue(field(args[0], "token", location), location, "interaction token");
            Value data = messagePayload(args[1], location, "interaction response");
            if (mock_) return record(std::string(method), id, data, args[0]);
            Value payload = Value::dictionary();
            dictionarySet(payload, "type", Value::integer(method == "respond" ? 4 : 7));
            dictionarySet(payload, "data", data);
            return async::start([id, interactionToken, payload, location] {
                return discordRequest("POST", std::string(kDiscordApi) + "/interactions/" + id + "/" +
                                      interactionToken + "/callback", payload, "", location);
            }, location);
        }
        if (method == "defer") {
            if (args.empty() || args.size() > 2 || !named.empty()) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "discord_client.defer expects interaction and optional ephemeral bool.");
            }
            const std::string id = stringValue(field(args[0], "id", location), location, "interaction id");
            const std::string interactionToken = stringValue(field(args[0], "token", location), location, "interaction token");
            bool ephemeral = false;
            if (args.size() == 2) {
                if (args[1].type != ValueType::Bool) {
                    throw SnakeError(ErrorKind::Type, location, "discord_client.defer ephemeral flag expected bool.");
                }
                ephemeral = std::get<bool>(args[1].data);
            }
            Value data = Value::dictionary();
            if (ephemeral) dictionarySet(data, "flags", Value::integer(64));
            if (mock_) return record("defer", id, data, args[0]);
            Value payload = Value::dictionary();
            dictionarySet(payload, "type", Value::integer(5));
            dictionarySet(payload, "data", data);
            return async::start([id, interactionToken, payload, location] {
                return discordRequest("POST", std::string(kDiscordApi) + "/interactions/" + id + "/" +
                                      interactionToken + "/callback", payload, "", location);
            }, location);
        }
        if (method == "followup") {
            requireCount(args, 2, named, location, "discord_client.followup");
            const std::string applicationId = stringValue(field(args[0], "application_id", location), location,
                                                          "interaction application_id");
            const std::string interactionToken = stringValue(field(args[0], "token", location), location,
                                                             "interaction token");
            Value payload = messagePayload(args[1], location, "interaction followup");
            if (mock_) return record("followup", applicationId, payload, args[0]);
            return async::start([applicationId, interactionToken, payload, location] {
                return discordRequest("POST", std::string(kDiscordApi) + "/webhooks/" + applicationId + "/" +
                                      interactionToken, payload, "", location);
            }, location);
        }
        if (method == "register_slash_command") {
            if (args.size() < 3 || args.size() > 4 || !named.empty()) {
                throw SnakeError(ErrorKind::Runtime, location,
                                 "register_slash_command expects name, description, options, and optional guild_id.");
            }
            Value descriptor = Value::dictionary();
            dictionarySet(descriptor, "name", Value::string(stringValue(args[0], location, "command name")));
            dictionarySet(descriptor, "description", Value::string(stringValue(args[1], location, "command description")));
            dictionarySet(descriptor, "options", normalizeSlashOptions(args[2], location));
            if (args.size() == 4) {
                dictionarySet(descriptor, "guild_id",
                              Value::string(stringValue(args[3], location, "guild id")));
            }
            commands_.push_back(descriptor);
            commandsPublished_ = false;
            return Value::none();
        }
        if (method == "start") {
            requireCount(args, 0, named, location, "discord_client.start");
            start(location);
            return Value::none();
        }
        if (method == "run") {
            requireCount(args, 0, named, location, "discord_client.run");
            start(location);
            while (active_ && !interpreter.interrupted()) {
                pump(interpreter, location);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            return Value::none();
        }
        if (method == "stop" || method == "close") {
            requireCount(args, 0, named, location, "discord_client.close");
            close();
            return Value::none();
        }
        if (method == "emit") {
            requireCount(args, 2, named, location, "discord_client.emit");
            if (!mock_) throw SnakeError(ErrorKind::Runtime, location, "discord_client.emit is available only on mock clients.");
            dispatch(interpreter, stringValue(args[0], location, "event name"), args[1], location);
            return Value::none();
        }
        if (method == "sent_messages") {
            requireCount(args, 0, named, location, "discord_client.sent_messages");
            return Value::list(sent_);
        }
        if (method == "registered_commands") {
            requireCount(args, 0, named, location, "discord_client.registered_commands");
            return Value::list(commands_);
        }
        if (method == "gateway_intents") {
            requireCount(args, 0, named, location, "discord_client.gateway_intents");
            return Value::integer(gatewayIntents());
        }
        if (method == "clear_sent") {
            requireCount(args, 0, named, location, "discord_client.clear_sent");
            sent_.clear();
            return Value::none();
        }
        throw SnakeError(ErrorKind::Name, location,
                         kind() + " has no method '" + methodName + "'.");
    }

    void start(const SourceLocation& location) {
        if (active_ || mock_) return;
        active_ = true;
        reconnectAt_ = std::chrono::steady_clock::now();
        beginConnect(location);
    }

    bool active() const { return active_; }

    void pump(Interpreter& interpreter, const SourceLocation& location) {
        if (!active_ || mock_) return;
        for (auto iterator = pendingRest_.begin(); iterator != pendingRest_.end();) {
            const auto pending = async::requireAwaitable(*iterator, location, "Discord command publication");
            if (!pending->isDone()) { ++iterator; continue; }
            try {
                (void)pending->await(location);
                iterator = pendingRest_.erase(iterator);
            } catch (...) {
                pendingRest_.erase(iterator);
                throw;
            }
        }
        if (gateway_.type == ValueType::None) {
            if (connect_.type == ValueType::Native) {
                const auto pending = async::requireAwaitable(connect_, location, "Discord gateway connect");
                if (!pending->isDone()) return;
                try {
                    gateway_ = pending->await(location);
                    connect_ = Value::none();
                    restarts_ = 0;
                    pendingReceive_ = Value::none();
                } catch (const SnakeError& error) {
                    connect_ = Value::none();
                    if (!scheduleReconnect()) {
                        throw SnakeError(ErrorKind::Network, location,
                                         "Discord gateway connection failed after 6 attempts: " +
                                             std::string(error.what()),
                                         "discord_gateway");
                    }
                }
                return;
            }
            if (std::chrono::steady_clock::now() >= reconnectAt_) beginConnect(location);
            return;
        }

        auto gateway = std::get<std::shared_ptr<NativeResource>>(gateway_.data);
        if (heartbeatInterval_ > 0.0 && std::chrono::steady_clock::now() >= nextHeartbeat_) {
            Value heartbeat = Value::dictionary();
            dictionarySet(heartbeat, "op", Value::integer(1));
            dictionarySet(heartbeat, "d", sequence_ < 0 ? Value::none() : Value::integer(sequence_));
            (void)gateway->invoke(interpreter, "send_text", {Value::string(json::stringify(heartbeat, location))}, {}, location);
            nextHeartbeat_ = std::chrono::steady_clock::now() +
                std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>(heartbeatInterval_));
        }
        if (pendingReceive_.type == ValueType::None) {
            pendingReceive_ = gateway->invoke(interpreter, "start_receive", {}, {}, location);
        }
        const auto pending = async::requireAwaitable(pendingReceive_, location, "Discord gateway receive");
        if (!pending->isDone()) return;
        Value message;
        try {
            message = pending->await(location);
        } catch (const SnakeError& error) {
            gateway_ = Value::none();
            pendingReceive_ = Value::none();
            if (!scheduleReconnect()) {
                throw SnakeError(ErrorKind::Network, location,
                                 "Discord gateway receive failed after 6 attempts: " +
                                     std::string(error.what()),
                                 "discord_gateway");
            }
            return;
        }
        pendingReceive_ = Value::none();
        const std::string messageKind = stringValue(field(message, "kind", location), location,
                                                    "gateway message kind");
        if (messageKind == "close") {
            const Value codeValue = field(message, "code", location, false);
            const std::int64_t code = codeValue.type == ValueType::Int
                ? std::get<std::int64_t>(codeValue.data) : 1006;
            const Value reasonValue = field(message, "reason", location, false);
            const std::string reason = reasonValue.type == ValueType::Str
                ? std::get<std::string>(reasonValue.data) : std::string();
            gateway_ = Value::none();
            std::string detail = gatewayCloseDescription(code) + " (close code " +
                                 std::to_string(code) + ")";
            if (!reason.empty()) detail += ": " + reason;
            if (fatalGatewayClose(code)) {
                active_ = false;
                throw SnakeError(ErrorKind::Network, location,
                                 "Discord " + detail + ".", "discord_gateway");
            }
            if (!scheduleReconnect()) {
                throw SnakeError(ErrorKind::Network, location,
                                 "Discord " + detail + " after 6 attempts.", "discord_gateway");
            }
            return;
        }
        if (messageKind != "text") {
            throw SnakeError(ErrorKind::Network, location,
                             "Discord Gateway returned an unexpected binary message.",
                             "discord_gateway");
        }
        const std::string payload = stringValue(field(message, "text", location), location,
                                                "gateway payload");
        handleGateway(interpreter, json::parse(payload, location), location);
    }

    void close() noexcept override {
        active_ = false;
        try {
            if (connect_.type == ValueType::Native) async::cancel(connect_, SourceLocation("<discord cleanup>", 1, 1));
            if (pendingReceive_.type == ValueType::Native) async::cancel(pendingReceive_, SourceLocation("<discord cleanup>", 1, 1));
            for (const Value& pending : pendingRest_) {
                if (pending.type == ValueType::Native) async::cancel(pending, SourceLocation("<discord cleanup>", 1, 1));
            }
            if (gateway_.type == ValueType::Native) {
                const auto resource = std::get<std::shared_ptr<NativeResource>>(gateway_.data);
                resource->close();
            }
        } catch (...) {
        }
        connect_ = Value::none();
        pendingReceive_ = Value::none();
        pendingRest_.clear();
        gateway_ = Value::none();
    }

private:
    Value send(Interpreter&, const std::string& kind, const std::string& target,
               const Value& message, const Value& source,
               const SourceLocation& location) {
        Value payload = messagePayload(message, location, "Discord message");
        if (kind == "reply") {
            Value reference = Value::dictionary();
            dictionarySet(reference, "message_id",
                          field(source, "id", location));
            dictionarySet(reference, "fail_if_not_exists", Value::boolean(false));
            dictionarySet(payload, "message_reference", reference);
        }
        if (mock_) return record(kind, target, payload, source);
        const std::string token = token_;
        return async::start([target, payload, token, location] {
            return discordRequest("POST", std::string(kDiscordApi) + "/channels/" + target + "/messages",
                                  payload, token, location);
        }, location);
    }

    Value record(const std::string& kindName, const std::string& target,
                 const Value& payload, const Value& source) {
        ValueObject record;
        record.emplace("kind", Value::string(kindName));
        record.emplace("target", Value::string(target));
        record.emplace("text", Value::string(payloadText(payload)));
        record.emplace("payload", payload);
        record.emplace("source", source);
        Value value = Value::object(std::move(record));
        sent_.push_back(value);
        return value;
    }

    void dispatch(Interpreter& interpreter, const std::string& event,
                  const Value& payload, const SourceLocation& location) {
        if (const auto found = callbacks_.find(event); found != callbacks_.end()) {
            (void)interpreter.callFunctionValue(found->second, {payload}, location);
        }
    }

    void beginConnect(const SourceLocation& location) {
        connect_ = websocket_runtime::startConnect(kDiscordGateway, 15000, location);
    }

    bool scheduleReconnect() {
        gateway_ = Value::none();
        if (++restarts_ > 5) {
            active_ = false;
            return false;
        }
        const double seconds = std::min(30.0, std::pow(2.0, static_cast<double>(restarts_ - 1)));
        reconnectAt_ = std::chrono::steady_clock::now() +
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(seconds));
        return true;
    }

    std::int64_t gatewayIntents() const {
        constexpr std::int64_t guilds = 1LL << 0;
        constexpr std::int64_t guildMembers = 1LL << 1;
        constexpr std::int64_t guildMessages = 1LL << 9;
        constexpr std::int64_t guildReactions = 1LL << 10;
        constexpr std::int64_t directMessages = 1LL << 12;
        constexpr std::int64_t directReactions = 1LL << 13;
        constexpr std::int64_t messageContent = 1LL << 15;
        std::int64_t result = guilds;
        if (callbacks_.contains("message_create")) {
            result |= guildMessages | directMessages | messageContent;
        }
        if (callbacks_.contains("reaction_add") || callbacks_.contains("reaction_remove")) {
            result |= guildReactions | directReactions;
        }
        if (callbacks_.contains("guild_member_add") || callbacks_.contains("guild_member_remove")) {
            result |= guildMembers;
        }
        return result;
    }

    void identify(Interpreter& interpreter, const SourceLocation& location) {
        Value properties = Value::dictionary();
        dictionarySet(properties, "os", Value::string("windows"));
        dictionarySet(properties, "browser", Value::string("snake"));
        dictionarySet(properties, "device", Value::string("snake"));
        Value data = Value::dictionary();
        dictionarySet(data, "token", Value::string(token_));
        dictionarySet(data, "intents", Value::integer(gatewayIntents()));
        dictionarySet(data, "properties", properties);
        Value identifyMessage = Value::dictionary();
        dictionarySet(identifyMessage, "op", Value::integer(2));
        dictionarySet(identifyMessage, "d", data);
        const auto gateway = std::get<std::shared_ptr<NativeResource>>(gateway_.data);
        (void)gateway->invoke(interpreter, "send_text", {Value::string(json::stringify(identifyMessage, location))}, {}, location);
    }

    void publishCommands(const SourceLocation& location) {
        if (commandsPublished_ || applicationId_.empty()) return;
        std::map<std::string, ValueList> grouped;
        for (const Value& descriptor : commands_) {
            const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(descriptor.data);
            std::string guild;
            Value payload = Value::dictionary();
            for (const auto& [key, value] : dictionary->entries) {
                if (key == "guild_id") guild = stringValue(value, location, "guild id");
                else dictionarySet(payload, key, value);
            }
            grouped[guild].push_back(std::move(payload));
        }
        commandsPublished_ = true;
        try {
            for (auto& [guild, descriptors] : grouped) {
                std::string url = std::string(kDiscordApi) + "/applications/" + applicationId_;
                if (guild.empty()) url += "/commands";
                else url += "/guilds/" + guild + "/commands";
                const std::string token = token_;
                Value payload = Value::list(std::move(descriptors));
                pendingRest_.push_back(async::start([url, payload, token, location] {
                    return discordRequest("PUT", url, payload, token, location);
                }, location));
            }
        } catch (...) {
            commandsPublished_ = false;
            throw;
        }
    }

    void handleGateway(Interpreter& interpreter, const Value& envelope,
                       const SourceLocation& location) {
        const Value opValue = field(envelope, "op", location);
        if (opValue.type != ValueType::Int) return;
        const auto op = std::get<std::int64_t>(opValue.data);
        const Value sequence = field(envelope, "s", location, false);
        if (sequence.type == ValueType::Int) sequence_ = std::get<std::int64_t>(sequence.data);
        if (op == 10) {
            const Value data = field(envelope, "d", location);
            const Value interval = field(data, "heartbeat_interval", location);
            heartbeatInterval_ = numericAsDouble(interval) / 1000.0;
            nextHeartbeat_ = std::chrono::steady_clock::now();
            identify(interpreter, location);
            return;
        }
        if (op == 7 || op == 9) {
            if (!scheduleReconnect()) {
                throw SnakeError(ErrorKind::Network, location,
                                 "Discord repeatedly invalidated the gateway session.",
                                 "discord_gateway");
            }
            return;
        }
        if (op != 0) return;
        const Value type = field(envelope, "t", location, false);
        const Value data = field(envelope, "d", location, false);
        if (type.type != ValueType::Str) return;
        std::string event = std::get<std::string>(type.data);
        std::transform(event.begin(), event.end(), event.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (event == "ready") {
            const Value application = field(data, "application", location, false);
            Value id = field(application, "id", location, false);
            if (id.type != ValueType::Str) {
                const Value user = field(data, "user", location, false);
                id = field(user, "id", location, false);
            }
            if (id.type == ValueType::Str) {
                applicationId_ = std::get<std::string>(id.data);
                publishCommands(location);
            }
        }
        dispatch(interpreter, event, data, location);
    }

    std::string token_;
    bool mock_ = false;
    bool active_ = false;
    int restarts_ = 0;
    std::chrono::steady_clock::time_point reconnectAt_{};
    std::unordered_map<std::string, Value> callbacks_;
    ValueList sent_;
    ValueList commands_;
    Value connect_ = Value::none();
    Value gateway_ = Value::none();
    Value pendingReceive_ = Value::none();
    ValueList pendingRest_;
    std::int64_t sequence_ = -1;
    double heartbeatInterval_ = 0.0;
    std::chrono::steady_clock::time_point nextHeartbeat_{};
    std::string applicationId_;
    bool commandsPublished_ = false;
};

class CommandRouter final : public NativeResource,
                            public std::enable_shared_from_this<CommandRouter> {
public:
    explicit CommandRouter(std::string prefix) : prefix_(std::move(prefix)) {}
    std::string kind() const override { return "discord_command_router"; }

    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override {
        if (method == "add") {
            requireCount(args, 2, named, location, "command_router.add");
            if (args[1].type != ValueType::Function) throw SnakeError(ErrorKind::Type, location, "Command handler expected fn.");
            handlers_[stringValue(args[0], location, "command name")] = args[1];
            return Value::native(shared_from_this());
        }
        if (method == "dispatch") {
            requireCount(args, 1, named, location, "command_router.dispatch");
            const Value contentValue = field(args[0], "content", location, false);
            if (contentValue.type != ValueType::Str) return Value::boolean(false);
            const std::string content = std::get<std::string>(contentValue.data);
            if (!content.starts_with(prefix_)) return Value::boolean(false);
            std::istringstream parts(content.substr(prefix_.size()));
            std::string command;
            parts >> command;
            const auto found = handlers_.find(command);
            if (found == handlers_.end()) return Value::boolean(false);
            ValueList arguments;
            std::string argument;
            while (parts >> argument) arguments.push_back(Value::string(argument));
            (void)interpreter.callFunctionValue(found->second, {args[0], Value::list(std::move(arguments))}, location);
            return Value::boolean(true);
        }
        throw SnakeError(ErrorKind::Name, location,
                         "discord_command_router has no method '" + std::string(method) + "'.");
    }

private:
    std::string prefix_;
    std::unordered_map<std::string, Value> handlers_;
};

class GuildConfig final : public NativeResource {
public:
    explicit GuildConfig(Value store) : store_(std::move(store)) {}
    std::string kind() const override { return "discord_guild_config"; }

    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override {
        const auto resource = std::get<std::shared_ptr<NativeResource>>(store_.data);
        if (!resource) throw SnakeError(ErrorKind::Runtime, location, "Guild-config storage resource is closed.", "storage");
        if (method == "get") {
            requireCount(args, 2, {}, location, "guild_config.get");
            NamedValues fallback;
            if (!named.empty()) {
                if (named.size() != 1 || !named.contains("fallback")) throw SnakeError(ErrorKind::Syntax, location, "guild_config.get accepts fallback= only.");
                fallback = named;
            }
            const std::string key = composite(args, location);
            if (resource->kind() == "kv_store" || resource->kind() == "cache") {
                return resource->invoke(interpreter, "get", {Value::string(key)}, fallback, location);
            }
            if (resource->kind() == "json_file") {
                const Value values = resource->invoke(interpreter, "load", {},
                                                       {{"fallback", Value::dictionary()}}, location);
                if (values.type != ValueType::Dict) {
                    throw SnakeError(ErrorKind::ExplicitFailure, location,
                                     "Guild JSON storage must contain a dictionary.", "storage");
                }
                const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(values.data);
                const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                                [&](const auto& entry) { return entry.first == key; });
                if (found != dictionary->entries.end()) return found->second;
                return fallback.contains("fallback") ? fallback.at("fallback") : Value::none();
            }
            ensureSqliteTable(interpreter, *resource, location);
            const Value rows = resource->invoke(interpreter, "query",
                {Value::string("SELECT value FROM snake_guild_config WHERE key = ?"),
                 Value::list({Value::string(key)})}, {}, location);
            const auto list = std::get<std::shared_ptr<ValueList>>(rows.data);
            if (list->empty()) return fallback.contains("fallback") ? fallback.at("fallback") : Value::none();
            const Value encoded = field(list->front(), "value", location);
            return json::parse(stringValue(encoded, location, "guild config JSON"), location);
        }
        if (method == "set") {
            requireCount(args, 3, named, location, "guild_config.set");
            const std::string key = composite(args, location);
            if (resource->kind() == "kv_store" || resource->kind() == "cache") {
                return resource->invoke(interpreter, "set", {Value::string(key), args[2]}, {}, location);
            }
            if (resource->kind() == "json_file") {
                Value values = resource->invoke(interpreter, "load", {},
                                                {{"fallback", Value::dictionary()}}, location);
                if (values.type != ValueType::Dict) {
                    throw SnakeError(ErrorKind::ExplicitFailure, location,
                                     "Guild JSON storage must contain a dictionary.", "storage");
                }
                dictionarySet(values, key, args[2]);
                return resource->invoke(interpreter, "save", {values}, {}, location);
            }
            ensureSqliteTable(interpreter, *resource, location);
            return resource->invoke(interpreter, "execute",
                {Value::string("INSERT INTO snake_guild_config(key, value) VALUES(?, ?) "
                               "ON CONFLICT(key) DO UPDATE SET value = excluded.value"),
                 Value::list({Value::string(key), Value::string(json::stringify(args[2], location))})}, {}, location);
        }
        throw SnakeError(ErrorKind::Name, location,
                         "discord_guild_config has no method '" + std::string(method) + "'.");
    }

private:
    static void ensureSqliteTable(Interpreter& interpreter, NativeResource& resource,
                                  const SourceLocation& location) {
        (void)resource.invoke(interpreter, "execute",
            {Value::string("CREATE TABLE IF NOT EXISTS snake_guild_config "
                           "(key TEXT PRIMARY KEY, value TEXT NOT NULL)"), Value::list({})}, {}, location);
    }

    static std::string composite(const std::vector<Value>& args, const SourceLocation& location) {
        return "guild:" + stringValue(args[0], location, "guild id") + ":" +
               stringValue(args[1], location, "config key");
    }
    Value store_;
};

std::mutex clientsMutex;
std::vector<std::weak_ptr<DiscordClient>> clients;

Value makeClient(std::string token, bool mock) {
    auto value = std::make_shared<DiscordClient>(std::move(token), mock);
    {
        std::lock_guard lock(clientsMutex);
        clients.push_back(value);
    }
    return Value::native(std::move(value));
}

} // namespace

Value client(const std::string& token, const SourceLocation& location) {
    if (token.empty()) throw SnakeError(ErrorKind::Type, location, "Discord token cannot be empty.");
    return makeClient(token, false);
}

Value mockClient(const SourceLocation&) {
    return makeClient("mock", true);
}

Value commandRouter(const std::string& prefix, const SourceLocation& location) {
    if (prefix.empty() || prefix.size() > 16) throw SnakeError(ErrorKind::Type, location, "Command prefix must be 1..16 bytes.");
    return Value::native(std::make_shared<CommandRouter>(prefix));
}

Value guildConfig(Value store, const SourceLocation& location) {
    if (store.type != ValueType::Native) throw SnakeError(ErrorKind::Type, location, "discord.guild_config expected a storage resource.");
    const auto resource = std::get<std::shared_ptr<NativeResource>>(store.data);
    if (!resource || (resource->kind() != "kv_store" && resource->kind() != "cache" &&
                      resource->kind() != "json_file" && resource->kind() != "sqlite_database")) {
        throw SnakeError(ErrorKind::Type, location,
                         "discord.guild_config expected SQLite, KV, JSON-file, or cache storage.");
    }
    return Value::native(std::make_shared<GuildConfig>(std::move(store)));
}

Value sendWebhook(Interpreter& interpreter, const std::string& url, const Value& payload,
                  const SourceLocation& location) {
    Value request = http_runtime::request("POST", url, location);
    const auto resource = std::get<std::shared_ptr<NativeResource>>(request.data);
    (void)resource->invoke(interpreter, "json_body", {payload}, {}, location);
    return resource->invoke(interpreter, "send", {}, {}, location);
}

bool verifyInteraction(const Value& request, const std::string& publicKey,
                       const SourceLocation& location) {
    const Value headers = property(request, "headers", location);
    const Value body = property(request, "body", location);
    if (body.type != ValueType::Str) throw SnakeError(ErrorKind::Type, location, "HTTP request body must be text.");
    const std::string signatureText = header(headers, "x-signature-ed25519", location);
    const std::string timestamp = header(headers, "x-signature-timestamp", location);
    if (signatureText.empty() || timestamp.empty()) return false;
    const auto signature = decodeHex(signatureText, 64, location, "Discord signature");
    const auto key = decodeHex(publicKey, 32, location, "Discord public key");
    const std::string message = timestamp + std::get<std::string>(body.data);
    return crypto_ed25519_check(signature.data(), key.data(),
                                reinterpret_cast<const std::uint8_t*>(message.data()), message.size()) == 0;
}

void pump(Interpreter& interpreter, const SourceLocation& location) {
    std::vector<std::shared_ptr<DiscordClient>> active;
    {
        std::lock_guard lock(clientsMutex);
        clients.erase(std::remove_if(clients.begin(), clients.end(), [&](const auto& weak) {
            if (auto value = weak.lock()) { active.push_back(std::move(value)); return false; }
            return true;
        }), clients.end());
    }
    for (const auto& value : active) value->pump(interpreter, location);
}

bool hasActiveClients() {
    std::lock_guard lock(clientsMutex);
    return std::any_of(clients.begin(), clients.end(), [](const auto& weak) {
        const auto value = weak.lock();
        return value && value->active();
    });
}

void shutdown() {
    std::vector<std::shared_ptr<DiscordClient>> active;
    {
        std::lock_guard lock(clientsMutex);
        for (const auto& weak : clients) if (auto value = weak.lock()) active.push_back(std::move(value));
        clients.clear();
    }
    for (const auto& value : active) value->close();
}

} // namespace snake::discord_runtime
