#pragma once

#include "diagnostics/SourceLocation.h"

#include <string>

namespace snake {

enum class TokenKind {
    EndOfFile,
    Newline,
    Indent,
    Dedent,

    Identifier,
    IntLiteral,
    FloatLiteral,
    StringLiteral,

    LeftParen,
    RightParen,
    LeftBracket,
    RightBracket,
    LeftBrace,
    RightBrace,
    Comma,
    Dot,
    Colon,
    Arrow,

    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    PlusEqual,
    MinusEqual,
    StarEqual,
    SlashEqual,
    PercentEqual,
    Equal,
    EqualEqual,
    BangEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    PlusPlus,

    KeywordIf,
    KeywordThen,
    KeywordElse,
    KeywordWhile,
    KeywordFor,
    KeywordIn,
    KeywordBreak,
    KeywordContinue,
    KeywordAnd,
    KeywordOr,
    KeywordNot,
    KeywordFn,
    KeywordConst,
    KeywordEnum,
    KeywordTry,
    KeywordCatch,
    KeywordReturn,
    KeywordTrue,
    KeywordFalse,
    KeywordThrough
};

struct Token {
    TokenKind kind;
    std::string lexeme;
    SourceLocation location;
};

std::string tokenKindName(TokenKind kind);
bool isKeyword(TokenKind kind);

} // namespace snake
