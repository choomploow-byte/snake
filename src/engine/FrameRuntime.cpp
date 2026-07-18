#include "engine/FrameRuntime.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>

#ifdef _WIN32
#include <windows.h>
#include <Xinput.h>
#endif

namespace snake::engine {

namespace {

using Clock = std::chrono::steady_clock;

struct State {
    void* nativeWindow = nullptr;
    Clock::time_point lastFrame = Clock::now();
    double delta = 0.0;
    double maxDelta = 0.1;
    double wheelPending = 0.0;
    double wheel = 0.0;
    double deadzone = 0.18;
    bool initialized = false;
    std::array<bool, 256> keys{};
    std::array<bool, 256> previousKeys{};
    std::array<bool, 3> mouse{};
    std::array<bool, 3> previousMouse{};
#ifdef _WIN32
    std::array<XINPUT_STATE, XUSER_MAX_COUNT> gamepads{};
    std::array<XINPUT_STATE, XUSER_MAX_COUNT> previousGamepads{};
    std::array<bool, XUSER_MAX_COUNT> connected{};
    std::array<bool, XUSER_MAX_COUNT> previousConnected{};
#endif
};

State& state() {
    static State value;
    return value;
}

#ifdef _WIN32
const std::map<std::string, int>& keyMap() {
    static const std::map<std::string, int> values = [] {
        std::map<std::string, int> result = {
            {"Backspace", VK_BACK}, {"Tab", VK_TAB}, {"Enter", VK_RETURN}, {"Shift", VK_SHIFT},
            {"Control", VK_CONTROL}, {"Alt", VK_MENU}, {"Escape", VK_ESCAPE}, {"Space", VK_SPACE},
            {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"End", VK_END}, {"Home", VK_HOME},
            {"Left", VK_LEFT}, {"Up", VK_UP}, {"Right", VK_RIGHT}, {"Down", VK_DOWN},
            {"Insert", VK_INSERT}, {"Delete", VK_DELETE},
        };
        for (char value = 'A'; value <= 'Z'; ++value) result[std::string(1, value)] = value;
        for (char value = '0'; value <= '9'; ++value) result[std::string(1, value)] = value;
        for (int value = 1; value <= 12; ++value) result["F" + std::to_string(value)] = VK_F1 + value - 1;
        return result;
    }();
    return values;
}

const std::map<std::string, int>& mouseMap() {
    static const std::map<std::string, int> values = {
        {"Left", 0}, {"Right", 1}, {"Middle", 2},
    };
    return values;
}

const std::map<std::string, WORD>& gamepadMap() {
    static const std::map<std::string, WORD> values = {
        {"DpadUp", XINPUT_GAMEPAD_DPAD_UP}, {"DpadDown", XINPUT_GAMEPAD_DPAD_DOWN},
        {"DpadLeft", XINPUT_GAMEPAD_DPAD_LEFT}, {"DpadRight", XINPUT_GAMEPAD_DPAD_RIGHT},
        {"Start", XINPUT_GAMEPAD_START}, {"Back", XINPUT_GAMEPAD_BACK},
        {"LeftThumb", XINPUT_GAMEPAD_LEFT_THUMB}, {"RightThumb", XINPUT_GAMEPAD_RIGHT_THUMB},
        {"LeftShoulder", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"RightShoulder", XINPUT_GAMEPAD_RIGHT_SHOULDER},
        {"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B}, {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
    };
    return values;
}

int virtualKey(const std::string& name) {
    const auto found = keyMap().find(name);
    return found == keyMap().end() ? 0 : found->second;
}

WORD gamepadMask(const std::string& name) {
    const auto found = gamepadMap().find(name);
    return found == gamepadMap().end() ? 0 : found->second;
}

bool validGamepadIndex(std::int64_t index) {
    return index >= 0 && index < static_cast<std::int64_t>(XUSER_MAX_COUNT);
}

double normalizeAxis(SHORT value, double deadzone) {
    const double normalized = value < 0 ? static_cast<double>(value) / 32768.0
                                        : static_cast<double>(value) / 32767.0;
    const double magnitude = std::abs(normalized);
    if (magnitude <= deadzone) return 0.0;
    return std::copysign((magnitude - deadzone) / (1.0 - deadzone), normalized);
}
#endif

template <typename Map>
std::vector<std::string> namesFromMap(const Map& values) {
    std::vector<std::string> result;
    result.reserve(values.size());
    for (const auto& [name, value] : values) {
        (void)value;
        result.push_back(name);
    }
    return result;
}

} // namespace

void resetFrameState(void* nativeWindow) {
    auto& s = state();
    s.nativeWindow = nativeWindow;
    s.lastFrame = Clock::now();
    s.delta = 0.0;
    s.wheel = 0.0;
    s.wheelPending = 0.0;
    s.initialized = false;
    updateFrame(nativeWindow);
    s.delta = 0.0;
}

void updateFrame(void* nativeWindow) {
    auto& s = state();
    s.nativeWindow = nativeWindow ? nativeWindow : s.nativeWindow;
    s.previousKeys = s.keys;
    s.previousMouse = s.mouse;
#ifdef _WIN32
    s.previousGamepads = s.gamepads;
    s.previousConnected = s.connected;
    for (const auto& [name, code] : keyMap()) {
        (void)name;
        s.keys[static_cast<std::size_t>(code)] = (GetAsyncKeyState(code) & 0x8000) != 0;
    }
    s.mouse[0] = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    s.mouse[1] = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    s.mouse[2] = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
    for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
        XINPUT_STATE next{};
        const bool connected = XInputGetState(index, &next) == ERROR_SUCCESS;
        s.connected[index] = connected;
        s.gamepads[index] = connected ? next : XINPUT_STATE{};
    }
#endif
    const auto now = Clock::now();
    s.delta = std::min(std::chrono::duration<double>(now - s.lastFrame).count(), s.maxDelta);
    s.lastFrame = now;
    s.wheel = s.wheelPending;
    s.wheelPending = 0.0;
    if (!s.initialized) {
        s.previousKeys = s.keys;
        s.previousMouse = s.mouse;
#ifdef _WIN32
        s.previousGamepads = s.gamepads;
        s.previousConnected = s.connected;
#endif
        s.initialized = true;
    }
}

void recordMouseWheel(double steps) {
    state().wheelPending += steps;
}

double deltaTime() { return state().delta; }

void setMaximumDelta(double seconds) {
    state().maxDelta = seconds;
}

double maximumDelta() { return state().maxDelta; }

bool isValidKey(const std::string& name) {
#ifdef _WIN32
    return keyMap().contains(name);
#else
    (void)name;
    return false;
#endif
}

std::vector<std::string> keyNames() {
#ifdef _WIN32
    return namesFromMap(keyMap());
#else
    return {};
#endif
}

bool keyDown(const std::string& name) {
#ifdef _WIN32
    const int code = virtualKey(name);
    return code != 0 && state().keys[static_cast<std::size_t>(code)];
#else
    (void)name;
    return false;
#endif
}

bool keyPressed(const std::string& name) {
#ifdef _WIN32
    const int code = virtualKey(name);
    return code != 0 && state().keys[static_cast<std::size_t>(code)] && !state().previousKeys[static_cast<std::size_t>(code)];
#else
    (void)name;
    return false;
#endif
}

bool keyReleased(const std::string& name) {
#ifdef _WIN32
    const int code = virtualKey(name);
    return code != 0 && !state().keys[static_cast<std::size_t>(code)] && state().previousKeys[static_cast<std::size_t>(code)];
#else
    (void)name;
    return false;
#endif
}

bool isValidMouseButton(const std::string& name) {
#ifdef _WIN32
    return mouseMap().contains(name);
#else
    (void)name;
    return false;
#endif
}

std::vector<std::string> mouseButtonNames() {
#ifdef _WIN32
    return namesFromMap(mouseMap());
#else
    return {};
#endif
}

bool mouseDown(const std::string& name) {
#ifdef _WIN32
    const auto found = mouseMap().find(name);
    return found != mouseMap().end() && state().mouse[static_cast<std::size_t>(found->second)];
#else
    (void)name;
    return false;
#endif
}

bool mousePressed(const std::string& name) {
#ifdef _WIN32
    const auto found = mouseMap().find(name);
    if (found == mouseMap().end()) return false;
    const auto index = static_cast<std::size_t>(found->second);
    return state().mouse[index] && !state().previousMouse[index];
#else
    (void)name;
    return false;
#endif
}

bool mouseReleased(const std::string& name) {
#ifdef _WIN32
    const auto found = mouseMap().find(name);
    if (found == mouseMap().end()) return false;
    const auto index = static_cast<std::size_t>(found->second);
    return !state().mouse[index] && state().previousMouse[index];
#else
    (void)name;
    return false;
#endif
}

std::pair<double, double> mousePosition() {
#ifdef _WIN32
    POINT point{};
    HWND window = static_cast<HWND>(state().nativeWindow);
    if (window && GetCursorPos(&point)) {
        ScreenToClient(window, &point);
        return {static_cast<double>(point.x), static_cast<double>(point.y)};
    }
#endif
    return {0.0, 0.0};
}

double mouseWheel() { return state().wheel; }

bool isGamepadConnected(std::int64_t index) {
#ifdef _WIN32
    return validGamepadIndex(index) && state().connected[static_cast<std::size_t>(index)];
#else
    (void)index;
    return false;
#endif
}

bool isValidGamepadButton(const std::string& name) {
#ifdef _WIN32
    return gamepadMap().contains(name);
#else
    (void)name;
    return false;
#endif
}

std::vector<std::string> gamepadButtonNames() {
#ifdef _WIN32
    return namesFromMap(gamepadMap());
#else
    return {};
#endif
}

bool gamepadButtonDown(std::int64_t index, const std::string& name) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return false;
    return (state().gamepads[static_cast<std::size_t>(index)].Gamepad.wButtons & gamepadMask(name)) != 0;
#else
    (void)index; (void)name;
    return false;
#endif
}

