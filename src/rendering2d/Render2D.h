#pragma once

#include <cstdint>
#include <string>
#include <utility>

namespace snake::render2d {

struct SpriteOptions {
    double width = 0.0;
    double height = 0.0;
    double rotationDegrees = 0.0;
    double originX = 0.0;
    double originY = 0.0;
    double sourceX = 0.0;
    double sourceY = 0.0;
    double sourceWidth = 0.0;
    double sourceHeight = 0.0;
    std::int64_t tintR = 255;
    std::int64_t tintG = 255;
    std::int64_t tintB = 255;
    std::int64_t tintA = 255;
};

bool open(std::int64_t width, std::int64_t height, const std::string& title);
void setTitle(const std::string& title);
void clear(std::int64_t r, std::int64_t g, std::int64_t b);
void rectangle(double x, double y, double w, double h, std::int64_t r, std::int64_t g, std::int64_t b);
void circle(double x, double y, double radius, std::int64_t r, std::int64_t g, std::int64_t b);
void line(double x1, double y1, double x2, double y2, std::int64_t r, std::int64_t g, std::int64_t b);
void triangle(double x1, double y1, double x2, double y2, double x3, double y3, std::int64_t r, std::int64_t g, std::int64_t b);
void text(double x, double y, const std::string& value, std::int64_t r, std::int64_t g, std::int64_t b);
std::int64_t loadImage(const std::string& path);
void drawImage(std::int64_t imageId, double x, double y);
std::int64_t loadTexture(const std::string& path);
void drawSprite(std::int64_t textureId, double x, double y, const SpriteOptions& options = {});
std::int64_t loadFont(const std::string& path, std::int64_t pixelSize);
void drawText(std::int64_t fontId, const std::string& value, double x, double y,
              std::int64_t r, std::int64_t g, std::int64_t b, std::int64_t a = 255);
std::pair<double, double> measureText(std::int64_t fontId, const std::string& value);
void present();
bool isOpen();
bool closeRequested();
void close();
bool keyDown(const std::string& key);
double mouseX();
double mouseY();
bool mouseDown(std::int64_t button);
double deltaTime();

} // namespace snake::render2d
