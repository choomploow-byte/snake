#pragma once

#include "ast/Expr.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace snake {

struct Stmt {
    explicit Stmt(SourceLocation loc) : location(std::move(loc)) {}
    virtual ~Stmt() = default;
    SourceLocation location;
};

using StmtPtr = std::unique_ptr<Stmt>;

struct ExprStmt final : Stmt {
    ExprStmt(SourceLocation loc, ExprPtr expression) : Stmt(std::move(loc)), expr(std::move(expression)) {}
    ExprPtr expr;
};

enum class AssignmentOp {
    Assign,
    Add,
    Subtract,
    Multiply,
    Divide,
    Modulo
};

struct AssignStmt final : Stmt {
    AssignStmt(SourceLocation loc, ExprPtr targetExpr, AssignmentOp operation, ExprPtr valueExpr,
               bool constantBinding = false)
        : Stmt(std::move(loc)), target(std::move(targetExpr)), op(operation), value(std::move(valueExpr)),
          isConstant(constantBinding) {}
    ExprPtr target;
    AssignmentOp op = AssignmentOp::Assign;
    ExprPtr value;
    bool isConstant = false;
};

struct DestructureTarget {
    std::string name;
    SourceLocation location;
};

struct DestructureStmt final : Stmt {
    DestructureStmt(SourceLocation loc, std::vector<DestructureTarget> targetNames, ExprPtr valueExpr)
        : Stmt(std::move(loc)), targets(std::move(targetNames)), value(std::move(valueExpr)) {}
    std::vector<DestructureTarget> targets;
    ExprPtr value;
};

struct Block {
    std::vector<StmtPtr> statements;
};

struct IfBranch {
    ExprPtr condition;
    Block body;
    SourceLocation location;
};

struct IfStmt final : Stmt {
    explicit IfStmt(SourceLocation loc) : Stmt(std::move(loc)) {}
    std::vector<IfBranch> branches;
    std::optional<Block> elseBody;
};

struct WhileStmt final : Stmt {
    WhileStmt(SourceLocation loc, ExprPtr conditionExpr, Block loopBody)
        : Stmt(std::move(loc)), condition(std::move(conditionExpr)), body(std::move(loopBody)) {}
    ExprPtr condition;
    Block body;
};

struct ForStmt final : Stmt {
    ForStmt(SourceLocation loc, std::string variableName, ExprPtr iterableExpr, Block loopBody)
        : Stmt(std::move(loc)), variable(std::move(variableName)), iterable(std::move(iterableExpr)),
          body(std::move(loopBody)) {}
    std::string variable;
    ExprPtr iterable;
    Block body;
};

struct TryCatchStmt final : Stmt {
    TryCatchStmt(SourceLocation loc, Block protectedBody, std::string errorName, SourceLocation errorLoc,
                 Block handlerBody)
        : Stmt(std::move(loc)), tryBody(std::move(protectedBody)), catchName(std::move(errorName)),
          catchLocation(std::move(errorLoc)), catchBody(std::move(handlerBody)) {}
    Block tryBody;
    std::string catchName;
    SourceLocation catchLocation;
    Block catchBody;
};

struct BreakStmt final : Stmt {
    explicit BreakStmt(SourceLocation loc) : Stmt(std::move(loc)) {}
};

struct ContinueStmt final : Stmt {
    explicit ContinueStmt(SourceLocation loc) : Stmt(std::move(loc)) {}
};

struct FunctionParam {
    std::string name;
    std::string typeName;
    SourceLocation location;
};

struct FunctionStmt final : Stmt {
    FunctionStmt(SourceLocation loc, std::string functionName, std::vector<FunctionParam> functionParams,
                 std::string resultType, Block functionBody)
        : Stmt(std::move(loc)), name(std::move(functionName)), params(std::move(functionParams)),
          returnType(std::move(resultType)), body(std::move(functionBody)) {}
    std::string name;
    std::vector<FunctionParam> params;
    std::string returnType;
    Block body;
};

struct EnumStmt final : Stmt {
    EnumStmt(SourceLocation loc, std::string enumName, std::vector<std::string> enumMembers,
             std::vector<SourceLocation> memberLocations)
        : Stmt(std::move(loc)), name(std::move(enumName)), members(std::move(enumMembers)),
          locations(std::move(memberLocations)) {}
    std::string name;
    std::vector<std::string> members;
    std::vector<SourceLocation> locations;
};

struct ReturnStmt final : Stmt {
    ReturnStmt(SourceLocation loc, ExprPtr returnValue) : Stmt(std::move(loc)), value(std::move(returnValue)) {}
    ExprPtr value;
};

struct Program {
    std::vector<StmtPtr> statements;
};

} // namespace snake
