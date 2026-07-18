#include "runtime/Value.h"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_set>

namespace snake {

Value Value::none() {
    return Value{ValueType::None, std::monostate{}};
}

Value Value::boolean(bool value) {
    return Value{ValueType::Bool, value};
}

Value Value::integer(std::int64_t value) {
    return Value{ValueType::Int, value};
}

Value Value::floating(double value) {
    return Value{ValueType::Float, value};
}

Value Value::string(std::string value) {
    return Value{ValueType::Str, std::move(value)};
}

Value Value::list(ValueList values) {
    return Value{ValueType::List, std::make_shared<ValueList>(std::move(values))};
}

Value Value::dictionary() {
    return Value{ValueType::Dict, std::make_shared<ValueDictionary>()};
}

Value Value::tuple(ValueList values) {
    return Value{ValueType::Tuple, std::make_shared<TupleValue>(TupleValue{std::move(values)})};
}

Value Value::object(ValueObject values) {
    return Value{ValueType::Object, std::make_shared<ValueObject>(std::move(values))};
}

Value Value::range(std::int64_t start, std::int64_t end) {
    return Value{ValueType::Range, RangeValue{static_cast<double>(start), static_cast<double>(end), true}};
}

Value Value::numericRange(double start, double end, bool integer) {
    return Value{ValueType::Range, RangeValue{start, end, integer}};
}

Value Value::lookingFor(ValueType target) {
    return Value{ValueType::LookingFor, LookingForValue{target}};
}

Value Value::enumeration(std::string enumName, std::string member) {
    return Value{ValueType::Enum, EnumValue{std::move(enumName), std::move(member)}};
}

Value Value::function(std::string name) {
    return Value{ValueType::Function, FunctionValue{std::move(name)}};
}

Value Value::error(std::string message, std::string category, std::string file,
                   std::int64_t line, std::int64_t column) {
    return Value{ValueType::Error,
                 ErrorValue{std::move(message), std::move(category), std::move(file), line, column}};
}

Value Value::native(std::shared_ptr<NativeResource> resource) {
    return Value{ValueType::Native, std::move(resource)};
}

std::optional<Value> NativeResource::property(std::string_view,
                                              const SourceLocation&) const {
    return std::nullopt;
}

bool Value::isNumeric() const {
    return type == ValueType::Int || type == ValueType::Float;
}

bool Value::isTruthy() const {
    switch (type) {
    case ValueType::None: return false;
    case ValueType::Bool: return std::get<bool>(data);
    case ValueType::Int: return std::get<std::int64_t>(data) != 0;
    case ValueType::Float: return std::get<double>(data) != 0.0;
    case ValueType::Str: return !std::get<std::string>(data).empty();
    case ValueType::List: return !std::get<std::shared_ptr<ValueList>>(data)->empty();
    case ValueType::Dict: return !std::get<std::shared_ptr<ValueDictionary>>(data)->entries.empty();
    case ValueType::Tuple: return !std::get<std::shared_ptr<TupleValue>>(data)->values.empty();
    case ValueType::Object: return !std::get<std::shared_ptr<ValueObject>>(data)->empty();
    case ValueType::Range: return true;
    case ValueType::LookingFor: return true;
    case ValueType::Enum: return true;
    case ValueType::Function: return true;
    case ValueType::Error: return true;
    case ValueType::Native: return static_cast<bool>(std::get<std::shared_ptr<NativeResource>>(data));
    }
    return false;
}

std::string Value::typeName() const {
    return snake::typeName(type);
}

std::string Value::display() const {
    std::ostringstream out;
    switch (type) {
    case ValueType::None:
        return "none";
    case ValueType::Bool:
        return std::get<bool>(data) ? "true" : "false";
    case ValueType::Int:
        return std::to_string(std::get<std::int64_t>(data));
    case ValueType::Float: {
        out << std::setprecision(12) << std::get<double>(data);
        std::string text = out.str();
        if (text.find('.') != std::string::npos) {
            while (!text.empty() && text.back() == '0') {
                text.pop_back();
            }
            if (!text.empty() && text.back() == '.') {
                text.push_back('0');
            }
        } else if (text.find('e') == std::string::npos && text.find('E') == std::string::npos) {
            text += ".0";
        }
        return text;
    }
    case ValueType::Str:
        return std::get<std::string>(data);
    case ValueType::List: {
        out << "[";
        const auto& items = *std::get<std::shared_ptr<ValueList>>(data);
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i) {
                out << ", ";
            }
            out << items[i].display();
        }
        out << "]";
        return out.str();
    }
    case ValueType::Dict: {
        out << "{";
        const auto& entries = std::get<std::shared_ptr<ValueDictionary>>(data)->entries;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (i) out << ", ";
            out << entries[i].first << ": " << entries[i].second.display();
        }
        out << "}";
        return out.str();
    }
    case ValueType::Tuple: {
        out << "(";
        const auto& values = std::get<std::shared_ptr<TupleValue>>(data)->values;
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i) out << ", ";
            out << values[i].display();
        }
        out << ")";
        return out.str();
    }
    case ValueType::Object: {
        out << "{";
        const auto& object = *std::get<std::shared_ptr<ValueObject>>(data);
        bool first = true;
        for (const auto& [key, value] : object) {
            if (!first) {
                out << ", ";
            }
            first = false;
            out << key << ": " << value.display();
        }
        out << "}";
        return out.str();
    }
    case ValueType::Range: {
        const auto range = std::get<RangeValue>(data);
        if (range.integer) {
            return std::to_string(static_cast<std::int64_t>(range.start)) + " t " +
                   std::to_string(static_cast<std::int64_t>(range.end));
        }
        return Value::floating(range.start).display() + " t " + Value::floating(range.end).display();
    }
    case ValueType::LookingFor:
        return "lf(" + snake::typeName(std::get<LookingForValue>(data).target) + ")";
    case ValueType::Enum: {
        const auto& value = std::get<EnumValue>(data);
        return value.enumName + "." + value.member;
    }
    case ValueType::Function:
        return "<function " + std::get<FunctionValue>(data).name + ">";
    case ValueType::Error:
        return std::get<ErrorValue>(data).message;
    case ValueType::Native: {
        const auto& resource = std::get<std::shared_ptr<NativeResource>>(data);
        return resource ? "<" + resource->kind() + ">" : "<closed native resource>";
    }
    }
    return {};
}

