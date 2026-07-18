#include "builtins/Builtins.h"

#include "audio/Audio.h"
#include "diagnostics/Error.h"
#include "discord/DiscordRuntime.h"
#include "engine/FrameRuntime.h"
#include "interpreter/Interpreter.h"
#include "json/Json.h"
#include "network/Network.h"
#include "network/HttpRuntime.h"
#include "network/WebSocketRuntime.h"
#include "operations/OperationsRuntime.h"
#include "rendering2d/Render2D.h"
#include "rendering3d/Render3D.h"
#include "server/HttpServerRuntime.h"
#include "storage/StorageRuntime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <random>
#include <sstream>
#include <thread>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#endif

namespace snake {

static std::mt19937_64& rng() {
    static std::mt19937_64 generator{std::random_device{}()};
    return generator;
}

static std::int64_t utf8Length(const std::string& text) {
    std::int64_t length = 0;
    for (unsigned char byte : text) {
        if ((byte & 0b11000000) != 0b10000000) {
            ++length;
        }
    }
    return length;
}

static std::vector<std::string> utf8Codepoints(const std::string& text) {
    std::vector<std::string> result;
    for (std::size_t index = 0; index < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[index]);
        std::size_t length = 1;
        if ((first & 0xE0u) == 0xC0u) length = 2;
        else if ((first & 0xF0u) == 0xE0u) length = 3;
        else if ((first & 0xF8u) == 0xF0u) length = 4;
        if (index + length > text.size()) length = 1;
        result.push_back(text.substr(index, length));
        index += length;
    }
    return result;
}

static Value convertStructured(const Value& value, bool dictionariesToObjects,
                               const SourceLocation& location) {
    if (value.type == ValueType::List) {
        ValueList converted;
        const auto list = std::get<std::shared_ptr<ValueList>>(value.data);
        converted.reserve(list->size());
        for (const auto& item : *list) converted.push_back(convertStructured(item, dictionariesToObjects, location));
        return Value::list(std::move(converted));
    }
    if (value.type == ValueType::Dict) {
        const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        if (dictionariesToObjects) {
            ValueObject converted;
            for (const auto& [key, item] : dictionary->entries) {
                converted[key] = convertStructured(item, true, location);
            }
            return Value::object(std::move(converted));
        }
        Value converted = Value::dictionary();
        auto output = std::get<std::shared_ptr<ValueDictionary>>(converted.data);
        for (const auto& [key, item] : dictionary->entries) {
            output->entries.emplace_back(key, convertStructured(item, false, location));
        }
        return converted;
    }
    if (value.type == ValueType::Object) {
        const auto object = std::get<std::shared_ptr<ValueObject>>(value.data);
        if (!dictionariesToObjects) {
            Value converted = Value::dictionary();
            auto output = std::get<std::shared_ptr<ValueDictionary>>(converted.data);
            for (const auto& [key, item] : *object) {
                output->entries.emplace_back(key, convertStructured(item, false, location));
            }
            return converted;
        }
        ValueObject converted;
        for (const auto& [key, item] : *object) converted[key] = convertStructured(item, true, location);
        return Value::object(std::move(converted));
    }
    if (value.type == ValueType::Tuple || value.type == ValueType::Function ||
        value.type == ValueType::Native || value.type == ValueType::Error) {
        throw SnakeError(ErrorKind::Type, location,
                         "Structured conversion cannot represent " + value.typeName() + " values.");
    }
    return value;
}

static std::string joinStrings(const std::vector<std::string>& values, const std::string& separator) {
    std::ostringstream result;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) result << separator;
        result << values[index];
    }
    return result.str();
}

const Value& requireArg(const std::vector<Value>& args, std::size_t index, const SourceLocation& location, const std::string& functionName) {
    if (index >= args.size()) {
        throw SnakeError(ErrorKind::Runtime, location, functionName + " expected more arguments.");
    }
    return args[index];
}

void requireArity(const std::vector<Value>& args, std::size_t count, const SourceLocation& location, const std::string& functionName) {
    if (args.size() != count) {
        throw SnakeError(ErrorKind::Runtime, location,
                         functionName + " expected " + std::to_string(count) + " argument(s), but got " + std::to_string(args.size()) + ".");
    }
}

void requireArityRange(const std::vector<Value>& args, std::size_t min, std::size_t max, const SourceLocation& location, const std::string& functionName) {
    if (args.size() < min || args.size() > max) {
        throw SnakeError(ErrorKind::Runtime, location,
                         functionName + " expected between " + std::to_string(min) + " and " + std::to_string(max) +
                             " arguments, but got " + std::to_string(args.size()) + ".");
    }
}

std::string requireString(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location, context + " expected str, got " + value.typeName() + ".");
    }
    return std::get<std::string>(value.data);
}

std::int64_t requireInt(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Int) {
        throw SnakeError(ErrorKind::Type, location, context + " expected int, got " + value.typeName() + ".");
    }
    return std::get<std::int64_t>(value.data);
}

double requireNumber(const Value& value, const SourceLocation& location, const std::string& context) {
    if (!value.isNumeric()) {
        throw SnakeError(ErrorKind::Type, location, context + " expected int or float, got " + value.typeName() + ".");
    }
    return numericAsDouble(value);
}

bool requireBool(const Value& value, const SourceLocation& location, const std::string& context) {
    if (value.type != ValueType::Bool) {
        throw SnakeError(ErrorKind::Type, location, context + " expected bool, got " + value.typeName() + ".");
    }
    return std::get<bool>(value.data);
}

static void assertColor(std::int64_t value, const SourceLocation& location, const std::string& channel) {
    if (value < 0 || value > 255) {
        throw SnakeError(ErrorKind::Runtime, location, channel + " colour channel must be from 0 through 255.");
    }
}

static std::filesystem::path safePath(const Value& value, const SourceLocation& location, const std::string& context) {
    const std::string text = requireString(value, location, context);
    if (text.empty()) {
        throw SnakeError(ErrorKind::Runtime, location, context + " received an empty path.");
    }
    return std::filesystem::path(text);
}

static std::filesystem::path sourceRelativePath(Interpreter& interpreter, const Value& value, const SourceLocation& location,
                                                const std::string& context) {
    std::filesystem::path path = safePath(value, location, context);
    return interpreter.resolveAssetPath(path, location);
}

static std::shared_ptr<ValueList> requireList(const Value& value, const SourceLocation& location,
                                              const std::string& context) {
    if (value.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location, context + " expected list, got " + value.typeName() + ".");
    }
    return std::get<std::shared_ptr<ValueList>>(value.data);
}

static std::shared_ptr<ValueObject> requireObject(const Value& value, const SourceLocation& location,
                                                  const std::string& context) {
    if (value.type != ValueType::Object) {
        throw SnakeError(ErrorKind::Type, location, context + " expected object, got " + value.typeName() + ".");
    }
    return std::get<std::shared_ptr<ValueObject>>(value.data);
}

static std::string requireNamedChoice(const Value& value, const std::string& enumName,
                                      const SourceLocation& location, const std::string& context) {
    if (value.type == ValueType::Str) return std::get<std::string>(value.data);
    if (value.type == ValueType::Enum) {
        const auto enumeration = std::get<EnumValue>(value.data);
        if (enumeration.enumName == enumName) return enumeration.member;
    }
    throw SnakeError(ErrorKind::Type, location,
                     context + " expected str or " + enumName + " member, got " + value.typeName() + ".");
}

static void requireChoice(const std::string& value, const std::vector<std::string>& valid,
                          const SourceLocation& location, const std::string& context) {
    if (std::find(valid.begin(), valid.end(), value) != valid.end()) return;
    throw SnakeError(ErrorKind::Runtime, location,
                     context + " received unknown name '" + value + "'. Valid names: " + joinStrings(valid, ", ") + ".");
}

