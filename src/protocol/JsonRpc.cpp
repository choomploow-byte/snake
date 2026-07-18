#include "protocol/JsonRpc.h"

#include "diagnostics/Error.h"
#include "json/Json.h"

#include <algorithm>
#include <cctype>
#include <istream>
#include <ostream>

namespace snake::protocol {

Value dictionary(std::initializer_list<std::pair<std::string, Value>> entries) {
    Value result = Value::dictionary();
    auto data = std::get<std::shared_ptr<ValueDictionary>>(result.data);
    data->entries.assign(entries.begin(), entries.end());
    return result;
}

const Value* property(const Value& value, const std::string& name) {
    if (value.type != ValueType::Dict) return nullptr;
    const auto data = std::get<std::shared_ptr<ValueDictionary>>(value.data);
    const auto found = std::find_if(data->entries.begin(), data->entries.end(),
                                    [&](const auto& entry) { return entry.first == name; });
    return found == data->entries.end() ? nullptr : &found->second;
}

std::string stringProperty(const Value& value, const std::string& name,
                           const std::string& fallback) {
    const Value* item = property(value, name);
    return item && item->type == ValueType::Str ? std::get<std::string>(item->data) : fallback;
}

std::int64_t intProperty(const Value& value, const std::string& name, std::int64_t fallback) {
    const Value* item = property(value, name);
    return item && item->type == ValueType::Int ? std::get<std::int64_t>(item->data) : fallback;
}

bool boolProperty(const Value& value, const std::string& name, bool fallback) {
    const Value* item = property(value, name);
    return item && item->type == ValueType::Bool ? std::get<bool>(item->data) : fallback;
}

std::optional<Value> readMessage(std::istream& input) {
    std::string line;
    std::size_t length = 0;
    bool sawHeader = false;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) break;
        sawHeader = true;
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon);
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (name == "content-length") {
            try {
                length = static_cast<std::size_t>(std::stoull(line.substr(colon + 1)));
            } catch (const std::exception&) {
                throw SnakeError(ErrorKind::Json, SourceLocation("<protocol>", 1, 1),
                                 "Invalid Content-Length header.");
            }
        }
    }
    if (!sawHeader && input.eof()) return std::nullopt;
    if (length == 0 || length > 16 * 1024 * 1024) {
        throw SnakeError(ErrorKind::Json, SourceLocation("<protocol>", 1, 1),
                         "Protocol message has an invalid content length.");
    }
    std::string body(length, '\0');
    input.read(body.data(), static_cast<std::streamsize>(length));
    if (static_cast<std::size_t>(input.gcount()) != length) {
        throw SnakeError(ErrorKind::Json, SourceLocation("<protocol>", 1, 1),
                         "Protocol message ended before its declared content length.");
    }
    return json::parse(body, SourceLocation("<protocol>", 1, 1));
}

void writeMessage(std::ostream& output, const Value& message, std::mutex* mutex) {
    const auto send = [&]() {
        const std::string body = json::stringify(message, SourceLocation("<protocol>", 1, 1));
        output << "Content-Length: " << body.size() << "\r\n\r\n" << body << std::flush;
    };
    if (mutex) {
        std::lock_guard lock(*mutex);
        send();
    } else {
        send();
    }
}

} // namespace snake::protocol