bool gamepadButtonPressed(std::int64_t index, const std::string& name) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return false;
    const WORD mask = gamepadMask(name);
    const auto slot = static_cast<std::size_t>(index);
    return (state().gamepads[slot].Gamepad.wButtons & mask) != 0 &&
           (state().previousGamepads[slot].Gamepad.wButtons & mask) == 0;
#else
    (void)index; (void)name;
    return false;
#endif
}

bool gamepadButtonReleased(std::int64_t index, const std::string& name) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !state().previousConnected[static_cast<std::size_t>(index)]) return false;
    const WORD mask = gamepadMask(name);
    const auto slot = static_cast<std::size_t>(index);
    return (state().gamepads[slot].Gamepad.wButtons & mask) == 0 &&
           (state().previousGamepads[slot].Gamepad.wButtons & mask) != 0;
#else
    (void)index; (void)name;
    return false;
#endif
}

std::pair<double, double> leftStick(std::int64_t index) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return {0.0, 0.0};
    const auto& pad = state().gamepads[static_cast<std::size_t>(index)].Gamepad;
    return {normalizeAxis(pad.sThumbLX, state().deadzone), normalizeAxis(pad.sThumbLY, state().deadzone)};
#else
    (void)index;
    return {0.0, 0.0};
#endif
}

std::pair<double, double> rightStick(std::int64_t index) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return {0.0, 0.0};
    const auto& pad = state().gamepads[static_cast<std::size_t>(index)].Gamepad;
    return {normalizeAxis(pad.sThumbRX, state().deadzone), normalizeAxis(pad.sThumbRY, state().deadzone)};
#else
    (void)index;
    return {0.0, 0.0};
#endif
}

double leftTrigger(std::int64_t index) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return 0.0;
    return static_cast<double>(state().gamepads[static_cast<std::size_t>(index)].Gamepad.bLeftTrigger) / 255.0;
#else
    (void)index;
    return 0.0;
#endif
}

double rightTrigger(std::int64_t index) {
#ifdef _WIN32
    if (!validGamepadIndex(index) || !isGamepadConnected(index)) return 0.0;
    return static_cast<double>(state().gamepads[static_cast<std::size_t>(index)].Gamepad.bRightTrigger) / 255.0;
#else
    (void)index;
    return 0.0;
#endif
}

void setGamepadDeadzone(double deadzone) { state().deadzone = deadzone; }
double gamepadDeadzone() { return state().deadzone; }

} // namespace snake::engine
