#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace snake::render3d {

struct ObjVertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 1.0f;
    float u = 0.0f;
    float v = 0.0f;
};

struct ObjMeshData {
    std::vector<ObjVertex> vertices;
    std::vector<std::uint32_t> indices;
};

ObjMeshData loadObjMesh(const std::filesystem::path& path);

} // namespace snake::render3d
