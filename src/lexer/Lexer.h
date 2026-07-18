#pragma once

#include "lexer/Token.h"

#include <string>
#include <vector>

namespace snake {

class Lexer {
public:
    Lexer(std::string fileName, std::string source);
    std::vector<Token> tokenize();

private:
    bool isAtEnd() const;
    char peek() const;
    char peekNext() const;
    char advance();
    bool match(char expected);
    void add(TokenKind kind, std::string lexeme, std::size_t line, std::size_t column);
    void scanToken(std::size_t lineStartColumn);
    void scanString(std::size_t startLine, std::size_t startColumn);
    void scanNumber(char first, std::size_t startLine, std::size_t startColumn);
    void scanIdentifier(char first, std::size_t startLine, std::size_t startColumn);
    void handleIndentation(const std::string& indent, std::size_t line);
    void skipComment();
    void newline();

    std::string fileName_;
    std::string source_;
    std::size_t current_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    bool atLineStart_ = true;
    int groupingDepth_ = 0;
    std::vector<int> indentStack_{0};
    std::vector<Token> tokens_;
};

} // namespace snake
