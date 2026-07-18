#pragma once

#include "diagnostics/SourceLocation.h"

#include <stdexcept>
#include <string>
#include <vector>

namespace snake {

enum class ErrorKind {
    Syntax,
    Type,
    Runtime,
    Io,
    Network,
    Json,
    ExplicitFailure,
    Name,
    Assertion,
    Internal
};

class SnakeError final : public std::runtime_error {
public:
    SnakeError(ErrorKind kind, SourceLocation location, std::string message,
               std::string category = {});

    ErrorKind kind() const noexcept { return kind_; }
    const SourceLocation& location() const noexcept { return location_; }
    const std::string& category() const noexcept { return category_; }

private:
    ErrorKind kind_;
    SourceLocation location_;
    std::string category_;
};

std::string errorKindTitle(ErrorKind kind);
std::string errorKindCategory(ErrorKind kind);
bool isCatchableError(ErrorKind kind);
std::string formatSnakeError(const SnakeError& error, const std::string& source);
std::vector<std::string> splitLines(const std::string& text);
bool isValidUtf8(const std::string& text);
std::string closestName(const std::string& misspelled, const std::vector<std::string>& candidates);

} // namespace snake
