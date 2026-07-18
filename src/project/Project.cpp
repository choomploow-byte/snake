#include "project/Project.h"

#include "diagnostics/Error.h"
#include "lexer/Lexer.h"
#include "parser/Parser.h"
#include "version/Version.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace snake {

namespace {

std::string trim(std::string text) {
    const auto first = std::find_if_not(text.begin(), text.end(),
                                        [](unsigned char ch) { return std::isspace(ch); });
    text.erase(text.begin(), first);
    const auto last = std::find_if_not(text.rbegin(), text.rend(),
                                       [](unsigned char ch) { return std::isspace(ch); });
    text.erase(last.base(), text.end());
    return text;
}

std::string unquote(std::string value, const SourceLocation& location) {
    value = trim(std::move(value));
    if (value.empty()) return value;
    if (value.front() == '"' || value.back() == '"') {
        if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
            throw SnakeError(ErrorKind::Syntax, location,
                             "Project values must use matching double quotes.");
        }
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

std::string readText(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1),
                         "Could not open project file.");
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

Program parseSource(const std::filesystem::path& path, const std::string& source) {
    Lexer lexer(path.string(), source);
    Parser parser(lexer.tokenize(), source);
    return parser.parse();
}

std::array<int, 3> semanticVersion(const std::string& text,
                                   const SourceLocation& location) {
    std::array<int, 3> result{};
    std::istringstream stream(text);
    std::string part;
    for (std::size_t index = 0; index < result.size(); ++index) {
        if (!std::getline(stream, part, '.') || part.empty() ||
            !std::all_of(part.begin(), part.end(), [](unsigned char ch) { return std::isdigit(ch); })) {
            throw SnakeError(ErrorKind::Syntax, location,
                             "snake_version must use MAJOR.MINOR.PATCH, for example 0.1.3.");
        }
        try { result[index] = std::stoi(part); }
        catch (const std::exception&) {
            throw SnakeError(ErrorKind::Syntax, location, "snake_version contains a number that is too large.");
        }
    }
    if (std::getline(stream, part, '.')) {
        throw SnakeError(ErrorKind::Syntax, location, "snake_version must contain exactly three numbers.");
    }
    return result;
}

void checkVersionCompatibility(const std::string& required,
                               const SourceLocation& location) {
    if (required.empty()) return;
    const auto requested = semanticVersion(required, location);
    const auto installed = semanticVersion(componentVersions().snake, location);
    if (requested[0] != installed[0] || requested > installed) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "This project requires Snake " + required +
                         ", but the installed runtime is " + componentVersions().snake + ".");
    }
}

bool wildcardMatch(const std::string& pattern, const std::string& text, std::size_t p,
                   std::size_t t, std::vector<std::vector<int>>& memo) {
    int& cached = memo[p][t];
    if (cached != -1) return cached != 0;
    bool matched = false;
    if (p == pattern.size()) {
        matched = t == text.size();
    } else if (p + 2 < pattern.size() && pattern[p] == '*' && pattern[p + 1] == '*' &&
               pattern[p + 2] == '/') {
        matched = wildcardMatch(pattern, text, p + 3, t, memo) ||
                  (t < text.size() && wildcardMatch(pattern, text, p, t + 1, memo));
    } else if (p + 1 < pattern.size() && pattern[p] == '*' && pattern[p + 1] == '*') {
        matched = wildcardMatch(pattern, text, p + 2, t, memo) ||
                  (t < text.size() && wildcardMatch(pattern, text, p, t + 1, memo));
    } else if (pattern[p] == '*') {
        matched = wildcardMatch(pattern, text, p + 1, t, memo) ||
                  (t < text.size() && text[t] != '/' && wildcardMatch(pattern, text, p, t + 1, memo));
    } else if (pattern[p] == '?') {
        matched = t < text.size() && text[t] != '/' &&
                  wildcardMatch(pattern, text, p + 1, t + 1, memo);
    } else {
        matched = t < text.size() && pattern[p] == text[t] &&
                  wildcardMatch(pattern, text, p + 1, t + 1, memo);
    }
    cached = matched ? 1 : 0;
    return matched;
}

bool wildcardMatch(const std::string& pattern, const std::string& text) {
    std::vector<std::vector<int>> memo(pattern.size() + 1,
                                      std::vector<int>(text.size() + 1, -1));
    return wildcardMatch(pattern, text, 0, 0, memo);
}

bool isWithin(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    const auto normalizedRoot = std::filesystem::weakly_canonical(root);
    const auto normalizedCandidate = std::filesystem::weakly_canonical(candidate);
    auto rootIt = normalizedRoot.begin();
    auto candidateIt = normalizedCandidate.begin();
    for (; rootIt != normalizedRoot.end(); ++rootIt, ++candidateIt) {
        if (candidateIt == normalizedCandidate.end() || *rootIt != *candidateIt) return false;
    }
    return true;
}

