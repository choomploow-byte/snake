#include "rendering3d/ObjLoader.h"

#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace snake::render3d {

namespace {

struct Position { float x, y, z; };
struct Texcoord { float u, v; };
struct Normal { float x, y, z; };
struct FaceIndex { std::size_t position; std::size_t texcoord; std::size_t normal; bool hasTexcoord; bool hasNormal; };

[[noreturn]] void fail(const std::filesystem::path& path, std::size_t line, const std::string& message) {
    throw std::runtime_error(path.string() + ":" + std::to_string(line) + ": " + message);
}

std::size_t positiveIndex(const std::string& text, const std::filesystem::path& path,
                          std::size_t line, const std::string& field) {
    if (text.empty()) fail(path, line, "missing " + field + " index");
    std::size_t used = 0;
    long long parsed = 0;
    try {
        parsed = std::stoll(text, &used);
    } catch (...) {
        fail(path, line, "invalid " + field + " index '" + text + "'");
    }
    if (used != text.size() || parsed <= 0) {
        fail(path, line, "only positive OBJ indices are supported for " + field);
    }
    return static_cast<std::size_t>(parsed - 1);
}

FaceIndex parseFaceIndex(const std::string& token, const std::filesystem::path& path, std::size_t line) {
    std::array<std::string, 3> parts;
    std::size_t part = 0;
    for (char ch : token) {
        if (ch == '/') {
            if (++part > 2) fail(path, line, "invalid face element '" + token + "'");
        } else {
            parts[part] += ch;
        }
    }
    FaceIndex result{};
    result.position = positiveIndex(parts[0], path, line, "position");
    result.hasTexcoord = part >= 1 && !parts[1].empty();
    result.hasNormal = part >= 2 && !parts[2].empty();
    if (result.hasTexcoord) result.texcoord = positiveIndex(parts[1], path, line, "texture coordinate");
    if (result.hasNormal) result.normal = positiveIndex(parts[2], path, line, "normal");
    return result;
}

Normal faceNormal(const Position& a, const Position& b, const Position& c) {
    const float ux = b.x - a.x;
    const float uy = b.y - a.y;
    const float uz = b.z - a.z;
    const float vx = c.x - a.x;
    const float vy = c.y - a.y;
    const float vz = c.z - a.z;
    Normal normal{uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    if (length <= 0.000001f) return {0.0f, 0.0f, 1.0f};
    normal.x /= length;
    normal.y /= length;
    normal.z /= length;
    return normal;
}

} // namespace

ObjMeshData loadObjMesh(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Could not open OBJ mesh '" + path.string() + "'.");

    std::vector<Position> positions;
    std::vector<Texcoord> texcoords;
    std::vector<Normal> normals;
    ObjMeshData result;
    std::string lineText;
    std::size_t lineNumber = 0;

    while (std::getline(input, lineText)) {
        ++lineNumber;
        const auto comment = lineText.find('#');
        if (comment != std::string::npos) lineText.erase(comment);
        std::istringstream line(lineText);
        std::string keyword;
        if (!(line >> keyword)) continue;

        if (keyword == "v") {
            Position value{};
            if (!(line >> value.x >> value.y >> value.z)) fail(path, lineNumber, "vertex position requires three numbers");
            positions.push_back(value);
        } else if (keyword == "vt") {
            Texcoord value{};
            if (!(line >> value.u >> value.v)) fail(path, lineNumber, "texture coordinate requires two numbers");
            texcoords.push_back(value);
        } else if (keyword == "vn") {
            Normal value{};
            if (!(line >> value.x >> value.y >> value.z)) fail(path, lineNumber, "vertex normal requires three numbers");
            normals.push_back(value);
        } else if (keyword == "f") {
            std::vector<FaceIndex> face;
            std::string token;
            while (line >> token) face.push_back(parseFaceIndex(token, path, lineNumber));
            if (face.size() < 3 || face.size() > 4) {
                fail(path, lineNumber, "faces must contain three or four vertices");
            }
            for (const auto& index : face) {
                if (index.position >= positions.size()) fail(path, lineNumber, "position index is out of bounds");
                if (index.hasTexcoord && index.texcoord >= texcoords.size()) fail(path, lineNumber, "texture-coordinate index is out of bounds");
                if (index.hasNormal && index.normal >= normals.size()) fail(path, lineNumber, "normal index is out of bounds");
            }

            const auto generated = faceNormal(positions[face[0].position], positions[face[1].position], positions[face[2].position]);
            const std::array<std::array<std::size_t, 3>, 2> triangles = {{{0, 1, 2}, {0, 2, 3}}};
            const std::size_t triangleCount = face.size() == 4 ? 2 : 1;
            for (std::size_t triangle = 0; triangle < triangleCount; ++triangle) {
                for (std::size_t corner : triangles[triangle]) {
                    const auto& index = face[corner];
                    const auto& position = positions[index.position];
                    const auto texcoord = index.hasTexcoord ? texcoords[index.texcoord] : Texcoord{0.0f, 0.0f};
                    const auto normal = index.hasNormal ? normals[index.normal] : generated;
                    result.vertices.push_back({position.x, position.y, position.z,
                                               normal.x, normal.y, normal.z,
                                               texcoord.u, 1.0f - texcoord.v});
                    result.indices.push_back(static_cast<std::uint32_t>(result.indices.size()));
                }
            }
        } else if (keyword == "o" || keyword == "g" || keyword == "s") {
            continue;
        } else if (keyword == "mtllib" || keyword == "usemtl") {
            fail(path, lineNumber, "material libraries are not supported in this OBJ version");
        } else {
            fail(path, lineNumber, "unsupported OBJ statement '" + keyword + "'");
        }
    }

    if (positions.empty()) throw std::runtime_error("OBJ mesh '" + path.string() + "' has no vertex positions.");
    if (result.indices.empty()) throw std::runtime_error("OBJ mesh '" + path.string() + "' has no triangle faces.");
    return result;
}

} // namespace snake::render3d
