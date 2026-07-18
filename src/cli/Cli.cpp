#include "cli/Cli.h"

#include "diagnostics/Error.h"
#include "dap/DebugAdapter.h"
#include "formatter/Formatter.h"
#include "interpreter/Interpreter.h"
#include "interpreter/SemanticAnalyzer.h"
#include "lexer/Lexer.h"
#include "lsp/LanguageServer.h"
#include "parser/Parser.h"
#include "platform/windows/ConsoleControl.h"
#include "project/Project.h"
#include "updater/Updater.h"
#include "version/Version.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <regex>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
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

struct ExecutionOptions {
    bool headless = false;
    bool allowHeadlessAudio = false;
    std::vector<std::string> scriptArguments;
};

void printHelp() {
    std::cout
        << "Snake " << componentVersions().snake << "\n\n"
        << "Commands:\n"
        << "  SNK run <file.snk|snake.project>    Run a Snake file or project\n"
        << "  SNK check <file.snk|snake.project>  Check a file or complete project\n"
        << "  SNK test <file.snk|snake.project>   Run functions whose names begin with test_\n"
        << "  SNK build <snake.project>           Build a portable project folder\n"
        << "  SNK language-server                 Start the stdio Language Server\n"
        << "  SNK debug-adapter                   Start the stdio Debug Adapter\n"
        << "  SNK format <file.snk>               Format a Snake source file\n"
        << "  SNK format <file.snk> --check       Check whether formatting changes are needed\n"
        << "  SNK documentation                   Open local offline documentation\n"
        << "  SNK documentation <target>          Render ~~ API doc comments as Markdown\n"
        << "  SNK --update check                  Check for a newer Snake release\n"
        << "  SNK --update install                Download, verify, and launch the newest GitHub update\n"
        << "  SNK --update newest                 Alias for 'SNK --update install'\n"
        << "  SNK --version                       Show component versions\n"
        << "  SNK --help                          Show this help\n"
        << "\nRun options:\n"
        << "  --headless                          Disable visual and GPU APIs\n"
        << "  --allow-headless-audio              Permit explicit audio use while headless\n"
        << "  -- <arguments>                      Pass remaining values to args.get()\n"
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

void setProtocolBinaryMode() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
}

int checkFile(const std::filesystem::path& path, bool quiet, const ExecutionOptions& options = {}) {
    const std::string source = readFile(path);
    Program program = parseProgram(path, source);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    const auto errors = analyzer.analyzeAll(program);
    if (!errors.empty()) {
        for (std::size_t i = 0; i < errors.size(); ++i) {
            if (i != 0) {
                std::cerr << "\n";
            }
            std::cerr << formatSnakeError(errors[i], source);
        }
        return 3;
    }
    if (!quiet) {
        std::cout << path.string() << " is OK\n";
    }
    return 0;
}

int testFile(const std::filesystem::path& path, const ExecutionOptions& options = {}) {
    const std::string source = readFile(path);
    Program program = parseProgram(path, source);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    analyzer.analyze(program);

    std::istringstream input;
    Interpreter interpreter(input, std::cout, std::cerr);
    interpreter.setTestMode(true);
    interpreter.setHeadless(options.headless, options.allowHeadlessAudio);
    interpreter.setScriptArguments(options.scriptArguments);
    interpreter.execute(program, source);

    std::vector<const FunctionStmt*> tests;
    for (const auto& statement : program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(statement.get());
            function && function->name.starts_with("test_")) {
            tests.push_back(function);
        }
    }

    int passed = 0;
    int failed = 0;
    for (const auto* test : tests) {
        try {
            (void)interpreter.runTestFunction(test->name, test->location);
            ++passed;
            std::cout << "[pass] " << test->name << "\n";
        } catch (const SnakeError& error) {
            ++failed;
            std::cout << "[fail] " << test->name << "\n";
            std::cerr << formatSnakeError(error, source) << "\n";
        }
    }

    std::cout << "\n" << passed << " passed, " << failed << " failed, " << tests.size() << " total\n";
    return failed == 0 ? 0 : 1;
}

int runFile(const std::filesystem::path& path, const ExecutionOptions& options = {}) {
    const std::string source = readFile(path);
    Program program = parseProgram(path, source);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    analyzer.analyze(program);
    Interpreter interpreter(std::cin, std::cout, std::cerr);
    interpreter.setHeadless(options.headless, options.allowHeadlessAudio);
    interpreter.setScriptArguments(options.scriptArguments);
    interpreter.execute(program, source);
    return 0;
}

std::string projectSourceFor(const LoadedProject& project, const SourceLocation& location) {
    const auto found = project.sourceText.find(location.file);
    if (found != project.sourceText.end()) return found->second;
    if (!location.file.empty()) {
        try {
            return readFile(location.file);
        } catch (...) {
        }
    }
    return {};
}

