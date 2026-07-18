#pragma once

#include "runtime/Value.h"

#include <cstdint>
#include <string>

namespace snake {
class Interpreter;
}

namespace snake::websocket_runtime {

Value startConnect(const std::string& url, std::int64_t timeoutMilliseconds,
                   const SourceLocation& location);
void pump(Interpreter& interpreter, const SourceLocation& location);
void shutdown();

} // namespace snake::websocket_runtime
