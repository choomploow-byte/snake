#pragma once

#include "ast/Stmt.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace snake {

struct ProjectConfig {
    std::filesystem::path manifest;
    std::filesystem::path root;
    std::string name;
    std::filesystem::path entry;
    std::string sourcesPattern;
    std::filesystem::path assetRoot;
    std::string buildProfile;
    std::string requiredVersion;
    std::vector<std::filesystem::path> sources;
};

struct LoadedProject {
    ProjectConfig config;
    Program program;
    std::unordered_map<std::string, std::string> sourceText;
};

std::filesystem::path resolveProjectManifest(const std::filesystem::path& path);
LoadedProject loadProject(const std::filesystem::path& path);
std::filesystem::path buildProjectBundle(const ProjectConfig& project,
                                         const std::filesystem::path& runtimeExecutable,
                                         const std::filesystem::path& output = {});

} // namespace snake