static void requireGamepad(const Value& value, const SourceLocation& location, const std::string& context,
                           bool allowDisconnected = false) {
    const auto index = requireInt(value, location, context);
    if (index < 0 || index > 3) {
        throw SnakeError(ErrorKind::Runtime, location, context + " index must be from 0 through 3.");
    }
    if (!allowDisconnected && !engine::isGamepadConnected(index)) {
        throw SnakeError(ErrorKind::Runtime, location,
                         context + " cannot query controller " + std::to_string(index) + " because it is disconnected.");
    }
}

static render2d::SpriteOptions spriteOptions(const Value& value, const SourceLocation& location) {
    const auto object = requireObject(value, location, "render2d.draw_sprite options");
    render2d::SpriteOptions result;
    const std::unordered_set<std::string> valid = {
        "width", "height", "rotation", "origin_x", "origin_y", "source_x", "source_y",
        "source_width", "source_height", "tint_r", "tint_g", "tint_b", "tint_a",
    };
    const auto number = [&](const std::string& name, double& target) {
        if (const auto found = object->find(name); found != object->end()) {
            target = requireNumber(found->second, location, "render2d.draw_sprite " + name);
        }
    };
    const auto integer = [&](const std::string& name, std::int64_t& target) {
        if (const auto found = object->find(name); found != object->end()) {
            target = requireInt(found->second, location, "render2d.draw_sprite " + name);
            assertColor(target, location, name);
        }
    };
    for (const auto& [name, item] : *object) {
        (void)item;
        if (!valid.contains(name)) {
            throw SnakeError(ErrorKind::Name, location, "Unknown render2d.draw_sprite option '" + name + "'.");
        }
    }
    number("width", result.width); number("height", result.height); number("rotation", result.rotationDegrees);
    number("origin_x", result.originX); number("origin_y", result.originY);
    number("source_x", result.sourceX); number("source_y", result.sourceY);
    number("source_width", result.sourceWidth); number("source_height", result.sourceHeight);
    integer("tint_r", result.tintR); integer("tint_g", result.tintG); integer("tint_b", result.tintB); integer("tint_a", result.tintA);
    return result;
}

static Value builtinConsoleInput(Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
    requireArity(args, 2, location, "console.input");
    const std::string prompt = requireString(args[0], location, "console.input prompt");
    if (args[1].type != ValueType::LookingFor) {
        throw SnakeError(ErrorKind::Type, location, "console.input second argument must be lf(type).");
    }
    const auto target = std::get<LookingForValue>(args[1].data).target;
    while (true) {
        interpreter.output() << prompt << ": " << std::flush;
        std::string line;
        if (!std::getline(interpreter.input(), line)) {
            throw SnakeError(ErrorKind::Runtime, location, "Input ended before a value was entered.");
        }
        try {
            switch (target) {
            case ValueType::Str:
                return Value::string(line);
            case ValueType::Int: {
                std::size_t used = 0;
                long long value = std::stoll(line, &used);
                if (used != line.size()) throw std::invalid_argument("trailing");
                return Value::integer(value);
            }
            case ValueType::Float: {
                std::size_t used = 0;
                double value = std::stod(line, &used);
                if (used != line.size()) throw std::invalid_argument("trailing");
                return Value::floating(value);
            }
            case ValueType::Bool:
                if (line == "true") return Value::boolean(true);
                if (line == "false") return Value::boolean(false);
                throw std::invalid_argument("bool");
            default:
                throw SnakeError(ErrorKind::Type, location, "console.input supports lf(str), lf(int), lf(float), and lf(bool).");
            }
        } catch (const SnakeError&) {
            throw;
        } catch (const std::exception&) {
            interpreter.output() << "Snake expected an " << typeName(target) << ". Please enter ";
            if (target == ValueType::Int) {
                interpreter.output() << "a whole number.";
            } else if (target == ValueType::Float) {
                interpreter.output() << "a number.";
            } else if (target == ValueType::Bool) {
                interpreter.output() << "true or false.";
            } else {
                interpreter.output() << "a valid value.";
            }
            interpreter.output() << "\n";
        }
    }
}

BuiltinRegistry::BuiltinRegistry() {
    registerConstant("math.pi", Value::floating(std::numbers::pi));
    registerConstant("math.e", Value::floating(std::numbers::e));
    for (const auto& name : engine::keyNames()) registerConstant("Key." + name, Value::enumeration("Key", name));
    for (const auto& name : engine::mouseButtonNames()) registerConstant("MouseButton." + name, Value::enumeration("MouseButton", name));
    for (const auto& name : engine::gamepadButtonNames()) registerConstant("GamepadButton." + name, Value::enumeration("GamepadButton", name));

    registerFunction("console.print", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.print");
        interpreter.output() << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.warn", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.warn");
        interpreter.errors() << "warning: " << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.error", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "console.error");
        interpreter.errors() << args[0].display() << "\n";
        return Value::none();
    });
    registerFunction("console.clear", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "console.clear");
#ifdef _WIN32
        std::system("cls");
#else
        std::cout << "\033[2J\033[H";
