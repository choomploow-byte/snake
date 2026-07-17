#include "runtime/Value.h"

#include <cmath>
#include <iomanip>
#include <sstream>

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

Value Value::object(ValueObject values) {
    return Value{ValueType::Object, std::make_shared<ValueObject>(std::move(values))};
}

Value Value::range(std::int64_t start, std::int64_t end) {
    return Value{ValueType::Range, RangeValue{start, end}};
}

Value Value::lookingFor(ValueType target) {
    return Value{ValueType::LookingFor, LookingForValue{target}};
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
    case ValueType::Object: return !std::get<std::shared_ptr<ValueObject>>(data)->empty();
    case ValueType::Range: return true;
    case ValueType::LookingFor: return true;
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
        return std::to_string(range.start) + " t " + std::to_string(range.end);
    }
    case ValueType::LookingFor:
        return "lf(" + snake::typeName(std::get<LookingForValue>(data).target) + ")";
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
    case ValueType::Object: return "object";
    case ValueType::Range: return "range";
    case ValueType::LookingFor: return "lf";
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
    if (name == "object" || name == "map") return ValueType::Object;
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
    case ValueType::Object:
    case ValueType::Range:
    case ValueType::LookingFor:
        return left.display() == right.display();
    }
    return false;
}

double numericAsDouble(const Value& value) {
    return value.type == ValueType::Int ? static_cast<double>(std::get<std::int64_t>(value.data)) : std::get<double>(value.data);
}

std::int64_t numericAsInt(const Value& value) {
    return value.type == ValueType::Int ? std::get<std::int64_t>(value.data) : static_cast<std::int64_t>(std::get<double>(value.data));
}

} // namespace snake
