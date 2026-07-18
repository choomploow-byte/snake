#pragma once

#include "diagnostics/SourceLocation.h"
#include "runtime/Value.h"

#include <cstddef>
#include <string>

namespace snake::json {

struct Limits {
    std::size_t maxDocumentBytes = 8 * 1024 * 1024;
    std::size_t maxDepth = 128;
    std::size_t maxStringBytes = 1024 * 1024;
    std::size_t maxContainerItems = 100000;
};

Value parse(const std::string& text, const SourceLocation& location, const Limits& limits = {});
std::string stringify(const Value& value, const SourceLocation& location, bool pretty = false,
                      const Limits& limits = {});

} // namespace snake::json
