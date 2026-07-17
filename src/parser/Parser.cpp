#include "parser/Parser.h"

#include "diagnostics/Error.h"

#include <charconv>

namespace snake {

Parser::Parser(std::vector<Token> tokens, std::string source)
    : tokens_(std::move(tokens)), source_(std::move(source)) {}

Program Parser::parse() {
    Program program;
    skipNewlines();
    while (!isAtEnd()) {
        program.statements.push_back(declaration());
        skipNewlines();
    }
    return program;
}

const Token& Parser::peek() const {
    return tokens_[current_];
}

const Token& Parser::previous() const {
    return tokens_[current_ - 1];
}

const Token& Parser::advance() {
    if (!isAtEnd()) {
        ++current_;
    }
    return previous();
}

bool Parser::isAtEnd() const {
    return peek().kind == TokenKind::EndOfFile;
}

bool Parser::check(TokenKind kind) const {
    return !isAtEnd() && peek().kind == kind;
}

bool Parser::checkNext(TokenKind kind) const {
    return current_ + 1 < tokens_.size() && tokens_[current_ + 1].kind == kind;
}

bool Parser::match(TokenKind kind) {
    if (!check(kind)) {
        return false;
    }
    advance();
    return true;
}

bool Parser::matchAny(std::initializer_list<TokenKind> kinds) {
    for (TokenKind kind : kinds) {
        if (match(kind)) {
            return true;
        }
    }
    return false;
}

const Token& Parser::consume(TokenKind kind, const std::string& message) {
    if (check(kind)) {
        return advance();
    }
    throw SnakeError(ErrorKind::Syntax, peek().location, message + " Found " + tokenKindName(peek().kind) + ".");
}

void Parser::consumeStatementEnd() {
    if (match(TokenKind::Newline) || check(TokenKind::Dedent) || check(TokenKind::EndOfFile)) {
        return;
    }
    throw SnakeError(ErrorKind::Syntax, peek().location, "Expected the end of the statement.");
}

void Parser::skipNewlines() {
    while (match(TokenKind::Newline)) {
    }
}

StmtPtr Parser::declaration() {
    if (check(TokenKind::KeywordFn)) {
        return functionDeclaration();
    }
    return statement();
}

StmtPtr Parser::statement() {
    if (check(TokenKind::KeywordIf)) {
        return ifStatement();
    }
    if (check(TokenKind::KeywordWhile)) {
        return whileStatement();
    }
    if (match(TokenKind::KeywordBreak)) {
        auto stmt = std::make_unique<BreakStmt>(previous().location);
        consumeStatementEnd();
        return stmt;
    }
    if (match(TokenKind::KeywordContinue)) {
        auto stmt = std::make_unique<ContinueStmt>(previous().location);
        consumeStatementEnd();
        return stmt;
    }
    if (check(TokenKind::KeywordReturn)) {
        return returnStatement();
    }

    if (check(TokenKind::Identifier) && checkNext(TokenKind::Equal)) {
        const Token name = advance();
        advance();
        auto value = expression();
        auto stmt = std::make_unique<AssignStmt>(name.location, name.lexeme, std::move(value));
        consumeStatementEnd();
        return stmt;
    }

    auto expr = expression();
    auto stmt = std::make_unique<ExprStmt>(expr->location, std::move(expr));
    consumeStatementEnd();
    return stmt;
}

StmtPtr Parser::functionDeclaration() {
    const Token fnToken = consume(TokenKind::KeywordFn, "Expected 'fn'.");
    const Token name = consume(TokenKind::Identifier, "Expected a function name after 'fn'.");
    consume(TokenKind::LeftParen, "Expected '(' after function name.");

    std::vector<FunctionParam> params;
    if (!check(TokenKind::RightParen)) {
        do {
            const Token paramName = consume(TokenKind::Identifier, "Expected a parameter name.");
            consume(TokenKind::Colon, "Expected ':' after parameter name.");
            const Token typeName = consume(TokenKind::Identifier, "Expected an explicit parameter type.");
            params.push_back(FunctionParam{paramName.lexeme, typeName.lexeme, paramName.location});
        } while (match(TokenKind::Comma));
    }
    consume(TokenKind::RightParen, "Expected ')' after function parameters.");
    consume(TokenKind::Arrow, "Expected '->' and an explicit return type.");
    const Token returnType = consume(TokenKind::Identifier, "Expected a return type after '->'.");
    consumeThenColon();
    Block body = block();
    return std::make_unique<FunctionStmt>(fnToken.location, name.lexeme, std::move(params), returnType.lexeme, std::move(body));
}

StmtPtr Parser::ifStatement() {
    const Token ifToken = consume(TokenKind::KeywordIf, "Expected 'if'.");
    auto stmt = std::make_unique<IfStmt>(ifToken.location);
    auto condition = expression();
    consumeThenColon();
    stmt->branches.push_back(IfBranch{std::move(condition), block(), ifToken.location});

    while (match(TokenKind::KeywordElse)) {
        const Token elseToken = previous();
        if (match(TokenKind::KeywordIf)) {
            auto elseIfCondition = expression();
            consumeThenColon();
            stmt->branches.push_back(IfBranch{std::move(elseIfCondition), block(), elseToken.location});
        } else {
            consume(TokenKind::Colon, "Expected ':' after 'else'.");
            stmt->elseBody = block();
            break;
        }
    }
    return stmt;
}

StmtPtr Parser::whileStatement() {
    const Token whileToken = consume(TokenKind::KeywordWhile, "Expected 'while'.");
    auto condition = expression();
    consumeThenColon();
    return std::make_unique<WhileStmt>(whileToken.location, std::move(condition), block());
}

StmtPtr Parser::returnStatement() {
    const Token returnToken = consume(TokenKind::KeywordReturn, "Expected 'return'.");
    if (check(TokenKind::Newline) || check(TokenKind::Dedent) || check(TokenKind::EndOfFile)) {
        consumeStatementEnd();
        return std::make_unique<ReturnStmt>(returnToken.location, nullptr);
    }
    auto value = expression();
    auto stmt = std::make_unique<ReturnStmt>(returnToken.location, std::move(value));
    consumeStatementEnd();
    return stmt;
}

Block Parser::block() {
    consume(TokenKind::Newline, "Expected a new line before an indented block.");
    consume(TokenKind::Indent, "Expected an indented block. Use four spaces.");
    Block body;
    skipNewlines();
    while (!check(TokenKind::Dedent) && !check(TokenKind::EndOfFile)) {
        body.statements.push_back(declaration());
        skipNewlines();
    }
    consume(TokenKind::Dedent, "Expected the block to end with a matching dedent.");
    return body;
}

void Parser::consumeThenColon() {
    consume(TokenKind::KeywordThen, "Expected 'then'.");
    consume(TokenKind::Colon, "Expected ':' after 'then'.");
}

ExprPtr Parser::expression() {
    return orExpr();
}

ExprPtr Parser::orExpr() {
    auto expr = andExpr();
    while (match(TokenKind::KeywordOr)) {
        const Token op = previous();
        auto right = andExpr();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), BinaryOp::Or, std::move(right));
    }
    return expr;
}