int checkProject(const std::filesystem::path& path, bool quiet, const ExecutionOptions& options = {}) {
    LoadedProject project = loadProject(path);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    const auto errors = analyzer.analyzeAll(project.program);
    if (!errors.empty()) {
        for (std::size_t i = 0; i < errors.size(); ++i) {
            if (i != 0) std::cerr << "\n";
            std::cerr << formatSnakeError(errors[i], projectSourceFor(project, errors[i].location()));
        }
        return 3;
    }
    if (!quiet) {
        std::cout << project.config.manifest.string() << " is OK ("
                  << project.config.sources.size() << " source file(s))\n";
    }
    return 0;
}

int runProject(const std::filesystem::path& path, const ExecutionOptions& options = {}) {
    LoadedProject project = loadProject(path);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    analyzer.analyze(project.program);
    Interpreter interpreter(std::cin, std::cout, std::cerr);
    interpreter.setHeadless(options.headless, options.allowHeadlessAudio);
    interpreter.setScriptArguments(options.scriptArguments);
    interpreter.setProjectContext(project.config.root, project.config.assetRoot);
    interpreter.execute(project.program, {});
    return 0;
}

int testProject(const std::filesystem::path& path, const ExecutionOptions& options = {}) {
    LoadedProject project = loadProject(path);
    SemanticAnalyzer analyzer(options.headless, options.allowHeadlessAudio);
    analyzer.analyze(project.program);

    std::istringstream input;
    Interpreter interpreter(input, std::cout, std::cerr);
    interpreter.setTestMode(true);
    interpreter.setHeadless(options.headless, options.allowHeadlessAudio);
    interpreter.setScriptArguments(options.scriptArguments);
    interpreter.setProjectContext(project.config.root, project.config.assetRoot);
    interpreter.execute(project.program, {});

    std::vector<const FunctionStmt*> tests;
    for (const auto& statement : project.program.statements) {
        if (const auto* function = dynamic_cast<const FunctionStmt*>(statement.get());
            function && function->name.starts_with("test_")) {
            tests.push_back(function);
        }
    }

    int passed = 0;
    int failed = 0;
    for (const auto* test : tests) {
        try {
            (void)interpreter.runTestFunction(test->name, test->location);
            ++passed;
            std::cout << "[pass] " << test->name << "\n";
        } catch (const SnakeError& error) {
            ++failed;
            std::cout << "[fail] " << test->name << "\n";
            std::cerr << formatSnakeError(error, projectSourceFor(project, error.location())) << "\n";
        }
    }
    std::cout << "\n" << passed << " passed, " << failed << " failed, " << tests.size() << " total\n";
    return failed == 0 ? 0 : 1;
}

bool isProjectTarget(const std::filesystem::path& path) {
    return path.filename() == "snake.project" || std::filesystem::is_directory(path);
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

int buildCommand(const std::vector<std::string>& args) {
    std::filesystem::path output;
    std::vector<std::string> rest;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--output") {
            if (i + 1 >= args.size()) {
                std::cerr << "Usage: SNK build <snake.project> [--output <folder>]\n";
                return 2;
            }
            output = args[++i];
        } else {
            rest.push_back(args[i]);
        }
    }
    if (rest.size() != 1 || !isProjectTarget(rest[0])) {
        std::cerr << "Usage: SNK build <snake.project> [--output <folder>]\n";
        return 2;
    }
    LoadedProject project = loadProject(rest[0]);
    SemanticAnalyzer analyzer;
    analyzer.analyze(project.program);
    const auto destination = buildProjectBundle(project.config, executablePath(), output);
    std::cout << "Built " << project.config.name << " at " << destination.string() << "\n";
    return 0;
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

std::string renderDocComments(const std::vector<std::pair<std::string, std::string>>& sources) {
    std::ostringstream output;
    output << "# Snake API Documentation\n\n";
    const std::regex declaration(R"(^\s*(fn\s+([A-Za-z_][A-Za-z0-9_]*)[^\n]*|enum\s+([A-Za-z_][A-Za-z0-9_]*)[^\n]*|const\s+([A-Za-z_][A-Za-z0-9_]*)[^\n]*))");
    for (const auto& [name, source] : sources) {
        std::istringstream lines(source);
        std::string line;
        std::vector<std::string> comments;
        bool wroteSource = false;
        while (std::getline(lines, line)) {
            const auto first = line.find_first_not_of(" \t");
            if (first != std::string::npos && line.compare(first, 2, "~~") == 0) {
                std::string comment = line.substr(first + 2);
                if (!comment.empty() && comment.front() == ' ') comment.erase(comment.begin());
                comments.push_back(std::move(comment));
                continue;
            }
            std::smatch match;
            if (!comments.empty() && std::regex_search(line, match, declaration)) {
                if (!wroteSource && sources.size() > 1) {
                    output << "## " << name << "\n\n";
                    wroteSource = true;
                }
                const std::string symbol = match[2].matched ? match[2].str()
                                          : match[3].matched ? match[3].str() : match[4].str();
                output << (sources.size() > 1 ? "### " : "## ") << symbol << "\n\n"
                       << "```snake\n" << match[1].str() << "\n```\n\n";
                for (const auto& comment : comments) output << comment << "\n";
                output << "\n";
            }
            comments.clear();
        }
    }
    return output.str();
}