#endif
        return Value::none();
    });
    registerFunction("console.input", builtinConsoleInput);

    registerFunction("str.len", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "str.len");
        return Value::integer(utf8Length(requireString(args[0], location, "str.len value")));
    });
    registerFunction("str.upper", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "str.upper");
        std::string value = requireString(args[0], location, "str.upper value");
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
            return ch < 128 ? static_cast<char>(std::toupper(ch)) : static_cast<char>(ch);
        });
        return Value::string(std::move(value));
    });
    registerFunction("str.lower", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "str.lower");
        std::string value = requireString(args[0], location, "str.lower value");
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
            return ch < 128 ? static_cast<char>(std::tolower(ch)) : static_cast<char>(ch);
        });
        return Value::string(std::move(value));
    });
    registerFunction("str.trim", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "str.trim");
        const std::string value = requireString(args[0], location, "str.trim value");
        const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) { return std::isspace(ch) != 0; });
        const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
        return Value::string(first < last ? std::string(first, last) : std::string{});
    });
    registerFunction("str.split", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "str.split");
        const std::string value = requireString(args[0], location, "str.split value");
        const std::string delimiter = requireString(args[1], location, "str.split delimiter");
        if (delimiter.empty()) throw SnakeError(ErrorKind::Runtime, location, "str.split delimiter cannot be empty.");
        ValueList parts;
        std::size_t start = 0;
        while (true) {
            const auto end = value.find(delimiter, start);
            parts.push_back(Value::string(value.substr(start, end == std::string::npos ? std::string::npos : end - start)));
            if (end == std::string::npos) break;
            start = end + delimiter.size();
        }
        return Value::list(std::move(parts));
    });
    registerFunction("str.contains", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "str.contains");
        const auto value = requireString(args[0], location, "str.contains value");
        const auto search = requireString(args[1], location, "str.contains search");
        return Value::boolean(value.find(search) != std::string::npos);
    });
    registerFunction("str.replace", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "str.replace");
        std::string value = requireString(args[0], location, "str.replace value");
        const auto search = requireString(args[1], location, "str.replace search");
        const auto replacement = requireString(args[2], location, "str.replace replacement");
        if (search.empty()) throw SnakeError(ErrorKind::Runtime, location, "str.replace search text cannot be empty.");
        std::size_t offset = 0;
        while ((offset = value.find(search, offset)) != std::string::npos) {
            value.replace(offset, search.size(), replacement);
            offset += replacement.size();
        }
        return Value::string(std::move(value));
    });
    registerFunction("str.slice", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "str.slice");
        const auto points = utf8Codepoints(requireString(args[0], location, "str.slice value"));
        const auto start = requireInt(args[1], location, "str.slice start");
        const auto end = requireInt(args[2], location, "str.slice end");
        if (start < 0 || end < start || end > static_cast<std::int64_t>(points.size())) {
            throw SnakeError(ErrorKind::Runtime, location, "str.slice requires 0 <= start <= end <= str.len(value).");
        }
        std::string result;
        for (std::int64_t index = start; index < end; ++index) result += points[static_cast<std::size_t>(index)];
        return Value::string(std::move(result));
    });
    registerFunction("str.index_of", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "str.index_of");
        const auto value = requireString(args[0], location, "str.index_of value");
        const auto search = requireString(args[1], location, "str.index_of search");
        const auto byteIndex = value.find(search);
        if (byteIndex == std::string::npos) return Value::integer(-1);
        return Value::integer(utf8Length(value.substr(0, byteIndex)));
    });

    registerFunction("list.append", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "list.append");
        requireList(args[0], location, "list.append target")->push_back(args[1]);
        return Value::none();
    });
    registerFunction("list.remove", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "list.remove");
        const auto values = requireList(args[0], location, "list.remove target");
        const auto found = std::find_if(values->begin(), values->end(), [&](const Value& item) { return valuesEqual(item, args[1]); });
        if (found == values->end()) return Value::boolean(false);
        values->erase(found);
        return Value::boolean(true);
    });
    registerFunction("list.insert", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "list.insert");
        const auto values = requireList(args[0], location, "list.insert target");
        const auto index = requireInt(args[1], location, "list.insert index");
        if (index < 0 || index > static_cast<std::int64_t>(values->size())) {
            throw SnakeError(ErrorKind::Runtime, location, "list.insert index is outside 0 through list.length(target).");
        }
        values->insert(values->begin() + index, args[2]);
        return Value::none();
    });
    registerFunction("list.length", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "list.length");
        return Value::integer(static_cast<std::int64_t>(requireList(args[0], location, "list.length value")->size()));
    });
    registerFunction("list.contains", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "list.contains");
        const auto values = requireList(args[0], location, "list.contains value");
        return Value::boolean(std::any_of(values->begin(), values->end(), [&](const Value& item) { return valuesEqual(item, args[1]); }));
    });
    registerFunction("list.sort", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "list.sort");
        const auto values = requireList(args[0], location, "list.sort target");
        const bool numeric = std::all_of(values->begin(), values->end(), [](const Value& value) { return value.isNumeric(); });
        const bool strings = std::all_of(values->begin(), values->end(), [](const Value& value) { return value.type == ValueType::Str; });
        if (!numeric && !strings && !values->empty()) {
            throw SnakeError(ErrorKind::Type, location, "list.sort requires all values to be numeric or all values to be str.");
        }
        std::stable_sort(values->begin(), values->end(), [numeric](const Value& left, const Value& right) {
            return numeric ? numericAsDouble(left) < numericAsDouble(right)
                           : std::get<std::string>(left.data) < std::get<std::string>(right.data);
        });
        return Value::none();
    });
    registerFunction("list.reverse", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "list.reverse");
        const auto values = requireList(args[0], location, "list.reverse target");
        std::reverse(values->begin(), values->end());
        return Value::none();
    });
    registerFunction("list.slice", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "list.slice");
        const auto values = requireList(args[0], location, "list.slice value");
        const auto start = requireInt(args[1], location, "list.slice start");
        const auto end = requireInt(args[2], location, "list.slice end");
        if (start < 0 || end < start || end > static_cast<std::int64_t>(values->size())) {
            throw SnakeError(ErrorKind::Runtime, location, "list.slice requires 0 <= start <= end <= list.length(value).");
        }
        return Value::list(ValueList(values->begin() + start, values->begin() + end));
    });

    registerFunction("assert", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "assert");
        if (args[0].type != ValueType::Bool) {
            throw SnakeError(ErrorKind::Type, location,
                             "assert condition expected bool, got " + args[0].typeName() + ".");
        }
        if (!std::get<bool>(args[0].data)) {
            throw SnakeError(ErrorKind::Assertion, location, "Assertion failed: the condition was false.");
        }
        return Value::none();
    });
    registerFunction("assert.raises", [](Interpreter& interpreter, const std::vector<Value>& args,
                                           const SourceLocation& location) {
        requireArity(args, 1, location, "assert.raises");
        if (args[0].type != ValueType::Function) {
            throw SnakeError(ErrorKind::Type, location,
                             "assert.raises expected a function name, got " + args[0].typeName() + ".");
        }
        const std::string functionName = std::get<FunctionValue>(args[0].data).name;
        try {
            (void)interpreter.callUserFunction(functionName, {}, location);
        } catch (const SnakeError&) {
            return Value::none();
        }
        throw SnakeError(ErrorKind::Assertion, location,
                         "assert.raises expected '" + functionName + "' to raise a Snake error, but it completed successfully.");
    });
    registerFunction("fail", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) -> Value {
        requireArity(args, 1, location, "fail");
        throw SnakeError(ErrorKind::ExplicitFailure, location,
                         requireString(args[0], location, "fail message"));
    });

    registerFunction("file.exists", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.exists");
        std::error_code ec;
        return Value::boolean(std::filesystem::exists(safePath(args[0], location, "file.exists path"), ec) && !ec);
    });
    registerFunction("file.read", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.read");
        const auto path = safePath(args[0], location, "file.read path");
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            throw SnakeError(ErrorKind::Io, location, "Could not read file '" + path.string() + "'.");
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return Value::string(buffer.str());
    });
    registerFunction("file.write", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "file.write");
        const auto path = safePath(args[0], location, "file.write path");
        const auto content = requireString(args[1], location, "file.write content");
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw SnakeError(ErrorKind::Io, location, "Could not write file '" + path.string() + "'.");
        }
        out << content;
        return Value::boolean(true);
    });
    registerFunction("file.append", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "file.append");
        const auto path = safePath(args[0], location, "file.append path");
        const auto content = requireString(args[1], location, "file.append content");
        std::ofstream out(path, std::ios::binary | std::ios::app);
        if (!out) {
            throw SnakeError(ErrorKind::Io, location, "Could not append to file '" + path.string() + "'.");
        }
        out << content;
        return Value::boolean(true);
    });

    registerFunction("json.parse", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "json.parse");
        return json::parse(requireString(args[0], location, "json.parse text"), location);
    });
    registerFunction("json.stringify", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "json.stringify");
        const bool pretty = args.size() == 2 ? requireBool(args[1], location, "json.stringify pretty") : false;
        return Value::string(json::stringify(args[0], location, pretty));
    });
    registerFunction("dict.from_object", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "dict.from_object");
        if (args[0].type != ValueType::Object) {
            throw SnakeError(ErrorKind::Type, location, "dict.from_object expected object.");
        }
        return convertStructured(args[0], false, location);
    });
    registerFunction("object.from_dict", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "object.from_dict");
        if (args[0].type != ValueType::Dict) {
            throw SnakeError(ErrorKind::Type, location, "object.from_dict expected dict.");
        }
        return convertStructured(args[0], true, location);
    });
    registerFunction("net.http.get", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 3, location, "net.http.get");
        network::HttpOptions options;
        if (args.size() >= 2) options.headers = args[1];
        if (args.size() == 3) options.timeoutMilliseconds = requireInt(args[2], location, "net.http.get timeout");
        return network::httpRequest("GET", requireString(args[0], location, "net.http.get url"), "", options, location);
    });
    registerFunction("net.http.post", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 2, 4, location, "net.http.post");
        network::HttpOptions options;
        if (args.size() >= 3) options.headers = args[2];
        if (args.size() == 4) options.timeoutMilliseconds = requireInt(args[3], location, "net.http.post timeout");
        return network::httpRequest("POST", requireString(args[0], location, "net.http.post url"),
                                    requireString(args[1], location, "net.http.post body"), options, location);
    });
    registerFunction("net.http.request", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "net.http.request");
        return http_runtime::request(requireString(args[0], location, "net.http.request method"),
                                     requireString(args[1], location, "net.http.request url"), location);
    });
    registerFunction("net.http.start_get", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 3, location, "net.http.start_get");
        const Value headers = args.size() >= 2 ? args[1] : Value::dictionary();
        const auto timeout = args.size() == 3 ? requireInt(args[2], location, "net.http.start_get timeout") : 10000;
        return http_runtime::start("GET", requireString(args[0], location, "net.http.start_get url"),
                                   "", headers, timeout, interpreter.testMode(), location);
    });
    registerFunction("net.http.start_post", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 2, 4, location, "net.http.start_post");
        const Value headers = args.size() >= 3 ? args[2] : Value::dictionary();
        const auto timeout = args.size() == 4 ? requireInt(args[3], location, "net.http.start_post timeout") : 10000;
        return http_runtime::start("POST", requireString(args[0], location, "net.http.start_post url"),
                                   requireString(args[1], location, "net.http.start_post body"), headers,
                                   timeout, interpreter.testMode(), location);
    });
    const auto registerBodylessStart = [this](const std::string& name, const std::string& method) {
        registerFunction(name, [name, method](Interpreter& interpreter, const std::vector<Value>& args,
                                              const SourceLocation& location) {
            requireArityRange(args, 1, 3, location, name);
            const Value headers = args.size() >= 2 ? args[1] : Value::dictionary();
            const auto timeout = args.size() == 3 ? requireInt(args[2], location, name + " timeout") : 10000;
            return http_runtime::start(method, requireString(args[0], location, name + " url"), "",
                                       headers, timeout, interpreter.testMode(), location);
        });
    };
    registerBodylessStart("net.http.start_put", "PUT");
    registerBodylessStart("net.http.start_patch", "PATCH");
    registerBodylessStart("net.http.start_delete", "DELETE");
    registerFunction("net.http.is_done", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "net.http.is_done");
        if (args[0].type == ValueType::Native) return Value::boolean(http_runtime::isDone(args[0], location));
        return Value::boolean(network::httpRequestDone(requireInt(args[0], location, "net.http.is_done handle"), location));
    });
    registerFunction("net.http.result", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "net.http.result");
        if (args[0].type == ValueType::Native) return http_runtime::result(args[0], location);
        return network::takeHttpResult(requireInt(args[0], location, "net.http.result handle"), location);
    });
    registerFunction("net.http.cancel", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "net.http.cancel");
        if (args[0].type == ValueType::Native) {
            http_runtime::cancel(args[0], location);
            return Value::none();
        }
        network::cancelHttpRequest(requireInt(args[0], location, "net.http.cancel handle"), location);
        return Value::none();
    });
    registerFunction("net.http.mock", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "net.http.mock");
        http_runtime::mock(requireString(args[0], location, "net.http.mock pattern"), args[1],
                           interpreter.testMode(), location);
        return Value::none();
    });
    registerFunction("net.http.start_get_stream", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 3, location, "net.http.start_get_stream");
        const Value headers = args.size() >= 2 ? args[1] : Value::dictionary();
        const auto timeout = args.size() == 3 ? requireInt(args[2], location, "net.http.start_get_stream timeout") : 10000;
        return http_runtime::start("GET", requireString(args[0], location, "net.http.start_get_stream url"),
                                   "", headers, timeout, interpreter.testMode(), location);
    });
    registerFunction("net.url.build", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "net.url.build");
        return Value::string(http_runtime::buildUrl(requireString(args[0], location, "net.url.build base"),
                                                    args[1], args[2], location));
    });
    registerFunction("sqlite.open", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "sqlite.open");
        const auto path = requireString(args[0], location, "sqlite.open path");
        return storage_runtime::openSqlite(interpreter.resolveDataPath(path, location), location);
    });
    registerFunction("storage.kv_open", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "storage.kv_open");
        return storage_runtime::openKv(
            interpreter.resolveDataPath(requireString(args[0], location, "storage.kv_open path"), location),
            location);
    });
    registerFunction("storage.json_file", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "storage.json_file");
        return storage_runtime::openJsonFile(
            interpreter.resolveDataPath(requireString(args[0], location, "storage.json_file path"), location),
            location);
    });
    registerFunction("cache.create", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "cache.create");
        return storage_runtime::createCache(requireInt(args[0], location, "cache.create max entries"),
                                            requireNumber(args[1], location, "cache.create TTL"), location);
    });
    registerFunction("discord.client", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "discord.client");
        return discord_runtime::client(requireString(args[0], location, "discord.client token"), location);
    });
    registerFunction("discord.mock_client", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "discord.mock_client");
        return discord_runtime::mockClient(location);
    });
    registerFunction("discord.command_router", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "discord.command_router");
        return discord_runtime::commandRouter(requireString(args[0], location, "discord.command_router prefix"), location);
    });
    registerFunction("discord.guild_config", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "discord.guild_config");
        return discord_runtime::guildConfig(args[0], location);
    });
    registerFunction("discord.webhook.send", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "discord.webhook.send");
        return discord_runtime::sendWebhook(interpreter,
                                            requireString(args[0], location, "discord.webhook.send URL"),
                                            args[1], location);
    });
    registerFunction("discord.verify_interaction", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "discord.verify_interaction");
        return Value::boolean(discord_runtime::verifyInteraction(
            args[0], requireString(args[1], location, "discord.verify_interaction public key"), location));
    });
    const auto registerInterpreterSpecial = [this](const std::string& name) {
        registerFunction(name, [name](Interpreter&, const std::vector<Value>&,
                                      const SourceLocation& location) -> Value {
            throw SnakeError(ErrorKind::Internal, location,
                             name + " should have been handled by the interpreter.");
        });
    };
    registerInterpreterSpecial("config.load");
    registerInterpreterSpecial("runtime.on_shutdown");
    registerInterpreterSpecial("runtime.shutdown");
    registerInterpreterSpecial("process.on_signal");
    registerInterpreterSpecial("health.set_check");
    registerInterpreterSpecial("health.status");
    registerInterpreterSpecial("events.on");
    registerInterpreterSpecial("events.emit");
    registerInterpreterSpecial("scheduler.every");
    registerInterpreterSpecial("scheduler.cron");
    registerInterpreterSpecial("scheduler.cancel");
    registerInterpreterSpecial("scheduler.clear");
    registerFunction("log.set_level", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "log.set_level");
        operations::setLogLevel(requireString(args[0], location, "log.set_level level"), location);
        return Value::none();
    });
    registerFunction("log.set_format", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "log.set_format");
        operations::setLogFormat(requireString(args[0], location, "log.set_format format"), location);
        return Value::none();
    });
    const auto registerLogger = [this](const std::string& name, const std::string& level) {
        registerFunction(name, [name, level](Interpreter& interpreter, const std::vector<Value>& args,
                                             const SourceLocation& location) {
            requireArityRange(args, 1, 2, location, name);
            operations::writeLog(interpreter.output(), interpreter.errors(), level,
                                 requireString(args[0], location, name + " message"),
                                 args.size() == 2 ? args[1] : Value::dictionary(), location);
            return Value::none();
        });
    };
    registerLogger("log.debug", "debug");
    registerLogger("log.info", "info");
    registerLogger("log.warn", "warn");
    registerLogger("log.error", "error");
    registerFunction("metrics.increment", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "metrics.increment");
        operations::incrementMetric(requireString(args[0], location, "metrics.increment name"),
                                    args.size() == 2 ? requireNumber(args[1], location, "metrics.increment amount") : 1.0,
                                    location);
        return Value::none();
    });
    registerFunction("metrics.gauge", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "metrics.gauge");
        operations::gaugeMetric(requireString(args[0], location, "metrics.gauge name"),
                                requireNumber(args[1], location, "metrics.gauge value"), location);
        return Value::none();
    });
    registerFunction("metrics.snapshot", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "metrics.snapshot");
        return operations::metricsSnapshot();
    });
    registerFunction("process.pid", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "process.pid");
