#include "diagnostics/Error.h"

#include <algorithm>
#include <sstream>

namespace snake {

SnakeError::SnakeError(ErrorKind kind, SourceLocation location, std::string message,
                       std::string category)
    : std::runtime_error(std::move(message)), kind_(kind), location_(std::move(location)),
      category_(category.empty() ? errorKindCategory(kind) : std::move(category)) {}

std::string errorKindTitle(ErrorKind kind) {
    switch (kind) {
    case ErrorKind::Syntax: return "Snake Syntax Error";
    case ErrorKind::Type: return "Snake Type Error";
    case ErrorKind::Runtime: return "Snake Runtime Error";
    case ErrorKind::Io: return "Snake File I/O Error";
    case ErrorKind::Network: return "Snake Network Error";
    case ErrorKind::Json: return "Snake JSON Error";
    case ErrorKind::ExplicitFailure: return "Snake Explicit Failure";
    case ErrorKind::Name: return "Snake Name Error";
    case ErrorKind::Assertion: return "Snake Assertion Error";
    case ErrorKind::Internal: return "Snake Internal Error";
    }
    return "Snake Error";
}

std::string errorKindCategory(ErrorKind kind) {
    switch (kind) {
    case ErrorKind::Syntax: return "syntax";
    case ErrorKind::Type: return "type";
    case ErrorKind::Runtime: return "runtime";
    case ErrorKind::Io: return "file_io";
    case ErrorKind::Network: return "network";
    case ErrorKind::Json: return "json";
    case ErrorKind::ExplicitFailure: return "explicit_failure";
    case ErrorKind::Name: return "name";
    case ErrorKind::Assertion: return "assertion";
    case ErrorKind::Internal: return "internal";
    }
    return "unknown";
}

bool isCatchableError(ErrorKind kind) {
    return kind == ErrorKind::Io || kind == ErrorKind::Network || kind == ErrorKind::Json ||
           kind == ErrorKind::ExplicitFailure;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string current;
    for (char ch : text) {
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    lines.push_back(current);
    return lines;
}

std::string formatSnakeError(const SnakeError& error, const std::string& source) {
    std::ostringstream out;
    const auto& loc = error.location();
    out << errorKindTitle(error.kind());
    if (!loc.file.empty()) {
        out << " in " << loc.file;
    }
    if (loc.line > 0) {
        out << " at line " << loc.line << ", column " << loc.column;
    }
    out << "\n\n";

    const auto lines = splitLines(source);
    if (loc.line > 0 && loc.line <= lines.size()) {
        const std::size_t finalLine = std::min(std::max(loc.endLine, loc.line), lines.size());
        for (std::size_t lineNumber = loc.line; lineNumber <= finalLine; ++lineNumber) {
            const std::string& line = lines[lineNumber - 1];
            out << "    " << line << "\n";
            out << "    ";
            const std::size_t start = lineNumber == loc.line ? std::max<std::size_t>(loc.column, 1) : 1;
            std::size_t end = lineNumber == finalLine ? loc.endColumn : line.size() + 1;
            end = std::max(end, start + 1);
            end = std::min(end, line.size() + 1);
            for (std::size_t i = 1; i < start; ++i) {
                out << ' ';
            }
            const std::size_t underline = std::max<std::size_t>(1, end > start ? end - start : 1);
            out << '^';
            for (std::size_t i = 1; i < underline; ++i) {
                out << '~';
            }
            out << "\n";
        }
        out << "\n";
    }

    out << error.what() << "\n";
    return out.str();
}

bool isValidUtf8(const std::string& text) {
    int remaining = 0;
    for (unsigned char c : text) {
        if (remaining == 0) {
            if ((c >> 7) == 0) {
                continue;
            }
            if ((c >> 5) == 0b110) {
                remaining = 1;
            } else if ((c >> 4) == 0b1110) {
                remaining = 2;
            } else if ((c >> 3) == 0b11110) {
                remaining = 3;
            } else {
                return false;
            }
        } else {
            if ((c >> 6) != 0b10) {
                return false;
            }
            --remaining;
        }
    }
    return remaining == 0;
}

static int editDistance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1);
    std::vector<int> cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        prev[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

std::string closestName(const std::string& misspelled, const std::vector<std::string>& candidates) {
    if (candidates.empty()) {
        return {};
    }
    int bestScore = 1000000;
    std::string best;
    for (const auto& candidate : candidates) {
        const int score = editDistance(misspelled, candidate);
        if (score < bestScore) {
            bestScore = score;
            best = candidate;
        }
    }
    const int limit = misspelled.size() <= 4 ? 1 : 3;
    return bestScore <= limit ? best : std::string{};
}

} // namespace snake
