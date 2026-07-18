#pragma once

#include "ast/Stmt.h"
#include "diagnostics/Error.h"
#include "runtime/Value.h"

#include <string>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace snake {

struct ObjectShape;

struct SemanticBinding {
    ValueType type = ValueType::None;
    bool isConstant = false;
    std::shared_ptr<ObjectShape> objectShape;
    std::string nominalType;
};

struct ObjectShape {
    std::unordered_map<std::string, SemanticBinding> properties;
};

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(bool headless = false, bool allowHeadlessAudio = false)
        : headless_(headless), allowHeadlessAudio_(allowHeadlessAudio) {}
    void analyze(const Program& program);
    std::vector<SnakeError> analyzeAll(const Program& program);

private:
    void reset(const Program& program, std::vector<SnakeError>* errors);
    void push();
    void pop();
    void declare(const std::string& name, SemanticBinding binding, const SourceLocation& location);
    ValueType lookup(const std::string& name, const SourceLocation& location) const;
    SemanticBinding* lookupBinding(const std::string& name);
    const SemanticBinding* lookupBinding(const std::string& name) const;
    std::vector<std::string> visibleNames() const;

    void analyzeStmt(const Stmt& stmt, bool insideLoop, const std::string& currentReturnType);
    void analyzeBlock(const Block& block, bool insideLoop, const std::string& currentReturnType);
    void analyzeAssignment(const AssignStmt& stmt);
    void analyzeDestructure(const DestructureStmt& stmt);
    ValueType infer(const Expr& expr, bool allowConcat);
    ValueType inferCall(const CallExpr& expr, bool allowConcat);
    ValueType inferDictionaryCall(const MemberExpr& member, const CallExpr& expr);
    ValueType inferBinary(const BinaryExpr& expr, bool allowConcat);
    ValueType typeForBuiltinCall(const std::string& path, const CallExpr& expr);
    ValueType compoundType(AssignmentOp op, ValueType left, ValueType right, const SourceLocation& location);
    ValueType declaredType(const std::string& name) const;
    std::string enumTypeFromExpr(const Expr& expr) const;
    std::shared_ptr<ObjectShape> shapeFromExpr(const Expr& expr);
    SemanticBinding* propertyBinding(const MemberExpr& member, bool requireExisting);
    const SemanticBinding* propertyBinding(const MemberExpr& member) const;
    bool isKnownNamespace(const std::string& name) const;
    bool isConstructor(const std::string& name) const;
    bool isTypeName(const std::string& name) const;
    std::optional<std::size_t> tupleArity(const Expr& expr,
                                         std::unordered_set<std::string>& visiting) const;
    void collectTupleReturnArities(const Block& block, std::vector<std::size_t>& arities,
                                   bool& unknown, std::unordered_set<std::string>& visiting) const;

    std::vector<std::unordered_map<std::string, SemanticBinding>> scopes_;
    std::unordered_map<std::string, const FunctionStmt*> functions_;
    std::unordered_map<std::string, std::unordered_set<std::string>> enums_;
    std::unordered_map<std::string, SourceLocation> globalConstants_;
    std::unordered_set<std::string> taskOnlyFunctions_;
    std::string currentFunction_;
    bool headless_ = false;
    bool allowHeadlessAudio_ = false;
};

} // namespace snake
