#include "lexer/Token.h"

namespace snake {

std::string tokenKindName(TokenKind kind) {
    switch (kind) {
    case TokenKind::EndOfFile: return "end of file";
    case TokenKind::Newline: return "newline";
    case TokenKind::Indent: return "indent";
    case TokenKind::Dedent: return "dedent";
    case TokenKind::Identifier: return "identifier";
    case TokenKind::IntLiteral: return "integer";
    case TokenKind::FloatLiteral: return "float";
    case TokenKind::StringLiteral: return "string";
    case TokenKind::LeftParen: return "'('";
    case TokenKind::RightParen: return "')'";
    case TokenKind::LeftBracket: return "'['";
    case TokenKind::RightBracket: return "']'";
    case TokenKind::LeftBrace: return "'{'";
    case TokenKind::RightBrace: return "'}'";
    case TokenKind::Comma: return "','";
    case TokenKind::Dot: return "'.'";
    case TokenKind::Colon: return "':'";
    case TokenKind::Arrow: return "'->'";
    case TokenKind::Plus: return "'+'";
    case TokenKind::Minus: return "'-'";
    case TokenKind::Star: return "'*'";
    case TokenKind::Slash: return "'/'";
    case TokenKind::Percent: return "'%'";
    case TokenKind::PlusEqual: return "'+='";
    case TokenKind::MinusEqual: return "'-='";
    case TokenKind::StarEqual: return "'*='";
    case TokenKind::SlashEqual: return "'/='";
    case TokenKind::PercentEqual: return "'%='";
    case TokenKind::Equal: return "'='";
    case TokenKind::EqualEqual: return "'=='";
    case TokenKind::BangEqual: return "'!='";
    case TokenKind::Less: return "'<'";
    case TokenKind::LessEqual: return "'<='";
    case TokenKind::Greater: return "'>'";
    case TokenKind::GreaterEqual: return "'>='";
    case TokenKind::PlusPlus: return "'++'";
    case TokenKind::KeywordIf: return "'if'";
    case TokenKind::KeywordThen: return "'then'";
    case TokenKind::KeywordElse: return "'else'";
    case TokenKind::KeywordWhile: return "'while'";
    case TokenKind::KeywordFor: return "'for'";
    case TokenKind::KeywordIn: return "'in'";
    case TokenKind::KeywordBreak: return "'break'";
    case TokenKind::KeywordContinue: return "'continue'";
    case TokenKind::KeywordAnd: return "'and'";
    case TokenKind::KeywordOr: return "'or'";
    case TokenKind::KeywordNot: return "'not'";
    case TokenKind::KeywordFn: return "'fn'";
    case TokenKind::KeywordConst: return "'const'";
    case TokenKind::KeywordEnum: return "'enum'";
    case TokenKind::KeywordTry: return "'try'";
    case TokenKind::KeywordCatch: return "'catch'";
    case TokenKind::KeywordReturn: return "'return'";
    case TokenKind::KeywordTrue: return "'true'";
    case TokenKind::KeywordFalse: return "'false'";
    case TokenKind::KeywordThrough: return "'t'";
    }
    return "token";
}

bool isKeyword(TokenKind kind) {
    switch (kind) {
    case TokenKind::KeywordIf:
    case TokenKind::KeywordThen:
    case TokenKind::KeywordElse:
    case TokenKind::KeywordWhile:
    case TokenKind::KeywordFor:
    case TokenKind::KeywordIn:
    case TokenKind::KeywordBreak:
    case TokenKind::KeywordContinue:
    case TokenKind::KeywordAnd:
    case TokenKind::KeywordOr:
    case TokenKind::KeywordNot:
    case TokenKind::KeywordFn:
    case TokenKind::KeywordConst:
    case TokenKind::KeywordEnum:
    case TokenKind::KeywordTry:
    case TokenKind::KeywordCatch:
    case TokenKind::KeywordReturn:
    case TokenKind::KeywordTrue:
    case TokenKind::KeywordFalse:
    case TokenKind::KeywordThrough:
        return true;
    default:
        return false;
    }
}

} // namespace snake
