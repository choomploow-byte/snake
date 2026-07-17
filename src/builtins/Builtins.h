#pragma once

#include "diagnostics/SourceLocation.h"
#include "runtime/Value.h"

#include <functional>
#include <iosfwd>
#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

class Interpreter;

using BuiltinFunction = std::function<Value(Interpreter&, const std::vector<Value>&, const SourceLocation&)>;

class BuiltinRegistry {
public:
    BuiltinRegistry();

    bool has(const std::string& path) const;
    Value call(const std::string& path, Interpreter& interpreter, const std::vector<Value>& args, const SourceLocation& location) const;
    std::vector<std::string> names() const;
    Value getConstant(const std::string& path, const SourceLocation& location) const;
    bool hasConstant(const std::string& path) const;

private:
    void registerFunction(std::string path, BuiltinFunction function);
    void registerConstant(std::string path, Value value);

    std::unordered_map<std::string, BuiltinFunction> functions_;
    std::unordered_map<std::string, Value> constants_;
};

const Value& requireArg(const std::vector<Value>& args, std::size_t index, const SourceLocation& location, const std::string& functionName);
void requireArity(const std::vector<Value>& args, std::size_t count, const SourceLocation& location, const std::string& functionName);
void requireArityRange(const std::vector<Value>& args, std::size_t min, std::size_t max, const SourceLocation& location, const std::string& functionName);
std::string requireString(const Value& value, const SourceLocation& location, const std::string& context);
std::int64_t requireInt(const Value& value, const SourceLocation& location, const std::string& context);
double requireNumber(const Value& value, const SourceLocation& location, const std::string& context);
bool requireBool(const Value& value, const SourceLocation& location, const std::string& context);

} // namespace snake
