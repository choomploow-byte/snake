#pragma once

#include "diagnostics/SourceLocation.h"
#include "runtime/Value.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace snake::network {

struct HttpOptions {
    Value headers = Value::dictionary();
    std::int64_t timeoutMilliseconds = 10000;
    std::size_t maxResponseBytes = 8 * 1024 * 1024;
};

Value httpRequest(const std::string& method, const std::string& url, const std::string& body,
                  const HttpOptions& options, const SourceLocation& location);
std::int64_t startHttpRequest(const std::string& method, const std::string& url,
                              const std::string& body, const HttpOptions& options,
                              const SourceLocation& location);
bool httpRequestDone(std::int64_t handle, const SourceLocation& location);
Value takeHttpResult(std::int64_t handle, const SourceLocation& location);
void cancelHttpRequest(std::int64_t handle, const SourceLocation& location);

std::int64_t websocketConnect(const std::string& url, std::int64_t timeoutMilliseconds,
                              const SourceLocation& location);
bool websocketIsOpen(std::int64_t handle);
void websocketSendText(std::int64_t handle, const std::string& text,
                       const SourceLocation& location);
void websocketSendBinary(std::int64_t handle, const Value& bytes,
                         const SourceLocation& location);
Value websocketReceive(std::int64_t handle, std::size_t maxPayloadBytes,
                       const SourceLocation& location);
void websocketClose(std::int64_t handle, const SourceLocation& location);
void shutdown();

} // namespace snake::network
