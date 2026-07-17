#pragma once

#include <cstddef>
#include <string>

namespace snake {

struct SourceLocation {
    std::string file;
    std::size_t line = 1;
    std::size_t column = 1;

    SourceLocation() = default;
    SourceLocation(std::string fileName, std::size_t lineNumber, std::size_t columnNumber)
        : file(std::move(fileName)), line(lineNumber), column(columnNumber) {}
};

} // namespace snake
