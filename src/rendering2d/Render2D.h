#pragma once

#include <cstdint>
#include <string>

namespace snake::render2d {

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
