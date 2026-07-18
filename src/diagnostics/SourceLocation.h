#pragma once

#include <cstddef>
#include <string>

namespace snake {

struct SourceLocation {
    std::string file;
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t endLine = 1;
    std::size_t endColumn = 2;

    SourceLocation() = default;
    SourceLocation(std::string fileName, std::size_t lineNumber, std::size_t columnNumber,
                   std::size_t length = 1)
        : file(std::move(fileName)), line(lineNumber), column(columnNumber), endLine(lineNumber),
          endColumn(columnNumber + (length == 0 ? 1 : length)) {}
};

inline SourceLocation mergeLocations(const SourceLocation& first, const SourceLocation& last) {
    SourceLocation merged = first;
    merged.endLine = last.endLine;
    merged.endColumn = last.endColumn;
    return merged;
}

} // namespace snake