#ifdef _WIN32
        return Value::integer(static_cast<std::int64_t>(GetCurrentProcessId()));
#else
        return Value::integer(0);
#endif
    });
    registerFunction("process.uptime", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "process.uptime");
        static const auto started = std::chrono::steady_clock::now();
        return Value::floating(std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
    });
    registerFunction("http_server.create", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "http_server.create");
        return server_runtime::create(location);
    });
    registerFunction("http_server.response", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "http_server.response");
        return server_runtime::textResponse(200, "", location);
    });
    registerFunction("http_server.text_response", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "http_server.text_response");
        return server_runtime::textResponse(requireInt(args[0], location, "response status"),
                                            requireString(args[1], location, "response text"), location);
    });
    registerFunction("http_server.json_response", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "http_server.json_response");
        return server_runtime::jsonResponse(requireInt(args[0], location, "response status"), args[1], location);
    });
    registerFunction("http_server.stream_response", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "http_server.stream_response");
        return server_runtime::streamResponse(requireInt(args[0], location, "response status"), location);
    });
    registerFunction("net.websocket.connect", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "net.websocket.connect");
        const auto timeout = args.size() == 2 ? requireInt(args[1], location, "net.websocket.connect timeout") : 10000;
        return Value::integer(network::websocketConnect(requireString(args[0], location, "net.websocket.connect url"), timeout, location));
    });
    registerFunction("net.websocket.start_connect", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "net.websocket.start_connect");
        const auto timeout = args.size() == 2 ? requireInt(args[1], location, "net.websocket.start_connect timeout") : 10000;
        return websocket_runtime::startConnect(requireString(args[0], location, "net.websocket.start_connect url"),
                                               timeout, location);
    });
    registerFunction("net.websocket.is_open", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "net.websocket.is_open");
        return Value::boolean(network::websocketIsOpen(requireInt(args[0], location, "net.websocket.is_open handle")));
    });
    registerFunction("net.websocket.send_text", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "net.websocket.send_text");
        network::websocketSendText(requireInt(args[0], location, "net.websocket.send_text handle"),
                                   requireString(args[1], location, "net.websocket.send_text text"), location);
        return Value::none();
    });
    registerFunction("net.websocket.send_binary", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "net.websocket.send_binary");
        network::websocketSendBinary(requireInt(args[0], location, "net.websocket.send_binary handle"), args[1], location);
        return Value::none();
    });
    registerFunction("net.websocket.receive", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "net.websocket.receive");
        const auto limit = args.size() == 2 ? requireInt(args[1], location, "net.websocket.receive payload limit") : 1024 * 1024;
        if (limit < 1) throw SnakeError(ErrorKind::Network, location, "WebSocket payload limit must be positive.");
        return network::websocketReceive(requireInt(args[0], location, "net.websocket.receive handle"),
                                         static_cast<std::size_t>(limit), location);
    });
    registerFunction("net.websocket.close", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "net.websocket.close");
        network::websocketClose(requireInt(args[0], location, "net.websocket.close handle"), location);
        return Value::none();
    });
    registerFunction("file.delete", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "file.delete");
        const auto path = safePath(args[0], location, "file.delete path");
        std::error_code ec;
        const bool removed = std::filesystem::remove(path, ec);
        if (ec) {
            throw SnakeError(ErrorKind::Io, location, "Could not delete file '" + path.string() + "'.");
        }
        return Value::boolean(removed);
    });

    registerFunction("math.abs", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.abs");
        if (args[0].type == ValueType::Int) return Value::integer(std::llabs(std::get<std::int64_t>(args[0].data)));
        return Value::floating(std::fabs(requireNumber(args[0], location, "math.abs")));
    });
    registerFunction("math.min", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.min");
        const double value = std::min(requireNumber(args[0], location, "math.min"), requireNumber(args[1], location, "math.min"));
        return args[0].type == ValueType::Int && args[1].type == ValueType::Int ? Value::integer(static_cast<std::int64_t>(value)) : Value::floating(value);
    });
    registerFunction("math.max", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.max");
        const double value = std::max(requireNumber(args[0], location, "math.max"), requireNumber(args[1], location, "math.max"));
        return args[0].type == ValueType::Int && args[1].type == ValueType::Int ? Value::integer(static_cast<std::int64_t>(value)) : Value::floating(value);
    });
    registerFunction("math.clamp", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "math.clamp");
        const double value = requireNumber(args[0], location, "math.clamp value");
        const double minimum = requireNumber(args[1], location, "math.clamp minimum");
        const double maximum = requireNumber(args[2], location, "math.clamp maximum");
        if (minimum > maximum) throw SnakeError(ErrorKind::Runtime, location, "math.clamp minimum cannot exceed maximum.");
        const double result = std::clamp(value, minimum, maximum);
        return args[0].type == ValueType::Int && args[1].type == ValueType::Int && args[2].type == ValueType::Int
                   ? Value::integer(static_cast<std::int64_t>(result)) : Value::floating(result);
    });
    registerFunction("math.round", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.round");
        return Value::integer(static_cast<std::int64_t>(std::llround(requireNumber(args[0], location, "math.round"))));
    });
    registerFunction("math.floor", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.floor");
        return Value::integer(static_cast<std::int64_t>(std::floor(requireNumber(args[0], location, "math.floor"))));
    });
    registerFunction("math.ceil", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.ceil");
        return Value::integer(static_cast<std::int64_t>(std::ceil(requireNumber(args[0], location, "math.ceil"))));
    });
    registerFunction("math.sqrt", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.sqrt");
        const double value = requireNumber(args[0], location, "math.sqrt");
        if (value < 0) throw SnakeError(ErrorKind::Runtime, location, "math.sqrt cannot take a negative value.");
        return Value::floating(std::sqrt(value));
    });
    registerFunction("math.power", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.power");
        return Value::floating(std::pow(requireNumber(args[0], location, "math.power"), requireNumber(args[1], location, "math.power")));
    });
    registerFunction("math.pow", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "math.pow");
        return Value::floating(std::pow(requireNumber(args[0], location, "math.pow base"),
                                        requireNumber(args[1], location, "math.pow exponent")));
    });
    registerFunction("math.sin", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.sin");
        return Value::floating(std::sin(requireNumber(args[0], location, "math.sin")));
    });
    registerFunction("math.cos", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.cos");
        return Value::floating(std::cos(requireNumber(args[0], location, "math.cos")));
    });
    registerFunction("math.tan", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "math.tan");
        return Value::floating(std::tan(requireNumber(args[0], location, "math.tan")));
    });

    registerFunction("cpu.random.number", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "cpu.random.number");
        if (args[0].type != ValueType::Range) {
            throw SnakeError(ErrorKind::Type, location, "cpu.random.number expects an inclusive range like 1 t 10.");
        }
        const auto range = std::get<RangeValue>(args[0].data);
        if (!range.integer) {
            throw SnakeError(ErrorKind::Type, location, "cpu.random.number expects an int range.");
        }
        if (range.start > range.end) {
            throw SnakeError(ErrorKind::Runtime, location, "cpu.random.number range start is greater than the end.");
        }
        std::uniform_int_distribution<std::int64_t> distribution(
            static_cast<std::int64_t>(range.start), static_cast<std::int64_t>(range.end));
        return Value::integer(distribution(rng()));
    });
    registerFunction("cpu.random.float", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "cpu.random.float");
        const double start = requireNumber(args[0], location, "cpu.random.float start");
        const double end = requireNumber(args[1], location, "cpu.random.float end");
        if (start > end) {
            throw SnakeError(ErrorKind::Runtime, location, "cpu.random.float range start is greater than the end.");
        }
        std::uniform_real_distribution<double> distribution(start, end);
        return Value::floating(distribution(rng()));
    });
    registerFunction("cpu.random.bool", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "cpu.random.bool");
        std::bernoulli_distribution distribution(0.5);
        return Value::boolean(distribution(rng()));
    });

    registerFunction("time.wait", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "time.wait");
        const double seconds = requireNumber(args[0], location, "time.wait");
        if (seconds < 0) {
            throw SnakeError(ErrorKind::Runtime, location, "time.wait cannot wait a negative number of seconds.");
        }
        std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
        return Value::none();
    });
    registerFunction("time.now", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "time.now");
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        return Value::floating(std::chrono::duration<double>(now).count());
    });
    registerFunction("time.millis", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "time.millis");
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return Value::integer(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    });
    registerFunction("time.dt", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "time.dt");
        return Value::floating(engine::deltaTime());
    });
    registerFunction("time.set_max_delta", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "time.set_max_delta");
        const double seconds = requireNumber(args[0], location, "time.set_max_delta seconds");
        if (seconds <= 0.0 || seconds > 1.0) {
            throw SnakeError(ErrorKind::Runtime, location, "time.set_max_delta must be greater than 0.0 and at most 1.0 second.");
        }
        engine::setMaximumDelta(seconds);
        return Value::none();
    });

    registerFunction("system.os", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "system.os");