ExprPtr Parser::andExpr() {
    auto expr = equality();
    while (match(TokenKind::KeywordAnd)) {
        const Token op = previous();
        auto right = equality();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), BinaryOp::And, std::move(right));
    }
    return expr;
}

ExprPtr Parser::equality() {
    auto expr = comparison();
    while (matchAny({TokenKind::EqualEqual, TokenKind::BangEqual})) {
        const Token op = previous();
        auto right = comparison();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), binaryOpFromToken(op.kind, op.location), std::move(right));
    }
    return expr;
}

ExprPtr Parser::comparison() {
    auto expr = through();
    while (matchAny({TokenKind::Less, TokenKind::LessEqual, TokenKind::Greater, TokenKind::GreaterEqual})) {
        const Token op = previous();
        auto right = through();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), binaryOpFromToken(op.kind, op.location), std::move(right));
    }
    return expr;
}

ExprPtr Parser::through() {
    auto expr = concat();
    while (match(TokenKind::KeywordThrough)) {
        const Token op = previous();
        auto right = concat();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), BinaryOp::Through, std::move(right));
    }
    return expr;
}

ExprPtr Parser::concat() {
    auto expr = term();
    while (match(TokenKind::PlusPlus)) {
        const Token op = previous();
        auto right = term();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), BinaryOp::Concat, std::move(right));
    }
    return expr;
}

ExprPtr Parser::term() {
    auto expr = factor();
    while (matchAny({TokenKind::Plus, TokenKind::Minus})) {
        const Token op = previous();
        auto right = factor();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), binaryOpFromToken(op.kind, op.location), std::move(right));
    }
    return expr;
}

ExprPtr Parser::factor() {
    auto expr = unary();
    while (matchAny({TokenKind::Star, TokenKind::Slash, TokenKind::Percent})) {
        const Token op = previous();
        auto right = unary();
        expr = std::make_unique<BinaryExpr>(op.location, std::move(expr), binaryOpFromToken(op.kind, op.location), std::move(right));
    }
    return expr;
}

ExprPtr Parser::unary() {
    if (match(TokenKind::Minus)) {
        const Token op = previous();
        return std::make_unique<UnaryExpr>(op.location, UnaryOp::Negate, unary());
    }
    if (match(TokenKind::KeywordNot)) {
        const Token op = previous();
        return std::make_unique<UnaryExpr>(op.location, UnaryOp::Not, unary());
    }
    return postfix();
}

