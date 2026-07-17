#pragma once

#include <filesystem>
#include <string>

namespace snake {

struct FormatResult {
    std::string text;
    bool changed = false;
};

FormatResult formatSource(const std::string& source);
FormatResult formatFile(const std::filesystem::path& path, bool writeChanges);

} // namespace snake
