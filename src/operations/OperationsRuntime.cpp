#include "operations/OperationsRuntime.h"

#include "diagnostics/Error.h"
#include "json/Json.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

namespace snake::operations {

namespace {

std::mutex stateMutex;
std::string logLevel = "info";
std::string logFormat = "plain";
std::unordered_map<std::string, double> counters;
std::unordered_map<std::string, double> gauges;

std::string trim(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) { return std::isspace(ch); });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) { return std::isspace(ch); }).base();
    return first >= last ? std::string{} : std::string(first, last);
}

void setDict(Value& dictionaryValue, const std::string& key, Value value) {
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& item) { return item.first == key; });
    if (found == dictionary->entries.end()) dictionary->entries.emplace_back(key, std::move(value));
    else found->second = std::move(value);
}

Value* findDict(Value& dictionaryValue, const std::string& key) {
    if (dictionaryValue.type != ValueType::Dict) return nullptr;
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& item) { return item.first == key; });
    return found == dictionary->entries.end() ? nullptr : &found->second;
}

Value parseScalar(const std::string& raw, const SourceLocation& location);

Value parseInlineTable(const std::string& raw, const SourceLocation& location) {
    Value result = Value::dictionary();
    const std::string body = trim(raw.substr(1, raw.size() - 2));
    std::string current;
    bool quoted = false;
    std::vector<std::string> fields;
    for (char ch : body) {
        if (ch == '"') quoted = !quoted;
        if (ch == ',' && !quoted) {
            fields.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) fields.push_back(current);
    for (const auto& field : fields) {
        const auto equals = field.find('=');
        if (equals == std::string::npos) {
            throw SnakeError(ErrorKind::Io, location, "Invalid TOML inline table entry.", "validation");
        }
        setDict(result, trim(field.substr(0, equals)), parseScalar(trim(field.substr(equals + 1)), location));
    }
    return result;
}

Value parseScalar(const std::string& raw, const SourceLocation& location) {
    const std::string value = trim(raw);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        return json::parse(value, location);
    }
    if (value == "true") return Value::boolean(true);
    if (value == "false") return Value::boolean(false);
    if (value.starts_with('{') && value.ends_with('}')) return parseInlineTable(value, location);
    try {
        std::size_t used = 0;
        if (value.find_first_of(".eE") != std::string::npos) {
            const double number = std::stod(value, &used);
            if (used == value.size()) return Value::floating(number);
        } else {
            const auto number = std::stoll(value, &used);
            if (used == value.size()) return Value::integer(number);
        }
    } catch (...) {
    }
    throw SnakeError(ErrorKind::Io, location,
                     "Unsupported TOML value '" + value + "'.", "validation");
}

Value parseToml(const std::string& text, const SourceLocation& location) {
    Value root = Value::dictionary();
    std::string section;
    std::istringstream lines(text);
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(lines, line)) {
        ++lineNumber;
        bool quoted = false;
        for (std::size_t index = 0; index < line.size(); ++index) {
            if (line[index] == '"') quoted = !quoted;
            if (line[index] == '#' && !quoted) { line.resize(index); break; }
        }
        line = trim(line);
        if (line.empty()) continue;
        if (line.starts_with('[') && line.ends_with(']')) {
            section = trim(line.substr(1, line.size() - 2));
            if (section.empty()) throw SnakeError(ErrorKind::Io, SourceLocation(location.file, lineNumber, 1), "Empty TOML section.", "validation");
            if (!findDict(root, section)) setDict(root, section, Value::dictionary());
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos) {
            throw SnakeError(ErrorKind::Io, SourceLocation(location.file, lineNumber, 1),
                             "TOML settings use key = value.", "validation");
        }
        const std::string key = trim(line.substr(0, equals));
        Value parsed = parseScalar(line.substr(equals + 1), SourceLocation(location.file, lineNumber, equals + 2));
        if (section.empty()) {
            setDict(root, key, std::move(parsed));
        } else {
            Value* target = findDict(root, section);
            setDict(*target, key, std::move(parsed));
        }
    }
    return root;
}

Value parseEnvironmentValue(const std::string& text, const Value& original,
                            const SourceLocation& location) {
    try {
        if (original.type == ValueType::Str) return Value::string(text);
        if (original.type == ValueType::Int) return Value::integer(std::stoll(text));
        if (original.type == ValueType::Float) return Value::floating(std::stod(text));
        if (original.type == ValueType::Bool) {
            if (text == "true" || text == "1") return Value::boolean(true);
            if (text == "false" || text == "0") return Value::boolean(false);
        }
        if (original.type == ValueType::List || original.type == ValueType::Dict ||
            original.type == ValueType::Object) return json::parse(text, location);
    } catch (...) {
    }
    throw SnakeError(ErrorKind::Io, location,
                     "Environment override could not be converted to the setting's type.", "validation");
}

