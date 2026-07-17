#pragma once

#include <filesystem>
#include <string>

namespace snake {

struct ReleaseMetadata {
    std::string format;
    std::string version;
    std::string platform;
    std::string architecture;
    std::string installerUrl;
    std::string installerSha256;
    std::string vsixUrl;
    std::string vsixSha256;
    std::string releaseNotesUrl;
};

struct UpdateCheckResult {
    bool metadataLoaded = false;
    bool updateAvailable = false;
    std::string installedVersion;
    std::string newestVersion;
    std::string message;
    ReleaseMetadata metadata;
};

ReleaseMetadata parseReleaseMetadata(const std::string& text);
int compareSemanticVersions(const std::string& left, const std::string& right);
std::string sha256File(const std::filesystem::path& path);
UpdateCheckResult checkForUpdates();
int installNewestUpdate(bool assumeYes);

} // namespace snake
