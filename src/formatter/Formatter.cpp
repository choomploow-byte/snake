#include "formatter/Formatter.h"

#include "diagnostics/Error.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <vector>

namespace snake {

namespace {

struct SplitLine {
    std::string code;
    std::string comment;
};

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not open file for formatting.");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void writeTextFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not write formatted file.");
    }
    out << text;
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::string normalized;
    normalized.reserve(text.size());
    for (char ch : text) {
        if (ch != '\r') {
            normalized.push_back(ch);
        }
    }
    std::istringstream stream(normalized);
    std::string line;
    while (std::getline(stream, line)) {
        lines.push_back(line);
    }
    if (!normalized.empty() && normalized.back() == '\n') {
        lines.push_back("");
    }
    return lines;
}

std::string trimLeft(std::string text) {
    const auto it = std::find_if_not(text.begin(), text.end(), [](unsigned char ch) { return std::isspace(ch); });
    text.erase(text.begin(), it);
    return text;
}

std::string trimRight(std::string text) {
    const auto it = std::find_if_not(text.rbegin(), text.rend(), [](unsigned char ch) { return ch == ' ' || ch == '\t'; });
    text.erase(it.base(), text.end());
    return text;
}

std::string trim(std::string text) {
    return trimRight(trimLeft(std::move(text)));
}

SplitLine splitCodeAndComment(const std::string& line) {
    bool inString = false;
    bool escaped = false;
    for (std::size_t i = 0; i + 1 < line.size(); ++i) {
        const char ch = line[i];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                inString = false;
            }
            continue;
        }
        if (ch == '"') {
            inString = true;
        } else if (ch == '~' && line[i + 1] == '~') {
            return SplitLine{line.substr(0, i), line.substr(i)};
        }
    }
    return SplitLine{line, ""};
}

bool startsWithWord(const std::string& text, const std::string& word) {
    if (!text.starts_with(word)) {
        return false;
    }
    return text.size() == word.size() || std::isspace(static_cast<unsigned char>(text[word.size()]));
}

bool startsElse(const std::string& code) {
    return startsWithWord(code, "else");
}

bool opensBlock(const std::string& code) {
    if (code == "else:") {
        return true;
    }
    return code.ends_with(" then:");
}

bool isIdentifierPart(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_';
}

std::vector<std::string> tokensOf(const std::string& code) {
    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < code.size();) {
        const char ch = code[i];
        if (std::isspace(static_cast<unsigned char>(ch))) {
            ++i;
            continue;
        }
        if (ch == '"') {
            std::string text;
            text.push_back(ch);
            ++i;
            bool escaped = false;
            while (i < code.size()) {
                text.push_back(code[i]);
                if (escaped) {
                    escaped = false;
                } else if (code[i] == '\\') {
                    escaped = true;
                } else if (code[i] == '"') {
                    ++i;
                    break;
                }
                ++i;
            }
            tokens.push_back(std::move(text));
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(ch)) || ch == '_') {
            std::string text;
            while (i < code.size() && isIdentifierPart(code[i])) {
                text.push_back(code[i++]);
            }
            tokens.push_back(std::move(text));
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            std::string text;
            while (i < code.size() && (std::isdigit(static_cast<unsigned char>(code[i])) || code[i] == '.')) {
                text.push_back(code[i++]);
            }
            tokens.push_back(std::move(text));
            continue;
        }
        if (i + 1 < code.size()) {
            const std::string two = code.substr(i, 2);
            if (two == "==" || two == "!=" || two == "<=" || two == ">=" || two == "++" || two == "->") {
                tokens.push_back(two);
                i += 2;
                continue;
            }
        }
        tokens.push_back(std::string(1, ch));
        ++i;
    }
    return tokens;
}

bool isOperator(const std::string& token) {
    static const std::vector<std::string> ops = {"+", "-", "*", "/", "%", "=", "==", "!=", "<", "<=", ">", ">=", "++", "->", "and", "or", "t"};
    return std::find(ops.begin(), ops.end(), token) != ops.end();
}

std::string joinTokens(const std::vector<std::string>& tokens) {
    std::string out;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::string& token = tokens[i];
        const std::string previous = i == 0 ? std::string{} : tokens[i - 1];

        bool addSpace = false;
        if (!out.empty()) {
            if (token == ")" || token == "]" || token == "}" || token == "," || token == ":" || token == ".") {
                addSpace = false;
            } else if (previous == "(" || previous == "[" || previous == "{" || previous == ".") {
                addSpace = false;
            } else if (token == "(") {
                addSpace = false;
            } else if (isOperator(token) || isOperator(previous)) {
                addSpace = true;
            } else {
                addSpace = true;
            }
        }

        if (addSpace) {
            out.push_back(' ');
        }
        out += token;
        if (token == "," && i + 1 < tokens.size()) {
            out.push_back(' ');
        }
    }
    return out;
}

std::string normalizeCode(const std::string& code) {
    std::string normalized = joinTokens(tokensOf(trim(code)));
    normalized.erase(std::unique(normalized.begin(), normalized.end(), [](char a, char b) {
        return a == ' ' && b == ' ';
    }), normalized.end());
    return normalized;
}

} // namespace

FormatResult formatSource(const std::string& source) {
    const auto lines = linesOf(source);
    std::vector<std::string> out;
    out.reserve(lines.size());

    int indent = 0;
    constexpr const char* indentUnit = "    ";

    for (const auto& rawLine : lines) {
        const auto split = splitCodeAndComment(rawLine);
        const std::string code = trim(split.code);
        const std::string comment = trimRight(split.comment);

        if (code.empty()) {
            if (comment.empty()) {
                out.push_back("");
            } else {
                out.push_back(std::string(static_cast<std::size_t>(std::max(indent, 0)) * 4, ' ') + comment);
            }
            continue;
        }

        if (startsElse(code)) {
            indent = std::max(0, indent - 1);
        }

        std::string formattedCode = normalizeCode(code);
        std::string formatted = std::string(static_cast<std::size_t>(std::max(indent, 0)) * 4, ' ') + formattedCode;
        if (!comment.empty()) {
            formatted += "  " + comment;
        }
        out.push_back(std::move(formatted));

        if (opensBlock(formattedCode)) {
            ++indent;
        }
    }

    while (out.size() > 1 && out.back().empty() && out[out.size() - 2].empty()) {
        out.pop_back();
    }

    std::ostringstream formatted;
    for (std::size_t i = 0; i < out.size(); ++i) {
        formatted << out[i];
        if (i + 1 < out.size()) {
            formatted << '\n';
        }
    }
    std::string text = formatted.str();
    if (!text.empty() && text.back() != '\n') {
        text.push_back('\n');
    }
    return FormatResult{text, text != source};
}

FormatResult formatFile(const std::filesystem::path& path, bool writeChanges) {
    const std::string source = readTextFile(path);
    FormatResult result = formatSource(source);
    if (writeChanges && result.changed) {
        writeTextFile(path, result.text);
    }
    return result;
}

} // namespace snake
