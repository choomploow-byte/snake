#include "updater/Updater.h"

#include "diagnostics/Error.h"
#include "version/Version.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>
#endif

namespace snake {

namespace {

constexpr const char* kDefaultUpdateMetadataUrl =
    "https://raw.githubusercontent.com/choomploow-byte/snake/main/updater/latest-windows-x64.metadata";

std::string trim(std::string text) {
    const auto left = std::find_if_not(text.begin(), text.end(), [](unsigned char ch) { return std::isspace(ch); });
    text.erase(text.begin(), left);
    const auto right = std::find_if_not(text.rbegin(), text.rend(), [](unsigned char ch) { return std::isspace(ch); });
    text.erase(right.base(), text.end());
    return text;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return text;
}

std::vector<int> versionParts(const std::string& version) {
    std::vector<int> parts;
    std::istringstream stream(version);
    std::string piece;
    while (std::getline(stream, piece, '.')) {
        if (piece.empty() || !std::all_of(piece.begin(), piece.end(), [](unsigned char ch) { return std::isdigit(ch); })) {
            throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Invalid semantic version '" + version + "'.");
        }
        parts.push_back(std::stoi(piece));
    }
    if (parts.size() != 3) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Semantic versions must use MAJOR.MINOR.PATCH.");
    }
    return parts;
}

bool isHttpsUrl(const std::string& value) {
    return lower(value).starts_with("https://");
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not read update metadata.");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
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

std::vector<std::filesystem::path> metadataCandidates() {
    std::vector<std::filesystem::path> paths;
    const auto exe = executablePath();
    if (!exe.empty()) {
        paths.push_back(exe.parent_path() / ".." / "updater" / "latest-windows-x64.metadata");
        paths.push_back(exe.parent_path() / "updater" / "latest-windows-x64.metadata");
    }
    paths.push_back(std::filesystem::current_path() / "updater" / "latest-windows-x64.metadata");
    return paths;
}

#ifdef _WIN32
std::wstring widen(const std::string& value) {
    if (value.empty()) {
        return L"";
    }
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
    if (needed <= 0) {
        return std::wstring(value.begin(), value.end());
    }
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, result.data(), needed);
    if (!result.empty() && result.back() == L'\0') {
        result.pop_back();
    }
    return result;
}

std::string narrow(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), needed, nullptr, nullptr);
    if (!result.empty() && result.back() == '\0') {
        result.pop_back();
    }
    return result;
}

std::string downloadHttpsToString(const std::string& url) {
    if (!isHttpsUrl(url)) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Update downloads require HTTPS URLs.");
    }

    URL_COMPONENTSW components{};
    std::wstring wideUrl = widen(url);
    std::wstring host(256, L'\0');
    std::wstring path(2048, L'\0');
    components.dwStructSize = sizeof(components);
    components.lpszHostName = host.data();
    components.dwHostNameLength = static_cast<DWORD>(host.size());
    components.lpszUrlPath = path.data();
    components.dwUrlPathLength = static_cast<DWORD>(path.size());
    components.dwSchemeLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wideUrl.c_str(), 0, 0, &components) || components.nScheme != INTERNET_SCHEME_HTTPS) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Invalid HTTPS update URL.");
    }

    host.assign(components.lpszHostName, components.dwHostNameLength);
    path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0) {
        path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }

    HINTERNET session = WinHttpOpen(L"Snake Updater/0.1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Could not start HTTPS update session.");
    }
    WinHttpSetTimeouts(session, 3000, 3000, 5000, 5000);
    HINTERNET connect = WinHttpConnect(session, host.c_str(), components.nPort, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr,
                                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     WINHTTP_FLAG_SECURE) : nullptr;
    BOOL ok = request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(request, nullptr);
    if (!ok) {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "HTTPS update download failed.");
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        nullptr, &status, &statusSize, nullptr);
    if (status < 200 || status >= 300) {
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Update server returned HTTP " + std::to_string(status) + ".");
    }

    std::string data;
    DWORD available = 0;
    while (WinHttpQueryDataAvailable(request, &available) && available > 0) {
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), available, &read)) {
            break;
        }
        chunk.resize(read);
        data += chunk;
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return data;
}