int documentationCommand(const std::vector<std::string>& args) {
    if (args.empty()) return openDocumentation();
    bool stdoutOnly = false;
    std::optional<std::filesystem::path> outputPath;
    std::optional<std::filesystem::path> target;
    for (std::size_t index = 0; index < args.size(); ++index) {
        if (args[index] == "--stdout") {
            stdoutOnly = true;
        } else if (args[index] == "--output") {
            if (++index >= args.size()) {
                std::cerr << "SNK documentation --output expects a path.\n";
                return 2;
            }
            outputPath = args[index];
        } else if (!target) {
            target = args[index];
        } else {
            std::cerr << "Usage: SNK documentation <file.snk|snake.project> [--output file.md|--stdout]\n";
            return 2;
        }
    }
    if (!target) {
        std::cerr << "SNK documentation expected a source file or project.\n";
        return 2;
    }

    std::vector<std::pair<std::string, std::string>> sources;
    if (isProjectTarget(*target)) {
        LoadedProject project = loadProject(*target);
        for (const auto& [path, source] : project.sourceText) sources.emplace_back(path, source);
        std::sort(sources.begin(), sources.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
    } else {
        sources.emplace_back(target->filename().string(), readFile(*target));
    }
    const std::string rendered = renderDocComments(sources);
    if (stdoutOnly) {
        std::cout << rendered;
        return 0;
    }
    const auto destination = outputPath.value_or(
        (isProjectTarget(*target) ? std::filesystem::path(*target).parent_path() / "snake-api.md"
                                  : std::filesystem::path(*target).parent_path() /
                                        (std::filesystem::path(*target).stem().string() + "-api.md")));
    std::ofstream output(destination, std::ios::binary | std::ios::trunc);
    if (!output) {
        std::cerr << "Could not write generated documentation to " << destination.string() << "\n";
        return 4;
    }
    output << rendered;
    std::cout << "Generated documentation: " << destination.string() << "\n";
    return 0;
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
            return documentationCommand(std::vector<std::string>(args.begin() + 1, args.end()));
        }
        if (command == "language-server" || command == "lsp") {
            setProtocolBinaryMode();
            return runLanguageServer(std::cin, std::cout);
        }
        if (command == "debug-adapter" || command == "dap") {
            setProtocolBinaryMode();
            return runDebugAdapter(std::cin, std::cout);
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
        if (command == "build") {
            const int code = buildCommand(std::vector<std::string>(args.begin() + 1, args.end()));
            if (code == 0) printUpdateNoticeIfAvailable();
            return code;
        }
        if (command == "debug") {
            std::cerr << "Use 'SNK debug-adapter' from a DAP client such as the Snake VS Code extension.\n";
            return 2;
        }

        if (command == "run" || command == "check" || command == "test") {
            ExecutionOptions options;
            std::optional<std::filesystem::path> target;
            bool scriptArguments = false;
            for (std::size_t i = 1; i < args.size(); ++i) {
                const std::string& arg = args[i];
                if (scriptArguments) {
                    options.scriptArguments.push_back(arg);
                } else if (arg == "--") {
                    scriptArguments = true;
                } else if (arg == "--pause-on-exit") {
                    pauseOnExit = true;
                } else if (arg == "--headless") {
                    options.headless = true;
                } else if (arg == "--allow-headless-audio") {
                    options.headless = true;
                    options.allowHeadlessAudio = true;
                } else if (!target) {
                    target = std::filesystem::path(arg);
                } else if (command == "run") {
                    options.scriptArguments.push_back(arg);
                } else {
                    std::cerr << "Only SNK run accepts script arguments.\n";
                    pauseIfRequested(pauseOnExit);
                    return 2;
                }
            }

            if (!target) {
                std::cerr << "Expected exactly one .snk file or snake.project.\n";
                pauseIfRequested(pauseOnExit);
                return 2;
            }
            const std::filesystem::path path = *target;
            const bool project = isProjectTarget(path);
            if (!project && path.extension() != ".snk") {
                std::cerr << "Expected a .snk file, snake.project, or project directory.\n";
                pauseIfRequested(pauseOnExit);
                return 2;
            }
            const int code = project
                ? (command == "run" ? runProject(path, options)
                                     : (command == "check" ? checkProject(path, false, options) : testProject(path, options)))
                : (command == "run" ? runFile(path, options)
                                     : (command == "check" ? checkFile(path, false, options) : testFile(path, options)));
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
        if (isProjectTarget(command)) {
            pauseOnExit = true;
            const int code = runProject(command);
            if (code == 0) printUpdateNoticeIfAvailable();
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
    } catch (const std::exception&) {
        std::cerr << "Snake Internal Error\n\nAn unexpected internal failure occurred.\n";
        pauseIfRequested(pauseOnExit);
        return 5;
    }
}

} // namespace snake
