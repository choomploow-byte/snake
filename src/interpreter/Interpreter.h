#pragma once

#include "ast/Stmt.h"
#include "builtins/Builtins.h"
#include "runtime/Environment.h"

#include <iosfwd>
#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

class Interpreter {
public:
    Interpreter(std::istream& input, std::ostream& output, std::ostream& errorOutput);

    void execute(const Program& program, const std::string& source);
    Value evaluate(const Expr& expr);

    std::istream& input() { return input_; }
    std::ostream& output() { return output_; }
    std::ostream& errors() { return errorOutput_; }

    Value callUserFunction(const std::string& name, const std::vector<Value>& args, const SourceLocation& location);
    std::vector<std::string> knownNames() const;
    bool interrupted() const;

private:
    void executeStmt(const Stmt& stmt);
    void executeBlock(const Block& block);
    void executeBlockInNewScope(const Block& block);
    void executeAssign(const AssignStmt& stmt);
    void executeIf(const IfStmt& stmt);
    void executeWhile(const WhileStmt& stmt);
    void executeFunctionDeclaration(const FunctionStmt& stmt);
    void checkInterrupted(const SourceLocation& location) const;

    Value evaluateUnary(const UnaryExpr& expr);
    Value evaluateBinary(const BinaryExpr& expr);
    Value evaluateCall(const CallExpr& expr);
    Value evaluateMember(const MemberExpr& expr);
    Value constructValue(const std::string& typeName, const std::vector<Value>& args, const SourceLocation& location);
    Value evaluateLookingFor(const CallExpr& expr);
    Value evaluateCombine(const CallExpr& expr);
    std::string callablePath(const Expr& expr) const;
    void ensureType(ValueType expected, const Value& actual, const SourceLocation& location, const std::string& context) const;

    std::istream& input_;
    std::ostream& output_;
    std::ostream& errorOutput_;
    Environment environment_;
    BuiltinRegistry builtins_;
    std::unordered_map<std::string, const FunctionStmt*> functions_;
    std::vector<std::string> callStack_;
    std::string source_;
    int callDepth_ = 0;
    int maxCallDepth_ = 256;
    bool allowConcat_ = false;
};

} // namespace snake
