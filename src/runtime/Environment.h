#pragma once

#include "diagnostics/SourceLocation.h"
#include "runtime/Value.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

struct Variable {
    Value value;
    ValueType declaredType = ValueType::None;
    SourceLocation definedAt;
    bool isConstant = false;
};

class Environment {
public:
    Environment();

    void pushScope();
    void popScope();
    bool define(const std::string& name, Value value, SourceLocation location, bool isConstant = false);
    bool assign(const std::string& name, Value value);
    Variable* find(const std::string& name);
    const Variable* find(const std::string& name) const;
    std::vector<std::string> visibleNames() const;
    std::vector<std::unordered_map<std::string, Variable>> debugScopes() const { return scopes_; }

private:
    std::vector<std::unordered_map<std::string, Variable>> scopes_;
};

class ScopeGuard {
public:
    explicit ScopeGuard(Environment& environment);
    ~ScopeGuard();
    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;

private:
    Environment& environment_;
};

} // namespace snake
