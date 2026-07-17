#include "version/Version.h"

#include "version/VersionGenerated.h"

#include <sstream>

namespace snake {

const ComponentVersions& componentVersions() {
    static const ComponentVersions versions{
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
        SNAKE_VERSION_STRING,
    };
    return versions;
}

std::string platformName() {
#ifdef _WIN32
    return "Windows";
#else
    return "Unknown";
#endif
}

std::string architectureName() {
#if defined(_M_X64) || defined(__x86_64__)
    return "x64";
#elif defined(_M_IX86) || defined(__i386__)
    return "x86";
#elif defined(_M_ARM64) || defined(__aarch64__)
    return "arm64";
#else
    return "unknown";
#endif
}

std::string buildTypeName() {
#ifdef NDEBUG
    return "Release";
#else
    return "Debug";
#endif
}

std::string longVersionText() {
    const auto& versions = componentVersions();
    std::ostringstream out;
    out << "Snake " << versions.snake << "\n";
    out << "Interpreter: " << versions.interpreter << "\n";
    out << "IDE: " << versions.ide << "\n";
    out << "Debugger: " << versions.debugger << "\n";
    out << "Language Server: " << versions.languageServer << "\n";
    out << "Formatter: " << versions.formatter << "\n";
    out << "VS Code Extension: " << versions.vscodeExtension << "\n";
    out << "Build: " << buildTypeName() << "\n";
    out << "Platform: " << platformName() << " " << architectureName() << "\n";
    return out.str();
}

} // namespace snake
