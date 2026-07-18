#pragma once

#include "runtime/Value.h"

#include <cstdint>
#include <string>

namespace snake::http_runtime {

Value request(const std::string& method, const std::string& url,
              const SourceLocation& location);
Value start(const std::string& method, const std::string& url,
            const std::string& body, const Value& headers,
            std::int64_t timeoutMilliseconds, bool testMode,
            const SourceLocation& location);
Value response(Value raw, const SourceLocation& location);
Value result(const Value& awaitable, const SourceLocation& location);
bool isDone(const Value& awaitable, const SourceLocation& location);
void cancel(const Value& awaitable, const SourceLocation& location);

void mock(const std::string& pattern, Value mockResponse, bool testMode,
          const SourceLocation& location);
void clearMocks();
std::string buildUrl(const std::string& base, const Value& pathSegments,
                     const Value& query, const SourceLocation& location);
std::string urlEncode(const std::string& value);

} // namespace snake::http_runtime
