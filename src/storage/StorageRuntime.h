#pragma once

#include "runtime/Value.h"

#include <filesystem>

namespace snake::storage_runtime {

Value openSqlite(const std::filesystem::path& path, const SourceLocation& location);
Value openKv(const std::filesystem::path& path, const SourceLocation& location);
Value openJsonFile(const std::filesystem::path& path, const SourceLocation& location);
Value createCache(std::int64_t maxEntries, double ttlSeconds,
                  const SourceLocation& location);

} // namespace snake::storage_runtime
