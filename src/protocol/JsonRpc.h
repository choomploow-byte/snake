#pragma once

#include "runtime/Value.h"

#include <iosfwd>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace snake::protocol {

Value dictionary(std::initializer_list<std::pair<std::string, Value>> entries = {});
const Value* property(const Value& value, const std::string& name);
std::string stringProperty(const Value& value, const std::string& name,
                           const std::string& fallback = {});
std::int64_t intProperty(const Value& value, const std::string& name,
                         std::int64_t fallback = 0);
bool boolProperty(const Value& value, const std::string& name, bool fallback = false);

std::optional<Value> readMessage(std::istream& input);
void writeMessage(std::ostream& output, const Value& message, std::mutex* mutex = nullptr);

} // namespace snake::protocol
