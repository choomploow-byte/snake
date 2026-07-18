#pragma once

#include "runtime/Value.h"

#include <string>

namespace snake {
class Interpreter;
}

namespace snake::discord_runtime {

Value client(const std::string& token, const SourceLocation& location);
Value mockClient(const SourceLocation& location);
Value commandRouter(const std::string& prefix, const SourceLocation& location);
Value guildConfig(Value store, const SourceLocation& location);
Value sendWebhook(Interpreter& interpreter, const std::string& url, const Value& payload,
                  const SourceLocation& location);
bool verifyInteraction(const Value& request, const std::string& publicKey,
                       const SourceLocation& location);
void pump(Interpreter& interpreter, const SourceLocation& location);
bool hasActiveClients();
void shutdown();

} // namespace snake::discord_runtime
