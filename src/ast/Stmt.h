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

struct AssignStmt final : Stmt {
    AssignStmt(SourceLocation loc, std::string targetName, ExprPtr valueExpr)
        : Stmt(std::move(loc)), name(std::move(targetName)), value(std::move(valueExpr)) {}
    std::string name;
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

struct ReturnStmt final : Stmt {
    ReturnStmt(SourceLocation loc, ExprPtr returnValue) : Stmt(std::move(loc)), value(std::move(returnValue)) {}
    ExprPtr value;
};

struct Program {
    std::vector<StmtPtr> statements;
};

} // namespace snake
