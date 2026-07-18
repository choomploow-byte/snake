#include "lexer/Lexer.h"

#include "diagnostics/Error.h"

#include <cctype>
#include <unordered_map>

namespace snake {

Lexer::Lexer(std::string fileName, std::string source)
    : fileName_(std::move(fileName)), source_(std::move(source)) {}

std::vector<Token> Lexer::tokenize() {
    if (!isValidUtf8(source_)) {
        throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, 1, 1), "Source file is not valid UTF-8.");
    }

    while (!isAtEnd()) {
        if (atLineStart_) {
            std::string indent;
            const std::size_t indentLine = line_;
            while (!isAtEnd() && (peek() == ' ' || peek() == '\t')) {
                indent.push_back(advance());
            }

            if (peek() == '\r') {
                advance();
                continue;
            }
            if (peek() == '\n') {
                advance();
                if (groupingDepth_ == 0) {
                    newline();
                }
                continue;
            }
            if (peek() == '~' && peekNext() == '~') {
                skipComment();
                continue;
            }
            if (groupingDepth_ == 0) {
                handleIndentation(indent, indentLine);
            }
            atLineStart_ = false;
        }

        scanToken(column_);
    }

    if (!tokens_.empty() && tokens_.back().kind != TokenKind::Newline) {
        tokens_.push_back(Token{TokenKind::Newline, "\\n", SourceLocation(fileName_, line_, column_)});
    }
    while (indentStack_.size() > 1) {
        indentStack_.pop_back();
        tokens_.push_back(Token{TokenKind::Dedent, "", SourceLocation(fileName_, line_, column_)});
    }
    tokens_.push_back(Token{TokenKind::EndOfFile, "", SourceLocation(fileName_, line_, column_)});
    return tokens_;
}

bool Lexer::isAtEnd() const {
    return current_ >= source_.size();
}

char Lexer::peek() const {
    return isAtEnd() ? '\0' : source_[current_];
}

char Lexer::peekNext() const {
    return current_ + 1 >= source_.size() ? '\0' : source_[current_ + 1];
}

char Lexer::advance() {
    const char c = source_[current_++];
    if (c == '\n') {
        ++line_;
        column_ = 1;
        atLineStart_ = true;
    } else {
        ++column_;
    }
    return c;
}

bool Lexer::match(char expected) {
    if (isAtEnd() || source_[current_] != expected) {
        return false;
    }
    advance();
    return true;
}

void Lexer::add(TokenKind kind, std::string lexeme, std::size_t line, std::size_t column) {
    const std::size_t length = lexeme.empty() ? 1 : lexeme.size();
    tokens_.push_back(Token{kind, std::move(lexeme), SourceLocation(fileName_, line, column, length)});
}

void Lexer::handleIndentation(const std::string& indent, std::size_t line) {
    bool sawSpace = false;
    bool sawTab = false;
    int width = 0;
    for (char ch : indent) {
        if (ch == ' ') {
            sawSpace = true;
            ++width;
        } else if (ch == '\t') {
            sawTab = true;
            width += 4;
        }
    }

    if (sawSpace && sawTab) {
        throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, line, 1),
                         "Tabs and spaces were mixed in one indentation prefix. Use four spaces per level.");
    }

    const int currentIndent = indentStack_.back();
    if (width > currentIndent) {
        indentStack_.push_back(width);
        add(TokenKind::Indent, "", line, 1);
    } else if (width < currentIndent) {
        while (indentStack_.size() > 1 && width < indentStack_.back()) {
            indentStack_.pop_back();
            add(TokenKind::Dedent, "", line, 1);
        }
        if (indentStack_.back() != width) {
            throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, line, 1),
                             "Invalid indentation. Blocks must line up with an earlier indentation level.");
        }
    }
}