std::filesystem::path assetDirectory(const std::filesystem::path& root, std::string configured,
                                     const SourceLocation& location) {
    std::replace(configured.begin(), configured.end(), '\\', '/');
    while (configured.ends_with("/**")) configured.resize(configured.size() - 3);
    while (configured.ends_with("/*")) configured.resize(configured.size() - 2);
    const auto result = (root / std::filesystem::path(configured)).lexically_normal();
    if (!isWithin(root, result)) {
        throw SnakeError(ErrorKind::Syntax, location,
                         "The project asset root must stay inside the project directory.");
    }
    return result;
}

std::string safeBuildName(std::string name) {
    for (char& ch : name) {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (!std::isalnum(value) && ch != '-' && ch != '_') ch = '-';
    }
    while (!name.empty() && name.back() == '-') name.pop_back();
    return name.empty() ? "SnakeProject" : name;
}

void copyTree(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (!std::filesystem::exists(from)) return;
    for (std::filesystem::recursive_directory_iterator it(from), end; it != end; ++it) {
        const auto relative = std::filesystem::relative(it->path(), from);
        const auto target = to / relative;
        if (it->is_directory()) {
            std::filesystem::create_directories(target);
        } else if (it->is_regular_file()) {
            std::filesystem::create_directories(target.parent_path());
            std::filesystem::copy_file(it->path(), target,
                                       std::filesystem::copy_options::overwrite_existing);
        }
    }
}

} // namespace

std::filesystem::path resolveProjectManifest(const std::filesystem::path& path) {
    std::filesystem::path manifest = path;
    if (std::filesystem::is_directory(manifest)) manifest /= "snake.project";
    if (manifest.filename() != "snake.project") {
        throw SnakeError(ErrorKind::Syntax, SourceLocation(manifest.string(), 1, 1),
                         "Snake project files must be named snake.project.");
    }
    if (!std::filesystem::is_regular_file(manifest)) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(manifest.string(), 1, 1),
                         "Could not find snake.project.");
    }
    return std::filesystem::weakly_canonical(manifest);
}

LoadedProject loadProject(const std::filesystem::path& path) {
    LoadedProject loaded;
    loaded.config.manifest = resolveProjectManifest(path);
    loaded.config.root = loaded.config.manifest.parent_path();
    const std::string manifestText = readText(loaded.config.manifest);

    std::unordered_map<std::string, std::pair<std::string, SourceLocation>> fields;
    std::istringstream lines(manifestText);
    std::string line;
    std::size_t lineNumber = 0;
    const std::unordered_set<std::string> known = {
        "format", "name", "entry", "sources", "assets", "window_width", "window_height",
        "build", "snake_version"
    };
    while (std::getline(lines, line)) {
        ++lineNumber;
        line = trim(std::move(line));
        if (line.empty() || line.starts_with('#') || line.starts_with(';')) continue;
        const auto equals = line.find('=');
        const SourceLocation location(loaded.config.manifest.string(),
                                      static_cast<int>(lineNumber), 1,
                                      static_cast<int>(line.size()));
        if (equals == std::string::npos) {
            throw SnakeError(ErrorKind::Syntax, location,
                             "Project fields use key=value syntax.");
        }
        const std::string key = trim(line.substr(0, equals));
        if (!known.contains(key)) {
            throw SnakeError(ErrorKind::Name, location,
                             "Unknown project field '" + key + "'.");
        }
        if (fields.contains(key)) {
            throw SnakeError(ErrorKind::Name, location,
                             "Project field '" + key + "' is declared more than once.");
        }
        fields.emplace(key, std::make_pair(unquote(line.substr(equals + 1), location), location));
    }

    const auto require = [&](const std::string& key) -> const std::pair<std::string, SourceLocation>& {
        const auto found = fields.find(key);
        if (found == fields.end() || found->second.first.empty()) {
            throw SnakeError(ErrorKind::Syntax, SourceLocation(loaded.config.manifest.string(), 1, 1),
                             "snake.project requires a non-empty '" + key + "' field.");
        }
        return found->second;
    };
    if (require("format").first != "snake-project-v1") {
        throw SnakeError(ErrorKind::Syntax, require("format").second,
                         "Unsupported project format. Expected snake-project-v1.");
    }

    loaded.config.name = require("name").first;
    loaded.config.entry = (loaded.config.root / std::filesystem::path(require("entry").first)).lexically_normal();
    if (!isWithin(loaded.config.root, loaded.config.entry) ||
        loaded.config.entry.extension() != ".snk" ||
        !std::filesystem::is_regular_file(loaded.config.entry)) {
        throw SnakeError(ErrorKind::Runtime, require("entry").second,
                         "Project entry must name an existing .snk file inside the project.");
    }
    loaded.config.sourcesPattern = fields.contains("sources") ? fields.at("sources").first : "**/*.snk";
    std::replace(loaded.config.sourcesPattern.begin(), loaded.config.sourcesPattern.end(), '\\', '/');
    loaded.config.assetRoot = assetDirectory(
        loaded.config.root, fields.contains("assets") ? fields.at("assets").first : "assets",
        fields.contains("assets") ? fields.at("assets").second : require("entry").second);
    loaded.config.buildProfile = fields.contains("build") ? fields.at("build").first : "release";
    loaded.config.requiredVersion = fields.contains("snake_version") ? fields.at("snake_version").first : "";
    if (fields.contains("snake_version")) {
        checkVersionCompatibility(loaded.config.requiredVersion, fields.at("snake_version").second);
    }

    for (std::filesystem::recursive_directory_iterator it(loaded.config.root), end; it != end; ++it) {
        if (it->is_directory()) {
            const std::string name = it->path().filename().string();
            if (name == "build" || name == ".git" || name.starts_with('.')) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file() || it->path().extension() != ".snk") continue;
        const std::string relative = std::filesystem::relative(it->path(), loaded.config.root).generic_string();
        if (wildcardMatch(loaded.config.sourcesPattern, relative)) {
            loaded.config.sources.push_back(std::filesystem::weakly_canonical(it->path()));
        }
    }
    if (std::find(loaded.config.sources.begin(), loaded.config.sources.end(), loaded.config.entry) ==
        loaded.config.sources.end()) {
        throw SnakeError(ErrorKind::Syntax, require("entry").second,
                         "The project entry does not match the sources pattern.");
    }
    std::sort(loaded.config.sources.begin(), loaded.config.sources.end(),
              [](const auto& left, const auto& right) {
                  return left.generic_string() < right.generic_string();
              });

    for (const auto& sourcePath : loaded.config.sources) {
        if (sourcePath == loaded.config.entry) continue;
        std::string source = readText(sourcePath);
        Program unit = parseSource(sourcePath, source);
        for (auto& statement : unit.statements) {
            if (!dynamic_cast<FunctionStmt*>(statement.get()) &&
                !dynamic_cast<EnumStmt*>(statement.get())) {
                throw SnakeError(ErrorKind::Syntax, statement->location,
                                 "Project library files may contain only fn and enum declarations. "
                                 "Move executable top-level code to the entry file.");
            }
            loaded.program.statements.push_back(std::move(statement));
        }
        loaded.sourceText.emplace(sourcePath.string(), std::move(source));
    }

    std::string entrySource = readText(loaded.config.entry);
    Program entry = parseSource(loaded.config.entry, entrySource);
    for (auto& statement : entry.statements) {
        loaded.program.statements.push_back(std::move(statement));
    }
    loaded.sourceText.emplace(loaded.config.entry.string(), std::move(entrySource));
    return loaded;
}