std::string typeName(ValueType type) {
    switch (type) {
    case ValueType::None: return "void";
    case ValueType::Bool: return "bool";
    case ValueType::Int: return "int";
    case ValueType::Float: return "float";
    case ValueType::Str: return "str";
    case ValueType::List: return "list";
    case ValueType::Dict: return "dict";
    case ValueType::Tuple: return "tuple";
    case ValueType::Object: return "object";
    case ValueType::Range: return "range";
    case ValueType::LookingFor: return "lf";
    case ValueType::Enum: return "enum";
    case ValueType::Function: return "fn";
    case ValueType::Error: return "error";
    case ValueType::Native: return "native";
    }
    return "unknown";
}

ValueType typeFromName(const std::string& name) {
    if (name == "void" || name == "none") return ValueType::None;
    if (name == "bool") return ValueType::Bool;
    if (name == "int") return ValueType::Int;
    if (name == "float") return ValueType::Float;
    if (name == "str") return ValueType::Str;
    if (name == "list") return ValueType::List;
    if (name == "dict") return ValueType::Dict;
    if (name == "tuple") return ValueType::Tuple;
    if (name == "object" || name == "map") return ValueType::Object;
    if (name == "error") return ValueType::Error;
    if (name == "native") return ValueType::Native;
    return ValueType::None;
}

bool canAssign(ValueType existing, ValueType incoming) {
    return existing == incoming;
}

bool valuesEqual(const Value& left, const Value& right) {
    if (left.type != right.type) {
        return false;
    }
    switch (left.type) {
    case ValueType::None: return true;
    case ValueType::Bool: return std::get<bool>(left.data) == std::get<bool>(right.data);
    case ValueType::Int: return std::get<std::int64_t>(left.data) == std::get<std::int64_t>(right.data);
    case ValueType::Float: return std::fabs(std::get<double>(left.data) - std::get<double>(right.data)) < 0.000000001;
    case ValueType::Str: return std::get<std::string>(left.data) == std::get<std::string>(right.data);
    case ValueType::List:
        return std::get<std::shared_ptr<ValueList>>(left.data) == std::get<std::shared_ptr<ValueList>>(right.data);
    case ValueType::Dict:
        return std::get<std::shared_ptr<ValueDictionary>>(left.data) ==
               std::get<std::shared_ptr<ValueDictionary>>(right.data);
    case ValueType::Tuple: {
        const auto& l = std::get<std::shared_ptr<TupleValue>>(left.data)->values;
        const auto& r = std::get<std::shared_ptr<TupleValue>>(right.data)->values;
        if (l.size() != r.size()) return false;
        for (std::size_t i = 0; i < l.size(); ++i) {
            if (!valuesEqual(l[i], r[i])) return false;
        }
        return true;
    }
    case ValueType::Object:
        return std::get<std::shared_ptr<ValueObject>>(left.data) == std::get<std::shared_ptr<ValueObject>>(right.data);
    case ValueType::Range:
    case ValueType::LookingFor:
        return left.display() == right.display();
    case ValueType::Enum: {
        const auto& l = std::get<EnumValue>(left.data);
        const auto& r = std::get<EnumValue>(right.data);
        return l.enumName == r.enumName && l.member == r.member;
    }
    case ValueType::Function:
        return std::get<FunctionValue>(left.data).name == std::get<FunctionValue>(right.data).name;
    case ValueType::Error: {
        const auto& l = std::get<ErrorValue>(left.data);
        const auto& r = std::get<ErrorValue>(right.data);
        return l.category == r.category && l.message == r.message && l.file == r.file &&
               l.line == r.line && l.column == r.column;
    }
    case ValueType::Native:
        return std::get<std::shared_ptr<NativeResource>>(left.data) ==
               std::get<std::shared_ptr<NativeResource>>(right.data);
    }
    return false;
}

