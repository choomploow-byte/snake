#include "json/Json.h"

#include "diagnostics/Error.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_set>

namespace snake::json {

namespace {

void appendUtf8(std::string& output, std::uint32_t codepoint) {
    if (codepoint <= 0x7F) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FF) {
        output.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else if (codepoint <= 0xFFFF) {
        output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    } else {
        output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
}

class Parser {
public:
    Parser(const std::string& text, SourceLocation location, Limits limits)
        : text_(text), location_(std::move(location)), limits_(limits) {}

    Value run() {
        if (text_.size() > limits_.maxDocumentBytes) fail("JSON document exceeds the configured size limit.");
        skipSpace();
        Value result = value(0);
        skipSpace();
        if (position_ != text_.size()) fail("Unexpected characters after the JSON value.");
        return result;
    }

private:
    [[noreturn]] void fail(const std::string& message) const {
        throw SnakeError(ErrorKind::Json, location_, message + " JSON byte " +
                             std::to_string(position_ + 1) + ".");
    }

    void skipSpace() {
        while (position_ < text_.size() &&
               (text_[position_] == ' ' || text_[position_] == '\t' ||
                text_[position_] == '\r' || text_[position_] == '\n')) {
            ++position_;
        }
    }

    bool consume(char ch) {
        if (position_ < text_.size() && text_[position_] == ch) {
            ++position_;
            return true;
        }
        return false;
    }

    Value value(std::size_t depth) {
        if (depth > limits_.maxDepth) fail("JSON nesting exceeds the configured depth limit.");
        if (position_ >= text_.size()) fail("Expected a JSON value.");
        switch (text_[position_]) {
        case 'n': literal("null"); return Value::none();
        case 't': literal("true"); return Value::boolean(true);
        case 'f': literal("false"); return Value::boolean(false);
        case '"': return Value::string(string());
        case '[': return array(depth + 1);
        case '{': return object(depth + 1);
        default:
            if (text_[position_] == '-' || (text_[position_] >= '0' && text_[position_] <= '9')) {
                return number();
            }
            fail("Expected a JSON value.");
        }
    }

    void literal(const std::string& expected) {
        if (text_.compare(position_, expected.size(), expected) != 0) {
            fail("Invalid JSON literal.");
        }
        position_ += expected.size();
    }

    std::uint16_t hex4() {
        if (position_ + 4 > text_.size()) fail("Incomplete Unicode escape.");
        std::uint16_t result = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = text_[position_++];
            result = static_cast<std::uint16_t>(result << 4);
            if (ch >= '0' && ch <= '9') result = static_cast<std::uint16_t>(result + ch - '0');
            else if (ch >= 'a' && ch <= 'f') result = static_cast<std::uint16_t>(result + ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') result = static_cast<std::uint16_t>(result + ch - 'A' + 10);
            else fail("Invalid hexadecimal digit in Unicode escape.");
        }
        return result;
    }

    std::string string() {
        if (!consume('"')) fail("Expected a JSON string.");
        std::string result;
        while (position_ < text_.size()) {
            const unsigned char ch = static_cast<unsigned char>(text_[position_++]);
            if (ch == '"') {
                if (result.size() > limits_.maxStringBytes) fail("JSON string exceeds the configured size limit.");
                return result;
            }
            if (ch < 0x20) fail("JSON strings cannot contain unescaped control characters.");
            if (ch != '\\') {
                result.push_back(static_cast<char>(ch));
                continue;
            }
            if (position_ >= text_.size()) fail("Incomplete JSON escape.");
            const char escaped = text_[position_++];
            switch (escaped) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': {
                std::uint32_t codepoint = hex4();
                if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                    if (position_ + 2 > text_.size() || text_[position_] != '\\' || text_[position_ + 1] != 'u') {
                        fail("A high Unicode surrogate must be followed by a low surrogate.");
                    }
                    position_ += 2;
                    const std::uint32_t low = hex4();
                    if (low < 0xDC00 || low > 0xDFFF) fail("Invalid low Unicode surrogate.");
                    codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
                } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
                    fail("Unexpected low Unicode surrogate.");
                }
                appendUtf8(result, codepoint);
                break;
            }
            default: fail("Unknown JSON escape sequence.");
            }
            if (result.size() > limits_.maxStringBytes) fail("JSON string exceeds the configured size limit.");
        }
        fail("Unterminated JSON string.");
    }

    Value number() {
        const std::size_t start = position_;
        consume('-');
        if (consume('0')) {
            if (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                fail("JSON numbers cannot contain a leading zero.");
            }
        } else {
            if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                fail("Expected digits in JSON number.");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) ++position_;
        }
        bool floating = false;
        if (consume('.')) {
            floating = true;
            if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                fail("Expected digits after the JSON decimal point.");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) ++position_;
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            floating = true;
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) ++position_;
            if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                fail("Expected digits in the JSON exponent.");
            }
            while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) ++position_;
        }
        const std::string token = text_.substr(start, position_ - start);
        try {
            if (!floating) {
                std::int64_t integer = 0;
                const auto result = std::from_chars(token.data(), token.data() + token.size(), integer);
                if (result.ec == std::errc() && result.ptr == token.data() + token.size()) {
                    return Value::integer(integer);
                }
            }
            const double value = std::stod(token);
            if (!std::isfinite(value)) fail("JSON number is outside the supported range.");
            return Value::floating(value);
        } catch (const std::exception&) {
            fail("JSON number is outside the supported range.");
        }
    }

    Value array(std::size_t depth) {
        consume('[');
        skipSpace();
        ValueList result;
        if (consume(']')) return Value::list(std::move(result));
        while (true) {
            if (result.size() >= limits_.maxContainerItems) fail("JSON array exceeds the item limit.");
            result.push_back(value(depth));
            skipSpace();
            if (consume(']')) break;
            if (!consume(',')) fail("Expected ',' or ']' in JSON array.");
            skipSpace();
        }
        return Value::list(std::move(result));
    }

    Value object(std::size_t depth) {
        consume('{');
        skipSpace();
        Value result = Value::dictionary();
        auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(result.data);
        if (consume('}')) return result;
        while (true) {
            if (dictionary->entries.size() >= limits_.maxContainerItems) fail("JSON object exceeds the property limit.");
            if (position_ >= text_.size() || text_[position_] != '"') fail("Expected a string property name.");
            std::string key = string();
            if (std::any_of(dictionary->entries.begin(), dictionary->entries.end(),
                            [&](const auto& entry) { return entry.first == key; })) {
                fail("JSON object contains duplicate property '" + key + "'.");
            }
            skipSpace();
            if (!consume(':')) fail("Expected ':' after JSON property name.");
            skipSpace();
            dictionary->entries.emplace_back(std::move(key), value(depth));
            skipSpace();
            if (consume('}')) break;
            if (!consume(',')) fail("Expected ',' or '}' in JSON object.");
            skipSpace();
        }
        return result;
    }

    const std::string& text_;
    SourceLocation location_;
    Limits limits_;
    std::size_t position_ = 0;
};

