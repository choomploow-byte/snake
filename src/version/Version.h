#pragma once

#include <string>

namespace snake {

struct ComponentVersions {
    std::string snake;
    std::string interpreter;
    std::string ide;
    std::string debugger;
    std::string languageServer;
    std::string formatter;
    std::string vscodeExtension;
};

const ComponentVersions& componentVersions();
std::string platformName();
std::string architectureName();
std::string buildTypeName();
std::string longVersionText();

} // namespace snake
