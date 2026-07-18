#pragma once

#include "diagnostics/SourceLocation.h"
#include "runtime/Value.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace snake {

struct Expr {
    explicit Expr(SourceLocation loc) : location(std::move(loc)) {}
    virtual ~Expr() = default;
    SourceLocation location;
};

using ExprPtr = std::unique_ptr<Expr>;

struct LiteralExpr final : Expr {
    LiteralExpr(SourceLocation loc, Value literalValue) : Expr(std::move(loc)), value(std::move(literalValue)) {}
    Value value;
};

struct NameExpr final : Expr {
    NameExpr(SourceLocation loc, std::string nameText) : Expr(std::move(loc)), name(std::move(nameText)) {}
    std::string name;
};

enum class UnaryOp {
    Negate,
    Not
};

struct UnaryExpr final : Expr {
    UnaryExpr(SourceLocation loc, UnaryOp operation, ExprPtr rightExpr)
        : Expr(std::move(loc)), op(operation), right(std::move(rightExpr)) {}
    UnaryOp op;
    ExprPtr right;
};

enum class BinaryOp {
    Add,
    Subtract,
    Multiply,
    Divide,
    Modulo,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    And,
    Or,
    Concat,
    Through
};

struct BinaryExpr final : Expr {
    BinaryExpr(SourceLocation loc, ExprPtr leftExpr, BinaryOp operation, ExprPtr rightExpr)
        : Expr(std::move(loc)), left(std::move(leftExpr)), op(operation), right(std::move(rightExpr)) {}
    ExprPtr left;
    BinaryOp op;
    ExprPtr right;
};

struct MemberExpr final : Expr {
    MemberExpr(SourceLocation loc, ExprPtr objectExpr, std::string memberName)
        : Expr(std::move(loc)), object(std::move(objectExpr)), member(std::move(memberName)) {}
    ExprPtr object;
    std::string member;
};

struct CallExpr final : Expr {
    CallExpr(SourceLocation loc, ExprPtr calleeExpr, std::vector<ExprPtr> callArgs)
        : Expr(std::move(loc)), callee(std::move(calleeExpr)), args(std::move(callArgs)) {}
    ExprPtr callee;
    std::vector<ExprPtr> args;
};

struct NamedArgumentExpr final : Expr {
    NamedArgumentExpr(SourceLocation loc, std::string argumentName, ExprPtr argumentValue)
        : Expr(std::move(loc)), name(std::move(argumentName)), value(std::move(argumentValue)) {}
    std::string name;
    ExprPtr value;
};

struct ListExpr final : Expr {
    ListExpr(SourceLocation loc, std::vector<ExprPtr> items) : Expr(std::move(loc)), elements(std::move(items)) {}
    std::vector<ExprPtr> elements;
};

struct ObjectField {
    std::string key;
    ExprPtr value;
    SourceLocation location;
};

struct ObjectExpr final : Expr {
    ObjectExpr(SourceLocation loc, std::vector<ObjectField> objectFields)
        : Expr(std::move(loc)), fields(std::move(objectFields)) {}
    std::vector<ObjectField> fields;
};

} // namespace snake