ExprPtr Parser::postfix() {
    auto expr = primary();
    while (true) {
        if (match(TokenKind::Dot)) {
            const SourceLocation memberPathLocation = expr->location;
            const Token member = consume(TokenKind::Identifier, "Expected a name after '.'.");
            expr = std::make_unique<MemberExpr>(memberPathLocation, std::move(expr), member.lexeme);
        } else if (match(TokenKind::LeftParen)) {
            const SourceLocation callLocation = expr->location;
            std::vector<ExprPtr> args;
            if (!check(TokenKind::RightParen)) {
                do {
                    args.push_back(expression());
                } while (match(TokenKind::Comma));
            }
            consume(TokenKind::RightParen, "Expected ')' after call arguments.");
            expr = std::make_unique<CallExpr>(callLocation, std::move(expr), std::move(args));
        } else {
            break;
        }
    }
    return expr;
}

ExprPtr Parser::primary() {
    if (match(TokenKind::IntLiteral)) {
        long long value = 0;
        auto text = previous().lexeme;
        auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (ec != std::errc()) {
            throw SnakeError(ErrorKind::Syntax, previous().location, "Integer literal is too large.");
        }
        return std::make_unique<LiteralExpr>(previous().location, Value::integer(value));
    }
    if (match(TokenKind::FloatLiteral)) {
        return std::make_unique<LiteralExpr>(previous().location, Value::floating(std::stod(previous().lexeme)));
    }
    if (match(TokenKind::StringLiteral)) {
        return std::make_unique<LiteralExpr>(previous().location, Value::string(previous().lexeme));
    }
    if (match(TokenKind::KeywordTrue)) {
        return std::make_unique<LiteralExpr>(previous().location, Value::boolean(true));
    }
    if (match(TokenKind::KeywordFalse)) {
        return std::make_unique<LiteralExpr>(previous().location, Value::boolean(false));
    }
    if (match(TokenKind::Identifier)) {
        return std::make_unique<NameExpr>(previous().location, previous().lexeme);
    }
    if (match(TokenKind::LeftParen)) {
        auto expr = expression();
        consume(TokenKind::RightParen, "Expected ')' after expression.");
        return expr;
    }
    if (match(TokenKind::LeftBracket)) {
        const auto loc = previous().location;
        std::vector<ExprPtr> items;
        if (!check(TokenKind::RightBracket)) {
            do {
                items.push_back(expression());
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBracket, "Expected ']' after list literal.");
        return std::make_unique<ListExpr>(loc, std::move(items));
    }
    if (match(TokenKind::LeftBrace)) {
        const auto loc = previous().location;
        std::vector<ObjectField> fields;
        if (!check(TokenKind::RightBrace)) {
            do {
                std::string key;
                SourceLocation keyLoc;
                if (match(TokenKind::StringLiteral) || match(TokenKind::Identifier)) {
                    key = previous().lexeme;
                    keyLoc = previous().location;
                } else {
                    throw SnakeError(ErrorKind::Syntax, peek().location, "Expected an object key.");
                }
                consume(TokenKind::Colon, "Expected ':' after object key.");
                fields.push_back(ObjectField{std::move(key), expression(), keyLoc});
            } while (match(TokenKind::Comma));
        }
        consume(TokenKind::RightBrace, "Expected '}' after object literal.");
        return std::make_unique<ObjectExpr>(loc, std::move(fields));
    }

    throw SnakeError(ErrorKind::Syntax, peek().location, "Expected a value.");
}

BinaryOp Parser::binaryOpFromToken(TokenKind kind, const SourceLocation& location) const {
    switch (kind) {
    case TokenKind::Plus: return BinaryOp::Add;
    case TokenKind::Minus: return BinaryOp::Subtract;
    case TokenKind::Star: return BinaryOp::Multiply;
    case TokenKind::Slash: return BinaryOp::Divide;
    case TokenKind::Percent: return BinaryOp::Modulo;
    case TokenKind::EqualEqual: return BinaryOp::Equal;
    case TokenKind::BangEqual: return BinaryOp::NotEqual;
    case TokenKind::Less: return BinaryOp::Less;
    case TokenKind::LessEqual: return BinaryOp::LessEqual;
    case TokenKind::Greater: return BinaryOp::Greater;
    case TokenKind::GreaterEqual: return BinaryOp::GreaterEqual;
    default:
        throw SnakeError(ErrorKind::Internal, location, "Parser requested an unknown binary operator.");
    }
}

std::string pathFromExpr(const Expr& expr) {
    if (const auto* name = dynamic_cast<const NameExpr*>(&expr)) {
        return name->name;
    }
    if (const auto* member = dynamic_cast<const MemberExpr*>(&expr)) {
        const auto base = pathFromExpr(*member->object);
        return base.empty() ? std::string{} : base + "." + member->member;
    }
    return {};
}

} // namespace snake