std::filesystem::path buildProjectBundle(const ProjectConfig& project,
                                         const std::filesystem::path& runtimeExecutable,
                                         const std::filesystem::path& output) {
    if (!std::filesystem::is_regular_file(runtimeExecutable)) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(runtimeExecutable.string(), 1, 1),
                         "Could not find the Snake runtime executable for this build.");
    }
    std::filesystem::path destination = output.empty()
        ? project.root / "build" / safeBuildName(project.name)
        : std::filesystem::absolute(output);
    destination = destination.lexically_normal();
    if (destination == destination.root_path() || destination == project.root) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(project.manifest.string(), 1, 1),
                         "Refusing to replace an unsafe project build destination.");
    }

    const std::filesystem::path staging = destination.string() + ".staging";
    std::error_code error;
    std::filesystem::remove_all(staging, error);
    if (error) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(destination.string(), 1, 1),
                         "Could not clear the temporary project build directory.");
    }
    std::filesystem::create_directories(staging);

    std::filesystem::copy_file(runtimeExecutable, staging / "SNK.exe",
                               std::filesystem::copy_options::overwrite_existing);
    std::filesystem::copy_file(project.manifest, staging / "snake.project",
                               std::filesystem::copy_options::overwrite_existing);
    for (const auto& source : project.sources) {
        const auto relative = std::filesystem::relative(source, project.root);
        const auto target = staging / relative;
        std::filesystem::create_directories(target.parent_path());
        std::filesystem::copy_file(source, target,
                                   std::filesystem::copy_options::overwrite_existing);
    }
    if (std::filesystem::is_directory(project.assetRoot)) {
        copyTree(project.assetRoot,
                 staging / std::filesystem::relative(project.assetRoot, project.root));
    }
    {
        std::ofstream launcher(staging / "run.cmd", std::ios::binary | std::ios::trunc);
        launcher << "@echo off\r\n\"%~dp0SNK.exe\" run \"%~dp0snake.project\" %*\r\n";
    }

    std::filesystem::remove_all(destination, error);
    if (error) {
        std::filesystem::remove_all(staging);
        throw SnakeError(ErrorKind::Runtime, SourceLocation(destination.string(), 1, 1),
                         "Could not replace the existing project build. Close running files and try again.");
    }
    std::filesystem::create_directories(destination.parent_path());
    std::filesystem::rename(staging, destination);
    return destination;
}

} // namespace snake
