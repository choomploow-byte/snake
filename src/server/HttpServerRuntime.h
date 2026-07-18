#pragma once

#include "runtime/Value.h"

#include <cstdint>

namespace snake {
class Interpreter;
}

namespace snake::server_runtime {

Value create(const SourceLocation& location);
Value textResponse(std::int64_t status, const std::string& text,
                   const SourceLocation& location);
Value jsonResponse(std::int64_t status, const Value& data,
                   const SourceLocation& location);
Value streamResponse(std::int64_t status, const SourceLocation& location);
void pump(Interpreter& interpreter, const SourceLocation& location);
bool hasActiveServers();
void shutdown();

} // namespace snake::server_runtime