void escapeString(std::ostringstream& output, const std::string& text) {
    output << '"';
    for (unsigned char ch : text) {
        switch (ch) {
        case '"': output << "\\\""; break;
        case '\\': output << "\\\\"; break;
        case '\b': output << "\\b"; break;
        case '\f': output << "\\f"; break;
        case '\n': output << "\\n"; break;
        case '\r': output << "\\r"; break;
        case '\t': output << "\\t"; break;
        default:
            if (ch < 0x20) {
                output << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                       << static_cast<int>(ch) << std::dec << std::setfill(' ');
            } else {
                output << static_cast<char>(ch);
            }
        }
    }
    output << '"';
}

void writeValue(std::ostringstream& output, const Value& value, const SourceLocation& location,
                const Limits& limits, bool pretty, std::size_t depth,
                std::unordered_set<const void*>& active) {
    if (depth > limits.maxDepth) {
        throw SnakeError(ErrorKind::Json, location, "JSON serialization exceeds the configured depth limit.");
    }
    const auto indent = [&](std::size_t level) {
        if (pretty) output << std::string(level * 2, ' ');
    };
    switch (value.type) {
    case ValueType::None: output << "null"; return;
    case ValueType::Bool: output << (std::get<bool>(value.data) ? "true" : "false"); return;
    case ValueType::Int: output << std::get<std::int64_t>(value.data); return;
    case ValueType::Float: {
        const double number = std::get<double>(value.data);
        if (!std::isfinite(number)) throw SnakeError(ErrorKind::Json, location, "JSON cannot represent NaN or infinity.");
        output << std::setprecision(17) << number;
        return;
    }
    case ValueType::Str: escapeString(output, std::get<std::string>(value.data)); return;
    case ValueType::List: {
        const auto list = std::get<std::shared_ptr<ValueList>>(value.data);
        if (!active.insert(list.get()).second) throw SnakeError(ErrorKind::Json, location, "JSON cannot serialize cyclic lists.");
        if (list->size() > limits.maxContainerItems) throw SnakeError(ErrorKind::Json, location, "List exceeds the JSON item limit.");
        output << '[';
        for (std::size_t i = 0; i < list->size(); ++i) {
            if (i) output << ',';
            if (pretty) { output << '\n'; indent(depth + 1); }
            writeValue(output, (*list)[i], location, limits, pretty, depth + 1, active);
        }
        if (pretty && !list->empty()) { output << '\n'; indent(depth); }
        output << ']';
        active.erase(list.get());
        return;
    }
    case ValueType::Dict: {
        const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        if (!active.insert(dictionary.get()).second) throw SnakeError(ErrorKind::Json, location, "JSON cannot serialize cyclic dictionaries.");
        if (dictionary->entries.size() > limits.maxContainerItems) throw SnakeError(ErrorKind::Json, location, "Dictionary exceeds the JSON property limit.");
        output << '{';
        for (std::size_t i = 0; i < dictionary->entries.size(); ++i) {
            if (i) output << ',';
            if (pretty) { output << '\n'; indent(depth + 1); }
            escapeString(output, dictionary->entries[i].first);
            output << (pretty ? ": " : ":");
            writeValue(output, dictionary->entries[i].second, location, limits, pretty, depth + 1, active);
        }
        if (pretty && !dictionary->entries.empty()) { output << '\n'; indent(depth); }
        output << '}';
        active.erase(dictionary.get());
        return;
    }
    default:
        throw SnakeError(ErrorKind::Json, location,
                         "json.stringify does not support " + value.typeName() + " values.");
    }
}

} // namespace

Value parse(const std::string& text, const SourceLocation& location, const Limits& limits) {
    if (!isValidUtf8(text)) {
        throw SnakeError(ErrorKind::Json, location, "JSON input is not valid UTF-8.");
    }
    return Parser(text, location, limits).run();
}

std::string stringify(const Value& value, const SourceLocation& location, bool pretty,
                      const Limits& limits) {
    std::ostringstream output;
    std::unordered_set<const void*> active;
    writeValue(output, value, location, limits, pretty, 0, active);
    std::string result = output.str();
    if (result.size() > limits.maxDocumentBytes) {
        throw SnakeError(ErrorKind::Json, location, "Serialized JSON exceeds the configured size limit.");
    }
    return result;
}

} // namespace snake::json
