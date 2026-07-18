#pragma once

#include "runtime/Value.h"

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace snake::operations {

Value loadConfig(const std::filesystem::path& path, std::optional<Value> fallback,
                 const SourceLocation& location);

void setLogLevel(const std::string& level, const SourceLocation& location);
void setLogFormat(const std::string& format, const SourceLocation& location);
void writeLog(std::ostream& output, std::ostream& errors, const std::string& level,
              const std::string& message, const Value& fields,
              const SourceLocation& location);

void incrementMetric(const std::string& name, double amount,
                     const SourceLocation& location);
void gaugeMetric(const std::string& name, double value,
                 const SourceLocation& location);
Value metricsSnapshot();
void reset();

} // namespace snake::operations
