#include "cli/Cli.h"

#include "diagnostics/Error.h"
#include "formatter/Formatter.h"
#include "interpreter/Interpreter.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "platform/windows/ConsoleControl.h"
#include "updater/Updater.h"
#include "version/Version.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace snake {

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not open source file.");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

Program parseProgram(const std::filesystem::path& path, const std::string& source) {
    Lexer lexer(path.string(), source);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), source);
    return parser.parse();
}

void printHelp() {
    std::cout
        << "Snake " << componentVersions().snake << "\n\n"
        << "Commands:\n"
        << "  SNK run <file.snk>                  Run a Snake program\n"
        << "  SNK check <file.snk>                Check syntax and structural semantics\n"
        << "  SNK format <file.snk>               Format a Snake source file\n"
        << "  SNK format <file.snk> --check       Check whether formatting changes are needed\n"
        << "  SNK documentation                   Open local offline documentation\n"
        << "  SNK --update check                  Check for a newer Snake release\n"
        << "  SNK --update install                Download, verify, and launch the newest GitHub update\n"
        << "  SNK --update newest                 Alias for 'SNK --update install'\n"
        << "  SNK --version                       Show component versions\n"
        << "  SNK --help                          Show this help\n"
        << "\n"
        << "Compatibility aliases:\n"
        << "  SNK version\n"
        << "  SNK help\n"
        << "\n"
        << "Examples:\n"
        << "  SNK run examples\\hello.snk\n"
        << "  SNK check examples\\guessing_game.snk\n"
        << "  SNK format examples\\functions.snk --check\n";
}

void pauseIfRequested(bool pause) {
    if (!pause) {
        return;
    }
    std::cout << "\nPress Enter to close...";
    std::string ignored;
    std::getline(std::cin, ignored);
}

int checkFile(const std::filesystem::path& path, bool quiet) {
    const std::string source = readFile(path);
    Program program = parseProgram(path, source);
    SemanticAnalyzer analyzer;
    analyzer.analyze(program);
    if (!quiet) {
        std::cout << path.string() << " is OK\n";
    }
    return 0;
}

int runFile(const std::filesystem::path& path) {
    const std::string source = readFile(path);
    Program program = parseProgram(path, source);
    SemanticAnalyzer analyzer;
    analyzer.analyze(program);
    Interpreter interpreter(std::cin, std::cout, std::cerr);
    interpreter.execute(program, source);
    return 0;
}

std::filesystem::path executablePath() {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    while (size == buffer.size()) {
        buffer.resize(buffer.size() * 2);
        size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    }
    buffer.resize(size);
    return std::filesystem::path(buffer);
#else
    return std::filesystem::current_path();
#endif
}

std::filesystem::path documentationHome() {
    if (const char* explicitPath = std::getenv("SNAKE_DOCS_PATH")) {
        std::filesystem::path candidate = explicitPath;
        if (std::filesystem::is_directory(candidate)) {
            candidate /= "index.html";
        }
        return candidate;
    }

    const auto exe = executablePath();
    std::vector<std::filesystem::path> candidates;
    if (!exe.empty()) {
        candidates.push_back(exe.parent_path() / ".." / "docs" / "site" / "index.html");
        candidates.push_back(exe.parent_path() / "docs" / "site" / "index.html");
    }
    candidates.push_back(std::filesystem::current_path() / "docs" / "site" / "index.html");

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return std::filesystem::weakly_canonical(candidate, ec);
        }
    }
    return candidates.back();
}

int openDocumentation() {
    const auto home = documentationHome();
    std::error_code ec;
    if (!std::filesystem::exists(home, ec)) {
        std::cerr << "Snake documentation was not found at " << home.string() << "\n";
        return 4;
    }

    if (std::getenv("SNAKE_DOCUMENTATION_DRY_RUN")) {
        std::cout << home.string() << "\n";
        return 0;
    }

#ifdef _WIN32
    HINSTANCE result = ShellExecuteW(nullptr, L"open", home.wstring().c_str(), nullptr,
                                     home.parent_path().wstring().c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(result) <= 32) {
        std::cerr << "Could not open Snake documentation in the default browser.\n";
        return 4;
    }
    std::cout << "Opened Snake documentation: " << home.string() << "\n";
    return 0;
#else
    std::cout << "Open this file in your browser: " << home.string() << "\n";
    return 0;
#endif
}

int formatCommand(const std::vector<std::string>& args) {
    bool checkOnly = false;
    bool stdoutOnly = false;
    std::vector<std::string> rest;
    for (const auto& arg : args) {
        if (arg == "--check") {
            checkOnly = true;
        } else if (arg == "--stdout") {
            stdoutOnly = true;
        } else {
            rest.push_back(arg);
        }
    }
    if (rest.size() != 1) {
        std::cerr << "Usage: SNK format <file.snk> [--check]\n";
        return 2;
    }
    const std::filesystem::path path = rest[0];
    if (path.extension() != ".snk") {
        std::cerr << "Snake source files must end in .snk.\n";
        return 2;
    }
    const auto result = formatFile(path, !checkOnly && !stdoutOnly);
    if (stdoutOnly) {
        std::cout << result.text;
        return 0;
    }
    if (checkOnly) {
        if (result.changed) {
            std::cout << path.string() << " needs formatting\n";
            return 1;
        }
        std::cout << path.string() << " is formatted\n";
        return 0;
    }
    std::cout << (result.changed ? "Formatted " : "Already formatted ") << path.string() << "\n";
    return 0;
}

