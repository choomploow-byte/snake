#include "runtime/Environment.h"

#include <algorithm>

namespace snake {

Environment::Environment() {
    scopes_.push_back({});
}

void Environment::pushScope() {
    scopes_.push_back({});
}

void Environment::popScope() {
    if (scopes_.size() > 1) {
        scopes_.pop_back();
    }
}

bool Environment::define(const std::string& name, Value value, SourceLocation location, bool isConstant) {
    auto& scope = scopes_.back();
    if (scope.contains(name)) {
        return false;
    }
    const ValueType declaredType = value.type;
    scope.emplace(name, Variable{std::move(value), declaredType, std::move(location), isConstant});
    return true;
}

bool Environment::assign(const std::string& name, Value value) {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        auto it = scope->find(name);
        if (it != scope->end()) {
            it->second.value = std::move(value);
            return true;
        }
    }
    return false;
}

Variable* Environment::find(const std::string& name) {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        auto it = scope->find(name);
        if (it != scope->end()) {
            return &it->second;
        }
    }
    return nullptr;
}

const Variable* Environment::find(const std::string& name) const {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        auto it = scope->find(name);
        if (it != scope->end()) {
            return &it->second;
        }
    }
    return nullptr;
}

std::vector<std::string> Environment::visibleNames() const {
    std::vector<std::string> names;
    for (const auto& scope : scopes_) {
        for (const auto& [name, variable] : scope) {
            (void)variable;
            if (std::find(names.begin(), names.end(), name) == names.end()) {
                names.push_back(name);
            }
        }
    }
    return names;
}

ScopeGuard::ScopeGuard(Environment& environment) : environment_(environment) {
    environment_.pushScope();
}

ScopeGuard::~ScopeGuard() {
    environment_.popScope();
}

} // namespace snake