Value applyOverrides(Value value, const SourceLocation& location) {
    if (value.type == ValueType::Dict) {
        Value* configured = findDict(value, "value");
        Value* overrideName = findDict(value, "env_override");
        if (configured && overrideName) {
            if (overrideName->type != ValueType::Str) {
                throw SnakeError(ErrorKind::Io, location,
                                 "config env_override must be a str.", "validation");
            }
            const std::string name = std::get<std::string>(overrideName->data);
            if (const char* environment = std::getenv(name.c_str())) {
                return parseEnvironmentValue(environment, *configured, location);
            }
            return *configured;
        }
        const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        for (auto& [key, item] : dictionary->entries) {
            (void)key;
            item = applyOverrides(item, location);
        }
    } else if (value.type == ValueType::List) {
        const auto list = std::get<std::shared_ptr<ValueList>>(value.data);
        for (auto& item : *list) item = applyOverrides(item, location);
    }
    return value;
}

int levelRank(const std::string& level) {
    if (level == "debug") return 0;
    if (level == "info") return 1;
    if (level == "warn") return 2;
    if (level == "error") return 3;
    return -1;
}

void validateMetricName(const std::string& name, const SourceLocation& location) {
    if (name.empty() || name.size() > 128 ||
        !std::all_of(name.begin(), name.end(), [](unsigned char ch) {
            return std::isalnum(ch) || ch == '_' || ch == '.' || ch == '-';
        })) {
        throw SnakeError(ErrorKind::Type, location,
                         "Metric names use 1..128 letters, digits, underscores, dots, or hyphens.");
    }
}

} // namespace

Value loadConfig(const std::filesystem::path& path, std::optional<Value> fallback,
                 const SourceLocation& location) {
    if (!std::filesystem::exists(path)) {
        if (fallback) return *fallback;
        throw SnakeError(ErrorKind::Io, location,
                         "Configuration file was not found: " + path.string() + ".", "storage");
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) throw SnakeError(ErrorKind::Io, location, "Could not open configuration file.", "storage");
    std::ostringstream buffer;
    buffer << input.rdbuf();
    Value config;
    if (path.extension() == ".json") config = json::parse(buffer.str(), location);
    else if (path.extension() == ".toml") config = parseToml(buffer.str(), location);
    else throw SnakeError(ErrorKind::Io, location, "config.load supports .toml and .json files.", "validation");
    if (config.type != ValueType::Dict) {
        throw SnakeError(ErrorKind::Io, location, "Configuration root must be an object.", "validation");
    }
    return applyOverrides(std::move(config), location);
}

void setLogLevel(const std::string& level, const SourceLocation& location) {
    if (levelRank(level) < 0) throw SnakeError(ErrorKind::Type, location, "Log level must be debug, info, warn, or error.");
    std::lock_guard lock(stateMutex);
    logLevel = level;
}

void setLogFormat(const std::string& format, const SourceLocation& location) {
    if (format != "plain" && format != "json") throw SnakeError(ErrorKind::Type, location, "Log format must be plain or json.");
    std::lock_guard lock(stateMutex);
    logFormat = format;
}

void writeLog(std::ostream& output, std::ostream& errors, const std::string& level,
              const std::string& message, const Value& fields,
              const SourceLocation& location) {
    if (fields.type != ValueType::Dict) throw SnakeError(ErrorKind::Type, location, "Structured log fields expected dict.");
    std::lock_guard lock(stateMutex);
    if (levelRank(level) < levelRank(logLevel)) return;
    std::ostream& destination = level == "error" ? errors : output;
    if (logFormat == "json") {
        Value record = Value::dictionary();
        setDict(record, "level", Value::string(level));
        setDict(record, "message", Value::string(message));
        setDict(record, "fields", fields);
        destination << json::stringify(record, location) << '\n';
    } else {
        destination << '[' << level << "] " << message;
        const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(fields.data);
        for (const auto& [key, value] : dictionary->entries) destination << ' ' << key << '=' << value.display();
        destination << '\n';
    }
}

void incrementMetric(const std::string& name, double amount,
                     const SourceLocation& location) {
    validateMetricName(name, location);
    std::lock_guard lock(stateMutex);
    counters[name] += amount;
}

void gaugeMetric(const std::string& name, double value,
                 const SourceLocation& location) {
    validateMetricName(name, location);
    std::lock_guard lock(stateMutex);
    gauges[name] = value;
}

Value metricsSnapshot() {
    std::lock_guard lock(stateMutex);
    Value result = Value::dictionary();
    for (const auto& [name, value] : counters) setDict(result, name, Value::floating(value));
    for (const auto& [name, value] : gauges) setDict(result, name, Value::floating(value));
    return result;
}

void reset() {
    std::lock_guard lock(stateMutex);
    logLevel = "info";
    logFormat = "plain";
    counters.clear();
    gauges.clear();
}

} // namespace snake::operations