#ifdef _WIN32
        return Value::string("windows");
#else
        return Value::string("unknown");
#endif
    });

    registerFunction("audio.beep", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "audio.beep");
        const auto frequency = requireInt(args[0], location, "audio.beep frequency");
        const double seconds = requireNumber(args[1], location, "audio.beep seconds");
        if (frequency < 37 || frequency > 32767) {
            throw SnakeError(ErrorKind::Runtime, location, "audio.beep frequency must be from 37 through 32767 Hz.");
        }
        if (seconds < 0.0) {
            throw SnakeError(ErrorKind::Runtime, location, "audio.beep duration cannot be negative.");
        }
#ifdef _WIN32
        Beep(static_cast<DWORD>(frequency), static_cast<DWORD>(seconds * 1000.0));
#else
        (void)frequency;
        (void)seconds;
#endif
        return Value::none();
    });
    registerFunction("audio.load_sound", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "audio.load_sound");
        const auto path = sourceRelativePath(interpreter, args[0], location, "audio.load_sound path");
        try {
            return Value::integer(audio::loadSound(path.string()));
        } catch (const std::exception& error) {
            throw SnakeError(ErrorKind::Io, location, error.what());
        }
    });
    registerFunction("audio.load_music", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "audio.load_music");
        const auto path = sourceRelativePath(interpreter, args[0], location, "audio.load_music path");
        try {
            return Value::integer(audio::loadMusic(path.string()));
        } catch (const std::exception& error) {
            throw SnakeError(ErrorKind::Io, location, error.what());
        }
    });
    registerFunction("audio.play", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "audio.play");
        const auto id = requireInt(args[0], location, "audio.play sound");
        const bool loop = args.size() == 2 ? requireBool(args[1], location, "audio.play loop") : false;
        try { audio::play(id, loop); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });
    registerFunction("audio.play_music", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 1, 2, location, "audio.play_music");
        const auto id = requireInt(args[0], location, "audio.play_music music");
        const bool loop = args.size() == 2 ? requireBool(args[1], location, "audio.play_music loop") : false;
        try { audio::playMusic(id, loop); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });
    registerFunction("audio.set_volume", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "audio.set_volume");
        const auto id = requireInt(args[0], location, "audio.set_volume resource");
        const double volume = requireNumber(args[1], location, "audio.set_volume volume");
        if (volume < 0.0 || volume > 1.0) throw SnakeError(ErrorKind::Runtime, location, "audio.set_volume must be from 0.0 through 1.0.");
        try { audio::setVolume(id, volume); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });
    registerFunction("audio.stop", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "audio.stop");
        try { audio::stop(requireInt(args[0], location, "audio.stop resource")); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });
    registerFunction("audio.pause", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "audio.pause");
        try { audio::pause(requireInt(args[0], location, "audio.pause resource")); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });
    registerFunction("audio.resume", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "audio.resume");
        try { audio::resume(requireInt(args[0], location, "audio.resume resource")); }
        catch (const std::exception& error) { throw SnakeError(ErrorKind::Runtime, location, error.what()); }
        return Value::none();
    });

    registerFunction("input.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.keyDown");
        return Value::boolean(render2d::keyDown(requireString(args[0], location, "input.keyDown key")) ||
                              render3d::keyDown(requireString(args[0], location, "input.keyDown key")));
    });
    registerFunction("input.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouseX");
        return Value::floating(render2d::mouseX());
    });
    registerFunction("input.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouseY");
        return Value::floating(render2d::mouseY());
    });
    registerFunction("input.mouseDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.mouseDown");
        return Value::boolean(render2d::mouseDown(requireInt(args[0], location, "input.mouseDown button")));
    });
    registerFunction("input.is_key_down", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.is_key_down");
        const auto key = requireNamedChoice(args[0], "Key", location, "input.is_key_down key");
        requireChoice(key, engine::keyNames(), location, "input.is_key_down");
        return Value::boolean(engine::keyDown(key));
    });
    registerFunction("input.was_key_pressed", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.was_key_pressed");
        const auto key = requireNamedChoice(args[0], "Key", location, "input.was_key_pressed key");
        requireChoice(key, engine::keyNames(), location, "input.was_key_pressed");
        return Value::boolean(engine::keyPressed(key));
    });
    registerFunction("input.was_key_released", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.was_key_released");
        const auto key = requireNamedChoice(args[0], "Key", location, "input.was_key_released key");
        requireChoice(key, engine::keyNames(), location, "input.was_key_released");
        return Value::boolean(engine::keyReleased(key));
    });
    registerFunction("input.mouse_x", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouse_x");
        return Value::floating(engine::mousePosition().first);
    });
    registerFunction("input.mouse_y", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouse_y");
        return Value::floating(engine::mousePosition().second);
    });
    registerFunction("input.mouse_position", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouse_position");
        const auto [x, y] = engine::mousePosition();
        return Value::list({Value::floating(x), Value::floating(y)});
    });
    registerFunction("input.is_mouse_down", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.is_mouse_down");
        const auto button = requireNamedChoice(args[0], "MouseButton", location, "input.is_mouse_down button");
        requireChoice(button, engine::mouseButtonNames(), location, "input.is_mouse_down");
        return Value::boolean(engine::mouseDown(button));
    });
    registerFunction("input.was_mouse_pressed", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.was_mouse_pressed");
        const auto button = requireNamedChoice(args[0], "MouseButton", location, "input.was_mouse_pressed button");
        requireChoice(button, engine::mouseButtonNames(), location, "input.was_mouse_pressed");
        return Value::boolean(engine::mousePressed(button));
    });
    registerFunction("input.was_mouse_released", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.was_mouse_released");
        const auto button = requireNamedChoice(args[0], "MouseButton", location, "input.was_mouse_released button");
        requireChoice(button, engine::mouseButtonNames(), location, "input.was_mouse_released");
        return Value::boolean(engine::mouseReleased(button));
    });
    registerFunction("input.mouse_wheel", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "input.mouse_wheel");
        return Value::floating(engine::mouseWheel());
    });
    registerFunction("input.is_gamepad_connected", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.is_gamepad_connected");
        requireGamepad(args[0], location, "input.is_gamepad_connected", true);
        return Value::boolean(engine::isGamepadConnected(requireInt(args[0], location, "controller")));
    });
    const auto gamepadButton = [](const std::vector<Value>& args, const SourceLocation& location,
                                  const std::string& function, auto query) -> Value {
        requireArity(args, 2, location, function);
        requireGamepad(args[0], location, function);
        const auto index = requireInt(args[0], location, function + " controller");
        const auto button = requireNamedChoice(args[1], "GamepadButton", location, function + " button");
        requireChoice(button, engine::gamepadButtonNames(), location, function);
        return Value::boolean(query(index, button));
    };
    registerFunction("input.is_button_down", [gamepadButton](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        return gamepadButton(args, location, "input.is_button_down", engine::gamepadButtonDown);
    });
    registerFunction("input.was_button_pressed", [gamepadButton](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        return gamepadButton(args, location, "input.was_button_pressed", engine::gamepadButtonPressed);
    });
    registerFunction("input.was_button_released", [gamepadButton](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        return gamepadButton(args, location, "input.was_button_released", engine::gamepadButtonReleased);
    });
    registerFunction("input.left_stick", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.left_stick");
        requireGamepad(args[0], location, "input.left_stick");
        const auto [x, y] = engine::leftStick(requireInt(args[0], location, "controller"));
        return Value::list({Value::floating(x), Value::floating(y)});
    });
    registerFunction("input.right_stick", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.right_stick");
        requireGamepad(args[0], location, "input.right_stick");
        const auto [x, y] = engine::rightStick(requireInt(args[0], location, "controller"));
        return Value::list({Value::floating(x), Value::floating(y)});
    });
    registerFunction("input.left_trigger", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.left_trigger");
        requireGamepad(args[0], location, "input.left_trigger");
        return Value::floating(engine::leftTrigger(requireInt(args[0], location, "controller")));
    });
    registerFunction("input.right_trigger", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.right_trigger");
        requireGamepad(args[0], location, "input.right_trigger");
        return Value::floating(engine::rightTrigger(requireInt(args[0], location, "controller")));
    });
    registerFunction("input.set_gamepad_deadzone", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "input.set_gamepad_deadzone");
        const double deadzone = requireNumber(args[0], location, "input.set_gamepad_deadzone value");
        if (deadzone < 0.0 || deadzone >= 1.0) {
            throw SnakeError(ErrorKind::Runtime, location, "input.set_gamepad_deadzone must be from 0.0 up to, but not including, 1.0.");
        }
        engine::setGamepadDeadzone(deadzone);
        return Value::none();
    });

    registerFunction("render2d.open", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.open");
        return Value::boolean(render2d::open(requireInt(args[0], location, "render2d.open width"),
                                             requireInt(args[1], location, "render2d.open height"),
                                             requireString(args[2], location, "render2d.open title")));
    });
    registerFunction("render2d.title", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.title");
        render2d::setTitle(requireString(args[0], location, "render2d.title"));
        return Value::none();
    });
    registerFunction("render2d.clear", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.clear");
        auto r = requireInt(args[0], location, "render2d.clear r");
        auto g = requireInt(args[1], location, "render2d.clear g");
        auto b = requireInt(args[2], location, "render2d.clear b");
        assertColor(r, location, "red"); assertColor(g, location, "green"); assertColor(b, location, "blue");
        render2d::clear(r, g, b);
        return Value::none();
    });
    registerFunction("render2d.rectangle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 7, location, "render2d.rectangle");
        render2d::rectangle(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                            requireNumber(args[2], location, "width"), requireNumber(args[3], location, "height"),
                            requireInt(args[4], location, "red"), requireInt(args[5], location, "green"), requireInt(args[6], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.circle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 6, location, "render2d.circle");
        render2d::circle(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                         requireNumber(args[2], location, "radius"),
                         requireInt(args[3], location, "red"), requireInt(args[4], location, "green"), requireInt(args[5], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.line", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 7, location, "render2d.line");
        render2d::line(requireNumber(args[0], location, "x1"), requireNumber(args[1], location, "y1"),
                       requireNumber(args[2], location, "x2"), requireNumber(args[3], location, "y2"),
                       requireInt(args[4], location, "red"), requireInt(args[5], location, "green"), requireInt(args[6], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.triangle", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 9, location, "render2d.triangle");
        render2d::triangle(requireNumber(args[0], location, "x1"), requireNumber(args[1], location, "y1"),
                           requireNumber(args[2], location, "x2"), requireNumber(args[3], location, "y2"),
                           requireNumber(args[4], location, "x3"), requireNumber(args[5], location, "y3"),
                           requireInt(args[6], location, "red"), requireInt(args[7], location, "green"), requireInt(args[8], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.text", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 6, location, "render2d.text");
        render2d::text(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"),
                       requireString(args[2], location, "text"),
                       requireInt(args[3], location, "red"), requireInt(args[4], location, "green"), requireInt(args[5], location, "blue"));
        return Value::none();
    });
    registerFunction("render2d.loadImage", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.loadImage");
        return Value::integer(render2d::loadImage(requireString(args[0], location, "render2d.loadImage path")));
    });
    registerFunction("render2d.drawImage", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render2d.drawImage");
        render2d::drawImage(requireInt(args[0], location, "image"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"));
        return Value::none();
    });
    registerFunction("render2d.load_texture", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.load_texture");
        const auto path = sourceRelativePath(interpreter, args[0], location, "render2d.load_texture path");
        const auto id = render2d::loadTexture(path.string());
        if (id == 0) throw SnakeError(ErrorKind::Io, location, "Could not decode PNG or BMP texture '" + path.string() + "'.");
        return Value::integer(id);
    });
    registerFunction("render2d.draw_sprite", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArityRange(args, 3, 4, location, "render2d.draw_sprite");
        render2d::SpriteOptions options;
        if (args.size() == 4) options = spriteOptions(args[3], location);
        render2d::drawSprite(requireInt(args[0], location, "render2d.draw_sprite texture"),
                             requireNumber(args[1], location, "render2d.draw_sprite x"),
                             requireNumber(args[2], location, "render2d.draw_sprite y"), options);
        return Value::none();
    });
    registerFunction("render2d.load_font", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "render2d.load_font");
        const auto path = sourceRelativePath(interpreter, args[0], location, "render2d.load_font path");
        const auto size = requireInt(args[1], location, "render2d.load_font pixel size");
        if (size <= 0 || size > 512) throw SnakeError(ErrorKind::Runtime, location, "render2d.load_font pixel size must be from 1 through 512.");
        const auto id = render2d::loadFont(path.string(), size);
        if (id == 0) throw SnakeError(ErrorKind::Io, location, "Could not load TTF font '" + path.string() + "'.");
        return Value::integer(id);
    });
    registerFunction("render2d.draw_text", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        if (args.size() != 5 && args.size() != 7 && args.size() != 8) {
            throw SnakeError(ErrorKind::Runtime, location, "render2d.draw_text expects 5, 7, or 8 arguments.");
        }
        std::int64_t r = 255, g = 255, b = 255, a = 255;
        if (args.size() == 5) {
            const auto name = requireString(args[4], location, "render2d.draw_text colour");
            static const std::map<std::string, std::array<std::int64_t, 3>> colours = {
                {"white", {255, 255, 255}}, {"black", {0, 0, 0}}, {"red", {255, 0, 0}},
                {"green", {0, 255, 0}}, {"blue", {0, 0, 255}}, {"yellow", {255, 255, 0}},
                {"cyan", {0, 255, 255}}, {"magenta", {255, 0, 255}},
            };
            const auto found = colours.find(name);
            if (found == colours.end()) throw SnakeError(ErrorKind::Runtime, location, "Unknown text colour '" + name + "'.");
            r = found->second[0]; g = found->second[1]; b = found->second[2];
        } else {
            r = requireInt(args[4], location, "render2d.draw_text red");
            g = requireInt(args[5], location, "render2d.draw_text green");
            b = requireInt(args[6], location, "render2d.draw_text blue");
            if (args.size() == 8) a = requireInt(args[7], location, "render2d.draw_text alpha");
            assertColor(r, location, "red"); assertColor(g, location, "green");
            assertColor(b, location, "blue"); assertColor(a, location, "alpha");
        }
        render2d::drawText(requireInt(args[0], location, "render2d.draw_text font"),
                           requireString(args[1], location, "render2d.draw_text text"),
                           requireNumber(args[2], location, "render2d.draw_text x"),
                           requireNumber(args[3], location, "render2d.draw_text y"), r, g, b, a);
        return Value::none();
    });
    registerFunction("render2d.measure_text", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 2, location, "render2d.measure_text");
        const auto [width, height] = render2d::measureText(requireInt(args[0], location, "render2d.measure_text font"),
                                                           requireString(args[1], location, "render2d.measure_text text"));
        return Value::list({Value::floating(width), Value::floating(height)});
    });
    registerFunction("render2d.rectangles_overlap", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 8, location, "render2d.rectangles_overlap");
        const double ax = requireNumber(args[0], location, "ax"), ay = requireNumber(args[1], location, "ay");
        const double aw = requireNumber(args[2], location, "aw"), ah = requireNumber(args[3], location, "ah");
        const double bx = requireNumber(args[4], location, "bx"), by = requireNumber(args[5], location, "by");
        const double bw = requireNumber(args[6], location, "bw"), bh = requireNumber(args[7], location, "bh");
        if (aw < 0 || ah < 0 || bw < 0 || bh < 0) throw SnakeError(ErrorKind::Runtime, location, "Rectangle sizes cannot be negative.");
        return Value::boolean(ax <= bx + bw && ax + aw >= bx && ay <= by + bh && ay + ah >= by);
    });
    registerFunction("render2d.circle_overlap", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 6, location, "render2d.circle_overlap");
        const double ax = requireNumber(args[0], location, "ax"), ay = requireNumber(args[1], location, "ay");
        const double ar = requireNumber(args[2], location, "first radius");
        const double bx = requireNumber(args[3], location, "bx"), by = requireNumber(args[4], location, "by");
        const double br = requireNumber(args[5], location, "second radius");
        if (ar < 0 || br < 0) throw SnakeError(ErrorKind::Runtime, location, "Circle radii cannot be negative.");
        const double dx = ax - bx, dy = ay - by, radius = ar + br;
        return Value::boolean(dx * dx + dy * dy <= radius * radius);
    });
    registerFunction("render2d.present", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.present");
        render2d::present();
        return Value::none();
    });
    registerFunction("render2d.isOpen", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.isOpen");
        return Value::boolean(render2d::isOpen());
    });
    registerFunction("render2d.closeRequested", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.closeRequested");
        return Value::boolean(render2d::closeRequested());
    });
    registerFunction("render2d.close", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.close");
        render2d::close();
        return Value::none();
    });
    registerFunction("render2d.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.keyDown");
        return Value::boolean(render2d::keyDown(requireString(args[0], location, "render2d.keyDown key")));
    });
    registerFunction("render2d.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.mouseX");
        return Value::floating(render2d::mouseX());
    });
    registerFunction("render2d.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.mouseY");
        return Value::floating(render2d::mouseY());
    });
    registerFunction("render2d.mouseDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render2d.mouseDown");
        return Value::boolean(render2d::mouseDown(requireInt(args[0], location, "render2d.mouseDown button")));
    });
    registerFunction("render2d.deltaTime", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render2d.deltaTime");
        return Value::floating(render2d::deltaTime());
    });

    registerFunction("render3d.open", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render3d.open");
        return Value::boolean(render3d::open(requireInt(args[0], location, "render3d.open width"),
                                             requireInt(args[1], location, "render3d.open height"),
                                             requireString(args[2], location, "render3d.open title")));
    });
    registerFunction("render3d.createScene", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.createScene");
        return Value::boolean(render3d::createScene());
    });
    registerFunction("render3d.createCamera", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.createCamera");
        return Value::integer(render3d::createCamera(requireNumber(args[0], location, "render3d.createCamera fov")));
    });
    registerFunction("render3d.createCube", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.createCube");
        return Value::integer(render3d::createCube(requireNumber(args[0], location, "render3d.createCube size")));
    });
    registerFunction("render3d.load_mesh", [](Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.load_mesh");
        const auto path = sourceRelativePath(interpreter, args[0], location, "render3d.load_mesh path");
        try {
            const auto id = render3d::loadMesh(path.string());
            if (id == 0) throw std::runtime_error("The mesh could not be uploaded to the GPU.");
            return Value::integer(id);
        } catch (const std::exception& error) {
            throw SnakeError(ErrorKind::Io, location, error.what());
        }
    });
    registerFunction("render3d.create_model", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.create_model");
        const auto id = render3d::createModel(requireInt(args[0], location, "render3d.create_model mesh"));
        if (id == 0) throw SnakeError(ErrorKind::Runtime, location, "render3d.create_model received an unknown mesh or could not upload it.");
        return Value::integer(id);
    });
    registerFunction("render3d.setPosition", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setPosition");
        render3d::setPosition(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setRotation", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setRotation");
        render3d::setRotation(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setScale", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setScale");
        render3d::setScale(requireInt(args[0], location, "id"), requireNumber(args[1], location, "x"), requireNumber(args[2], location, "y"), requireNumber(args[3], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.setMaterialColor", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 4, location, "render3d.setMaterialColor");
        render3d::setMaterialColor(requireInt(args[0], location, "id"), requireInt(args[1], location, "red"), requireInt(args[2], location, "green"), requireInt(args[3], location, "blue"));
        return Value::none();
    });
    registerFunction("render3d.setDirectionalLight", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 3, location, "render3d.setDirectionalLight");
        render3d::setDirectionalLight(requireNumber(args[0], location, "x"), requireNumber(args[1], location, "y"), requireNumber(args[2], location, "z"));
        return Value::none();
    });
    registerFunction("render3d.render", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.render");
        render3d::render();
        return Value::none();
    });
    registerFunction("render3d.isOpen", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.isOpen");
        return Value::boolean(render3d::isOpen());
    });
    registerFunction("render3d.closeRequested", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.closeRequested");
        return Value::boolean(render3d::closeRequested());
    });
    registerFunction("render3d.close", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.close");
        render3d::close();
        return Value::none();
    });
    registerFunction("render3d.keyDown", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 1, location, "render3d.keyDown");
        return Value::boolean(render3d::keyDown(requireString(args[0], location, "render3d.keyDown key")));
    });
    registerFunction("render3d.mouseX", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.mouseX");
        return Value::floating(render3d::mouseX());
    });
    registerFunction("render3d.mouseY", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.mouseY");
        return Value::floating(render3d::mouseY());
    });
    registerFunction("render3d.deltaTime", [](Interpreter&, const std::vector<Value>& args, const SourceLocation& location) {
        requireArity(args, 0, location, "render3d.deltaTime");
        return Value::floating(render3d::deltaTime());
    });
}

