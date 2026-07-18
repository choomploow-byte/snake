#pragma once

#include "diagnostics/SourceLocation.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace snake {

class Interpreter;
struct NativeResource;

enum class ValueType {
    None,
    Bool,
    Int,
    Float,
    Str,
    List,
    Dict,
    Tuple,
    Object,
    Range,
    LookingFor,
    Enum,
    Function,
    Error,
    Native
};

struct RangeValue {
    double start = 0.0;
    double end = 0.0;
    bool integer = true;
};

struct LookingForValue {
    ValueType target = ValueType::None;
};

struct EnumValue {
    std::string enumName;
    std::string member;
};

struct FunctionValue {
    std::string name;
};

struct ErrorValue {
    std::string message;
    std::string category;
    std::string file;
    std::int64_t line = 1;
    std::int64_t column = 1;
};

struct Value;
using ValueList = std::vector<Value>;
using ValueObject = std::map<std::string, Value>;
struct ValueDictionary;
struct TupleValue;

struct Value {
    using Storage = std::variant<std::monostate, bool, std::int64_t, double, std::string,
                                 std::shared_ptr<ValueList>, std::shared_ptr<ValueDictionary>,
                                 std::shared_ptr<TupleValue>, std::shared_ptr<ValueObject>,
                                 RangeValue, LookingForValue, EnumValue, FunctionValue, ErrorValue,
                                 std::shared_ptr<NativeResource>>;

    ValueType type = ValueType::None;
    Storage data;

    static Value none();
    static Value boolean(bool value);
    static Value integer(std::int64_t value);
    static Value floating(double value);
    static Value string(std::string value);
    static Value list(ValueList values);
    static Value dictionary();
    static Value tuple(ValueList values);
    static Value object(ValueObject values);
    static Value range(std::int64_t start, std::int64_t end);
    static Value numericRange(double start, double end, bool integer);
    static Value lookingFor(ValueType target);
    static Value enumeration(std::string enumName, std::string member);
    static Value function(std::string name);
    static Value error(std::string message, std::string category, std::string file,
                       std::int64_t line, std::int64_t column);
    static Value native(std::shared_ptr<NativeResource> resource);

    bool isNumeric() const;
    bool isTruthy() const;
    std::string typeName() const;
    std::string display() const;
};

using NamedValues = std::unordered_map<std::string, Value>;

struct NativeResource {
    virtual ~NativeResource() = default;
    virtual std::string kind() const = 0;
    virtual Value invoke(Interpreter& interpreter, std::string_view method,
                         const std::vector<Value>& args, const NamedValues& named,
                         const SourceLocation& location) = 0;
    virtual std::optional<Value> property(std::string_view name,
                                          const SourceLocation& location) const;
    virtual void close() noexcept {}
};

struct ValueDictionary {
    std::vector<std::pair<std::string, Value>> entries;
};

struct TupleValue {
    ValueList values;
};

std::string typeName(ValueType type);
ValueType typeFromName(const std::string& name);
bool canAssign(ValueType existing, ValueType incoming);
bool valuesEqual(const Value& left, const Value& right);
double numericAsDouble(const Value& value);
std::int64_t numericAsInt(const Value& value);
bool valueReferencesObject(const Value& value, const ValueObject* target);
bool valueReferencesDictionary(const Value& value, const ValueDictionary* target);

} // namespace snake
