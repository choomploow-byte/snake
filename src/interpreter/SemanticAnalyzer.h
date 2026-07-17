#pragma once

#include "ast/Stmt.h"
#include "runtime/Value.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

class SemanticAnalyzer {
public:
    void analyze(const Program& program);

private:
    void push();
    void pop();
    void declare(const std::string& name, ValueType type, const SourceLocation& location);
    ValueType lookup(const std::string& name, const SourceLocation& location) const;
    std::vector<std::string> visibleNames() const;

    void analyzeStmt(const Stmt& stmt, bool insideLoop, const std::string& currentReturnType);
    void analyzeBlock(const Block& block, bool insideLoop, const std::string& currentReturnType);
    ValueType infer(const Expr& expr, bool allowConcat);
    ValueType inferCall(const CallExpr& expr, bool allowConcat);
    ValueType inferBinary(const BinaryExpr& expr, bool allowConcat);
    ValueType typeForBuiltinCall(const std::string& path, const CallExpr& expr);
    bool isKnownNamespace(const std::string& name) const;
    bool isConstructor(const std::string& name) const;
    bool isTypeName(const std::string& name) const;

    std::vector<std::unordered_map<std::string, ValueType>> scopes_;
    std::unordered_map<std::string, const FunctionStmt*> functions_;
};

} // namespace snake