void writeBinary(const std::filesystem::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not write downloaded update.");
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}
#endif

std::string loadMetadataText(bool& found) {
    if (const char* url = std::getenv("SNAKE_UPDATE_URL")) {
        std::string value = url;
        if (!value.empty()) {
#ifdef _WIN32
            found = true;
            return downloadHttpsToString(value);
#else
            throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "HTTPS update checks are only implemented on Windows in this build.");
#endif
        }
    }

    if (const char* explicitPath = std::getenv("SNAKE_UPDATE_METADATA")) {
        std::filesystem::path path = explicitPath;
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            found = true;
            return readFile(path);
        }
    }

#ifdef _WIN32
    found = true;
    try {
        return downloadHttpsToString(kDefaultUpdateMetadataUrl);
    } catch (const SnakeError&) {
        found = false;
    }
#endif

    for (const auto& path : metadataCandidates()) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            found = true;
            return readFile(path);
        }
    }

    found = false;
    return {};
}

std::filesystem::path tempDownloadPath(const std::string& filename) {
    auto dir = std::filesystem::temp_directory_path() / "SnakeUpdate";
    std::filesystem::create_directories(dir);
    return dir / filename;
}

std::string fileNameFromUrl(const std::string& url) {
    const auto slash = url.find_last_of('/');
    std::string name = slash == std::string::npos ? "Snake-Update.exe" : url.substr(slash + 1);
    const auto query = name.find('?');
    if (query != std::string::npos) {
        name = name.substr(0, query);
    }
    return name.empty() ? "Snake-Update.exe" : name;
}

} // namespace

ReleaseMetadata parseReleaseMetadata(const std::string& text) {
    std::string normalized = text;
    if (normalized.size() >= 3 &&
        static_cast<unsigned char>(normalized[0]) == 0xef &&
        static_cast<unsigned char>(normalized[1]) == 0xbb &&
        static_cast<unsigned char>(normalized[2]) == 0xbf) {
        normalized.erase(0, 3);
    }

    std::map<std::string, std::string> values;
    std::istringstream stream(normalized);
    std::string line;
    while (std::getline(stream, line)) {
        line = trim(line);
        if (line.empty() || line.starts_with("#")) {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Invalid update metadata line: '" + line + "'.");
        }
        values[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }

    ReleaseMetadata metadata;
    metadata.format = values["format"];
    metadata.version = values["version"];
    metadata.platform = values["platform"];
    metadata.architecture = values["architecture"];
    metadata.installerUrl = values["installer_url"];
    metadata.installerSha256 = lower(values["installer_sha256"]);
    metadata.vsixUrl = values["vsix_url"];
    metadata.vsixSha256 = lower(values["vsix_sha256"]);
    metadata.releaseNotesUrl = values["release_notes_url"];

    if (metadata.format != "snake-release-v1") {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Unsupported or missing update metadata format.");
    }
    (void)versionParts(metadata.version);
    if (metadata.platform != "Windows" || metadata.architecture != "x64") {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Update metadata is not for Windows x64.");
    }
    if (!metadata.installerUrl.empty()) {
        if (!isHttpsUrl(metadata.installerUrl)) {
            throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Installer URL must use HTTPS.");
        }
        if (metadata.installerSha256.size() != 64 ||
            !std::all_of(metadata.installerSha256.begin(), metadata.installerSha256.end(), [](unsigned char ch) { return std::isxdigit(ch); })) {
            throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Installer SHA-256 is missing or invalid.");
        }
    }
    if (!metadata.vsixUrl.empty() && !isHttpsUrl(metadata.vsixUrl)) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "VS Code extension URL must use HTTPS.");
    }
    return metadata;
}