double numericAsDouble(const Value& value) {
    return value.type == ValueType::Int ? static_cast<double>(std::get<std::int64_t>(value.data)) : std::get<double>(value.data);
}

std::int64_t numericAsInt(const Value& value) {
    return value.type == ValueType::Int ? std::get<std::int64_t>(value.data) : static_cast<std::int64_t>(std::get<double>(value.data));
}

namespace {

bool referencesObject(const Value& value, const ValueObject* target, std::unordered_set<const void*>& visited) {
    if (value.type == ValueType::Object) {
        const auto& object = std::get<std::shared_ptr<ValueObject>>(value.data);
        if (object.get() == target) {
            return true;
        }
        if (!visited.insert(object.get()).second) {
            return false;
        }
        for (const auto& [key, field] : *object) {
            (void)key;
            if (referencesObject(field, target, visited)) {
                return true;
            }
        }
    } else if (value.type == ValueType::List) {
        const auto& list = std::get<std::shared_ptr<ValueList>>(value.data);
        if (!visited.insert(list.get()).second) {
            return false;
        }
        for (const auto& item : *list) {
            if (referencesObject(item, target, visited)) {
                return true;
            }
        }
    } else if (value.type == ValueType::Dict) {
        const auto& dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        if (!visited.insert(dictionary.get()).second) return false;
        for (const auto& [key, item] : dictionary->entries) {
            (void)key;
            if (referencesObject(item, target, visited)) return true;
        }
    } else if (value.type == ValueType::Tuple) {
        const auto& tuple = std::get<std::shared_ptr<TupleValue>>(value.data);
        if (!visited.insert(tuple.get()).second) return false;
        for (const auto& item : tuple->values) {
            if (referencesObject(item, target, visited)) return true;
        }
    }
    return false;
}

} // namespace

bool valueReferencesObject(const Value& value, const ValueObject* target) {
    std::unordered_set<const void*> visited;
    return referencesObject(value, target, visited);
}

namespace {

bool referencesDictionary(const Value& value, const ValueDictionary* target,
                          std::unordered_set<const void*>& visited) {
    if (value.type == ValueType::Dict) {
        const auto& dictionary = std::get<std::shared_ptr<ValueDictionary>>(value.data);
        if (dictionary.get() == target) return true;
        if (!visited.insert(dictionary.get()).second) return false;
        for (const auto& [key, item] : dictionary->entries) {
            (void)key;
            if (referencesDictionary(item, target, visited)) return true;
        }
    } else if (value.type == ValueType::List) {
        const auto& list = std::get<std::shared_ptr<ValueList>>(value.data);
        if (!visited.insert(list.get()).second) return false;
        for (const auto& item : *list) {
            if (referencesDictionary(item, target, visited)) return true;
        }
    } else if (value.type == ValueType::Object) {
        const auto& object = std::get<std::shared_ptr<ValueObject>>(value.data);
        if (!visited.insert(object.get()).second) return false;
        for (const auto& [key, item] : *object) {
            (void)key;
            if (referencesDictionary(item, target, visited)) return true;
        }
    } else if (value.type == ValueType::Tuple) {
        const auto& tuple = std::get<std::shared_ptr<TupleValue>>(value.data);
        if (!visited.insert(tuple.get()).second) return false;
        for (const auto& item : tuple->values) {
            if (referencesDictionary(item, target, visited)) return true;
        }
    }
    return false;
}

} // namespace

bool valueReferencesDictionary(const Value& value, const ValueDictionary* target) {
    std::unordered_set<const void*> visited;
    return referencesDictionary(value, target, visited);
}

} // namespace snake