void Lexer::scanToken(std::size_t lineStartColumn) {
    const std::size_t startLine = line_;
    const std::size_t startColumn = column_;
    const char c = advance();
    switch (c) {
    case ' ':
    case '\t':
        break;
    case '\r':
        break;
    case '\n':
        if (groupingDepth_ == 0) {
            newline();
        }
        break;
    case '(':
        ++groupingDepth_;
        add(TokenKind::LeftParen, "(", startLine, startColumn);
        break;
    case ')':
        if (groupingDepth_ > 0) --groupingDepth_;
        add(TokenKind::RightParen, ")", startLine, startColumn);
        break;
    case '[':
        ++groupingDepth_;
        add(TokenKind::LeftBracket, "[", startLine, startColumn);
        break;
    case ']':
        if (groupingDepth_ > 0) --groupingDepth_;
        add(TokenKind::RightBracket, "]", startLine, startColumn);
        break;
    case '{':
        ++groupingDepth_;
        add(TokenKind::LeftBrace, "{", startLine, startColumn);
        break;
    case '}':
        if (groupingDepth_ > 0) --groupingDepth_;
        add(TokenKind::RightBrace, "}", startLine, startColumn);
        break;
    case ',':
        add(TokenKind::Comma, ",", startLine, startColumn);
        break;
    case '.':
        add(TokenKind::Dot, ".", startLine, startColumn);
        break;
    case ':':
        add(TokenKind::Colon, ":", startLine, startColumn);
        break;
    case '+':
        if (match('+')) {
            add(TokenKind::PlusPlus, "++", startLine, startColumn);
        } else if (match('=')) {
            add(TokenKind::PlusEqual, "+=", startLine, startColumn);
        } else {
            add(TokenKind::Plus, "+", startLine, startColumn);
        }
        break;
    case '-':
        if (match('>')) {
            add(TokenKind::Arrow, "->", startLine, startColumn);
        } else if (match('=')) {
            add(TokenKind::MinusEqual, "-=", startLine, startColumn);
        } else {
            add(TokenKind::Minus, "-", startLine, startColumn);
        }
        break;
    case '*':
        if (match('=')) add(TokenKind::StarEqual, "*=", startLine, startColumn);
        else add(TokenKind::Star, "*", startLine, startColumn);
        break;
    case '/':
        if (match('=')) add(TokenKind::SlashEqual, "/=", startLine, startColumn);
        else add(TokenKind::Slash, "/", startLine, startColumn);
        break;
    case '%':
        if (match('=')) add(TokenKind::PercentEqual, "%=", startLine, startColumn);
        else add(TokenKind::Percent, "%", startLine, startColumn);
        break;
    case '=':
        if (match('=')) {
            add(TokenKind::EqualEqual, "==", startLine, startColumn);
        } else {
            add(TokenKind::Equal, "=", startLine, startColumn);
        }
        break;
    case '!':
        if (match('=')) {
            add(TokenKind::BangEqual, "!=", startLine, startColumn);
        } else {
            throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, startLine, startColumn),
                             "Unexpected '!'. Use 'not' for logical negation or '!=' for not-equal.");
        }
        break;
    case '<':
        if (match('=')) {
            add(TokenKind::LessEqual, "<=", startLine, startColumn);
        } else {
            add(TokenKind::Less, "<", startLine, startColumn);
        }
        break;
    case '>':
        if (match('=')) {
            add(TokenKind::GreaterEqual, ">=", startLine, startColumn);
        } else {
            add(TokenKind::Greater, ">", startLine, startColumn);
        }
        break;
    case '"':
        scanString(startLine, startColumn);
        break;
    case '~':
        if (match('~')) {
            skipComment();
        } else {
            throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, startLine, startColumn),
                             "Unexpected '~'. A comment starts with '~~'.");
        }
        break;
    default:
        if (std::isdigit(static_cast<unsigned char>(c))) {
            scanNumber(c, startLine, startColumn);
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            scanIdentifier(c, startLine, startColumn);
        } else {
            (void)lineStartColumn;
            throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, startLine, startColumn),
                             "Unexpected character in Snake source.");
        }
        break;
    }
}

void Lexer::scanString(std::size_t startLine, std::size_t startColumn) {
    std::string value;
    while (!isAtEnd() && peek() != '"') {
        if (peek() == '\n') {
            throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, startLine, startColumn),
                             "Strings must end before the line ends.");
        }
        if (peek() == '\\') {
            advance();
            if (isAtEnd()) {
                break;
            }
            const char escaped = advance();
            switch (escaped) {
            case 'n': value.push_back('\n'); break;
            case 't': value.push_back('\t'); break;
            case '"': value.push_back('"'); break;
            case '\\': value.push_back('\\'); break;
            default:
                throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, line_, column_ - 1),
                                 "Unknown string escape. Supported escapes are \\n, \\t, \\\", and \\\\.");
            }
        } else {
            value.push_back(advance());
        }
    }

    if (isAtEnd()) {
        throw SnakeError(ErrorKind::Syntax, SourceLocation(fileName_, startLine, startColumn),
                         "Unterminated string.");
    }
    advance();
    add(TokenKind::StringLiteral, value, startLine, startColumn);
}

void Lexer::scanNumber(char first, std::size_t startLine, std::size_t startColumn) {
    std::string value(1, first);
    while (std::isdigit(static_cast<unsigned char>(peek()))) {
        value.push_back(advance());
    }
    if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peekNext()))) {
        value.push_back(advance());
        while (std::isdigit(static_cast<unsigned char>(peek()))) {
            value.push_back(advance());
        }
        add(TokenKind::FloatLiteral, value, startLine, startColumn);
    } else {
        add(TokenKind::IntLiteral, value, startLine, startColumn);
    }
}

void Lexer::scanIdentifier(char first, std::size_t startLine, std::size_t startColumn) {
    std::string value(1, first);
    while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') {
        value.push_back(advance());
    }

    static const std::unordered_map<std::string, TokenKind> keywords = {
        {"if", TokenKind::KeywordIf},
        {"then", TokenKind::KeywordThen},
        {"else", TokenKind::KeywordElse},
        {"while", TokenKind::KeywordWhile},
        {"for", TokenKind::KeywordFor},
        {"in", TokenKind::KeywordIn},
        {"break", TokenKind::KeywordBreak},
        {"continue", TokenKind::KeywordContinue},
        {"and", TokenKind::KeywordAnd},
        {"or", TokenKind::KeywordOr},
        {"not", TokenKind::KeywordNot},
        {"fn", TokenKind::KeywordFn},
        {"const", TokenKind::KeywordConst},
        {"enum", TokenKind::KeywordEnum},
        {"try", TokenKind::KeywordTry},
        {"catch", TokenKind::KeywordCatch},
        {"return", TokenKind::KeywordReturn},
        {"true", TokenKind::KeywordTrue},
        {"false", TokenKind::KeywordFalse},
        {"t", TokenKind::KeywordThrough},
    };

    const auto it = keywords.find(value);
    add(it == keywords.end() ? TokenKind::Identifier : it->second, value, startLine, startColumn);
}

void Lexer::skipComment() {
    while (!isAtEnd() && peek() != '\n') {
        advance();
    }
    if (!isAtEnd() && peek() == '\n') {
        advance();
        if (groupingDepth_ == 0) {
            newline();
        }
    }
}

void Lexer::newline() {
    if (tokens_.empty() || tokens_.back().kind != TokenKind::Newline) {
        tokens_.push_back(Token{TokenKind::Newline, "\\n", SourceLocation(fileName_, line_ - 1, 1)});
    }
    atLineStart_ = true;
}

} // namespace snake
