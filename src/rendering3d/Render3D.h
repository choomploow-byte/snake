#pragma once

#include <cstdint>
#include <string>

namespace snake::render3d {

bool open(std::int64_t width, std::int64_t height, const std::string& title);
bool createScene();
std::int64_t createCamera(double fovDegrees);
std::int64_t createCube(double size);
std::int64_t loadMesh(const std::string& path);
std::int64_t createModel(std::int64_t meshId);
void setPosition(std::int64_t id, double x, double y, double z);
void setRotation(std::int64_t id, double x, double y, double z);
void setScale(std::int64_t id, double x, double y, double z);
void setMaterialColor(std::int64_t id, std::int64_t r, std::int64_t g, std::int64_t b);
void setDirectionalLight(double x, double y, double z);
void render();
bool isOpen();
bool closeRequested();
void close();
bool keyDown(const std::string& key);
double mouseX();
double mouseY();
double deltaTime();

} // namespace snake::render3d