int updateCommand(const std::vector<std::string>& args) {
    if (args.empty() || args[0] == "check") {
        const auto result = checkForUpdates();
        std::cout << "Installed version: " << result.installedVersion << "\n";
        if (result.metadataLoaded) {
            std::cout << "Newest version: " << result.newestVersion << "\n";
        }
        std::cout << result.message << "\n";
        return 0;
    }
    if (args[0] == "newest" || args[0] == "install") {
        const bool assumeYes = std::find(args.begin(), args.end(), "--yes") != args.end();
        return installNewestUpdate(assumeYes);
    }
    std::cerr << "Usage: SNK --update check | install | newest\n";
    return 2;
}

bool updateNoticeDisabled() {
    if (const char* value = std::getenv("SNAKE_NO_UPDATE_CHECK")) {
        return *value != '\0' && std::string(value) != "0";
    }
    return false;
}

void printUpdateNoticeIfAvailable() {
    if (updateNoticeDisabled()) {
        return;
    }
    try {
        const auto result = checkForUpdates();
        if (!result.updateAvailable) {
            return;
        }
        std::cerr << "\nSnake update available: " << result.installedVersion
                  << " -> " << result.newestVersion << "\n"
                  << "Run `SNK --update install` to download and launch the GitHub installer.\n";
        if (!result.metadata.releaseNotesUrl.empty()) {
            std::cerr << "Release notes: " << result.metadata.releaseNotesUrl << "\n";
        }
    } catch (...) {
        // Normal Snake commands should keep working when the update server is offline.
    }
}

} // namespace

int runCli(const std::vector<std::string>& args) {
    installConsoleInterruptHandler();
    bool pauseOnExit = false;
    try {
        if (args.empty()) {
            printHelp();
            return 0;
        }

        const std::string command = args[0];
        if (command == "help" || command == "--help" || command == "-h") {
            printHelp();
            return 0;
        }
        if (command == "version" || command == "--version") {
            std::cout << longVersionText();
            return 0;
        }
        if (command == "documentation") {
            return openDocumentation();
        }
        if (command == "--update") {
            return updateCommand(std::vector<std::string>(args.begin() + 1, args.end()));
        }
        if (command == "format") {
            const std::vector<std::string> formatArgs(args.begin() + 1, args.end());
            const int code = formatCommand(formatArgs);
            if (code == 0 && std::find(formatArgs.begin(), formatArgs.end(), "--stdout") == formatArgs.end()) {
                printUpdateNoticeIfAvailable();
            }
            return code;
        }
        if (command == "debug") {
            std::cerr << "Snake debugging is not available in this phase yet. The Debug Adapter Protocol server is planned next.\n";
            return 0;
        }

        if (command == "run" || command == "check") {
            std::vector<std::string> rest(args.begin() + 1, args.end());
            rest.erase(std::remove_if(rest.begin(), rest.end(), [&](const std::string& arg) {
                if (arg == "--pause-on-exit") {
                    pauseOnExit = true;
                    return true;
                }
                return false;
            }), rest.end());

            if (rest.size() != 1) {
                std::cerr << "Expected exactly one .snk file.\n";
                pauseIfRequested(pauseOnExit);
                return 2;
            }
            const std::filesystem::path path = rest[0];
            if (path.extension() != ".snk") {
                std::cerr << "Snake source files must end in .snk.\n";
                pauseIfRequested(pauseOnExit);
                return 2;
            }
            const int code = command == "run" ? runFile(path) : checkFile(path, false);
            if (code == 0) {
                printUpdateNoticeIfAvailable();
            }
            pauseIfRequested(pauseOnExit);
            return code;
        }

        if (std::filesystem::path(command).extension() == ".snk") {
            pauseOnExit = true;
            const int code = runFile(command);
            if (code == 0) {
                printUpdateNoticeIfAvailable();
            }
            pauseIfRequested(pauseOnExit);
            return code;
        }

        std::cerr << "Unknown command '" << command << "'. Run 'SNK help'.\n";
        return 2;
    } catch (const SnakeError& error) {
        std::string source;
        if (!error.location().file.empty()) {
            std::ifstream in(error.location().file, std::ios::binary);
            std::ostringstream buffer;
            buffer << in.rdbuf();
            source = buffer.str();
        }
        std::cerr << formatSnakeError(error, source);
        pauseIfRequested(pauseOnExit);
        return error.kind() == ErrorKind::Syntax || error.kind() == ErrorKind::Name || error.kind() == ErrorKind::Type ? 3 : 4;
    } catch (const std::exception& error) {
        std::cerr << "Snake Internal Error\n\n" << error.what() << "\n";
        pauseIfRequested(pauseOnExit);
        return 5;
    }
}

} // namespace snake