bool BuiltinRegistry::has(const std::string& path) const {
    return functions_.contains(path);
}

Value BuiltinRegistry::call(const std::string& path, Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) const {
    const auto it = functions_.find(path);
    if (it == functions_.end()) {
        throw SnakeError(ErrorKind::Name, location, "Unknown built-in function '" + path + "'.");
    }
    if (interpreter.headless() && (path.starts_with("render2d.") || path.starts_with("render3d."))) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "Visual function '" + path + "' is unavailable in headless mode.");
    }
    if (interpreter.headless() && path.starts_with("audio.") && !interpreter.headlessAudioAllowed()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "Audio function '" + path + "' requires --allow-headless-audio in headless mode.");
    }
    if (interpreter.executingTask() &&
        (path == "time.wait" || path == "console.input" || path == "net.http.get" || path == "net.http.post" ||
         path == "net.websocket.connect" || path == "net.websocket.receive")) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "Blocking function '" + path + "' is unavailable inside a cooperative task.");
    }
    return it->second(interpreter, args, location);
}

std::vector<std::string> BuiltinRegistry::names() const {
    std::vector<std::string> result;
    result.reserve(functions_.size() + constants_.size());
    for (const auto& [name, fn] : functions_) {
        (void)fn;
        result.push_back(name);
    }
    for (const auto& [name, value] : constants_) {
        (void)value;
        result.push_back(name);
    }
    result.push_back("console");
    result.push_back("cpu");
    result.push_back("math");
    result.push_back("file");
    result.push_back("time");
    result.push_back("system");
    result.push_back("input");
    result.push_back("audio");
    result.push_back("render2d");
    result.push_back("render3d");
    result.push_back("Key");
    result.push_back("MouseButton");
    result.push_back("GamepadButton");
    result.push_back("bool");
    result.push_back("int");
    result.push_back("float");
    result.push_back("str");
    result.push_back("list");
    result.push_back("object");
    result.push_back("combine");
    result.push_back("lf");
    return result;
}

Value BuiltinRegistry::getConstant(const std::string& path, const SourceLocation& location) const {
    const auto it = constants_.find(path);
    if (it == constants_.end()) {
        throw SnakeError(ErrorKind::Name, location, "Unknown built-in constant '" + path + "'.");
    }
    return it->second;
}

bool BuiltinRegistry::hasConstant(const std::string& path) const {
    return constants_.contains(path);
}

void BuiltinRegistry::registerFunction(std::string path, BuiltinFunction function) {
    functions_.emplace(std::move(path), std::move(function));
}

void BuiltinRegistry::registerConstant(std::string path, Value value) {
    constants_.emplace(std::move(path), std::move(value));
}

} // namespace snake
