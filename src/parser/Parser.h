#pragma once

#include "ast/Stmt.h"
#include "lexer/Token.h"

#include <string>
#include <vector>

namespace snake {

class Parser {
public:
    Parser(std::vector<Token> tokens, std::string source);
    Program parse();

private:
    const Token& peek() const;
    const Token& previous() const;
    const Token& advance();
    bool isAtEnd() const;
    bool check(TokenKind kind) const;
    bool checkNext(TokenKind kind) const;
    bool match(TokenKind kind);
    bool matchAny(std::initializer_list<TokenKind> kinds);
    const Token& consume(TokenKind kind, const std::string& message);
    void consumeStatementEnd();
    void skipNewlines();

    StmtPtr declaration();
    StmtPtr statement();
    StmtPtr functionDeclaration();
    StmtPtr enumDeclaration();
    StmtPtr ifStatement();
    StmtPtr whileStatement();
    StmtPtr forStatement();
    StmtPtr tryCatchStatement();
    StmtPtr returnStatement();
    Block block();
    void consumeThenColon();

    ExprPtr expression();
    ExprPtr orExpr();
    ExprPtr andExpr();
    ExprPtr equality();
    ExprPtr comparison();
    ExprPtr through();
    ExprPtr concat();
    ExprPtr term();
    ExprPtr factor();
    ExprPtr unary();
    ExprPtr postfix();
    ExprPtr primary();

    BinaryOp binaryOpFromToken(TokenKind kind, const SourceLocation& location) const;
    AssignmentOp assignmentOpFromToken(TokenKind kind, const SourceLocation& location) const;
    bool isAssignmentOperator(TokenKind kind) const;
    bool isAssignable(const Expr& expr) const;

    std::vector<Token> tokens_;
    std::string source_;
    std::size_t current_ = 0;
};

std::string pathFromExpr(const Expr& expr);

} // namespace snake
