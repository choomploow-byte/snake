#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace snake::engine {

void resetFrameState(void* nativeWindow);
void updateFrame(void* nativeWindow);
void recordMouseWheel(double steps);

double deltaTime();
void setMaximumDelta(double seconds);
double maximumDelta();

bool isValidKey(const std::string& name);
std::vector<std::string> keyNames();
bool keyDown(const std::string& name);
bool keyPressed(const std::string& name);
bool keyReleased(const std::string& name);

bool isValidMouseButton(const std::string& name);
std::vector<std::string> mouseButtonNames();
bool mouseDown(const std::string& name);
bool mousePressed(const std::string& name);
bool mouseReleased(const std::string& name);
std::pair<double, double> mousePosition();
double mouseWheel();

bool isGamepadConnected(std::int64_t index);
bool isValidGamepadButton(const std::string& name);
std::vector<std::string> gamepadButtonNames();
bool gamepadButtonDown(std::int64_t index, const std::string& name);
bool gamepadButtonPressed(std::int64_t index, const std::string& name);
bool gamepadButtonReleased(std::int64_t index, const std::string& name);
std::pair<double, double> leftStick(std::int64_t index);
std::pair<double, double> rightStick(std::int64_t index);
double leftTrigger(std::int64_t index);
double rightTrigger(std::int64_t index);
void setGamepadDeadzone(double deadzone);
double gamepadDeadzone();

} // namespace snake::engine
