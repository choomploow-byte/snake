#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace snake {

enum class ValueType {
    None,
    Bool,
    Int,
    Float,
    Str,
    List,
    Object,
    Range,
    LookingFor
};

struct RangeValue {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

struct LookingForValue {
    ValueType target = ValueType::None;
};

struct Value;
using ValueList = std::vector<Value>;
using ValueObject = std::map<std::string, Value>;

struct Value {
    using Storage = std::variant<std::monostate, bool, std::int64_t, double, std::string,
                                 std::shared_ptr<ValueList>, std::shared_ptr<ValueObject>,
                                 RangeValue, LookingForValue>;

    ValueType type = ValueType::None;
    Storage data;

    static Value none();
    static Value boolean(bool value);
    static Value integer(std::int64_t value);
    static Value floating(double value);
    static Value string(std::string value);
    static Value list(ValueList values);
    static Value object(ValueObject values);
    static Value range(std::int64_t start, std::int64_t end);
    static Value lookingFor(ValueType target);

    bool isNumeric() const;
    bool isTruthy() const;
    std::string typeName() const;
    std::string display() const;
};

std::string typeName(ValueType type);
ValueType typeFromName(const std::string& name);
bool canAssign(ValueType existing, ValueType incoming);
bool valuesEqual(const Value& left, const Value& right);
double numericAsDouble(const Value& value);
std::int64_t numericAsInt(const Value& value);

} // namespace snake