int compareSemanticVersions(const std::string& left, const std::string& right) {
    const auto a = versionParts(left);
    const auto b = versionParts(right);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] < b[i]) return -1;
        if (a[i] > b[i]) return 1;
    }
    return 0;
}

std::string sha256File(const std::filesystem::path& path) {
#ifdef _WIN32
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not read file for SHA-256 verification.");
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not open SHA-256 provider.");
    }
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
        throw SnakeError(ErrorKind::Runtime, SourceLocation(path.string(), 1, 1), "Could not create SHA-256 hash.");
    }

    std::array<char, 65536> buffer{};
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = in.gcount();
        if (count > 0) {
            BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(count), 0);
        }
    }

    std::array<unsigned char, 32> digest{};
    BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);

    std::ostringstream out;
    out << std::hex;
    for (unsigned char byte : digest) {
        out.width(2);
        out.fill('0');
        out << static_cast<int>(byte);
    }
    return out.str();
#else
    (void)path;
    throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "SHA-256 verification is only implemented on Windows in this build.");
#endif
}

UpdateCheckResult checkForUpdates() {
    UpdateCheckResult result;
    result.installedVersion = componentVersions().snake;

    bool found = false;
    const std::string metadataText = loadMetadataText(found);
    if (!found) {
        result.message = "No update metadata is available. Snake checks GitHub by default; set SNAKE_UPDATE_URL or SNAKE_UPDATE_METADATA to use another update channel.";
        return result;
    }

    result.metadataLoaded = true;
    result.metadata = parseReleaseMetadata(metadataText);
    result.newestVersion = result.metadata.version;
    result.updateAvailable = compareSemanticVersions(result.installedVersion, result.newestVersion) < 0;
    result.message = result.updateAvailable ? "A newer Snake release is available." : "Snake is up to date.";
    return result;
}

int installNewestUpdate(bool assumeYes) {
    const auto check = checkForUpdates();
    std::cout << "Installed version: " << check.installedVersion << "\n";
    if (!check.metadataLoaded) {
        std::cout << check.message << "\n";
        return 0;
    }
    std::cout << "Newest version: " << check.newestVersion << "\n";
    if (!check.updateAvailable) {
        std::cout << check.message << "\n";
        return 0;
    }
    if (check.metadata.installerUrl.empty()) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Update metadata does not contain an installer URL.");
    }
    if (!assumeYes) {
        std::cout << "Download and launch the Snake " << check.newestVersion << " installer? [y/N] ";
        std::string answer;
        std::getline(std::cin, answer);
        if (answer != "y" && answer != "Y" && answer != "yes" && answer != "YES") {
            std::cout << "Update cancelled.\n";
            return 0;
        }
    }

#ifdef _WIN32
    const auto target = tempDownloadPath(fileNameFromUrl(check.metadata.installerUrl));
    writeBinary(target, downloadHttpsToString(check.metadata.installerUrl));
    const auto hash = sha256File(target);
    if (hash != check.metadata.installerSha256) {
        std::filesystem::remove(target);
        throw SnakeError(ErrorKind::Runtime, SourceLocation(target.string(), 1, 1), "Downloaded update failed SHA-256 verification.");
    }

    HINSTANCE launched = ShellExecuteW(nullptr, L"open", target.wstring().c_str(), nullptr,
                                       target.parent_path().wstring().c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(launched) <= 32) {
        throw SnakeError(ErrorKind::Runtime, SourceLocation(target.string(), 1, 1), "Could not launch the downloaded installer.");
    }
    std::cout << "Verified update and launched installer: " << target.string() << "\n";
    return 0;
#else
    throw SnakeError(ErrorKind::Runtime, SourceLocation("", 1, 1), "Installing updates is only implemented on Windows in this build.");
#endif
}

} // namespace snake
