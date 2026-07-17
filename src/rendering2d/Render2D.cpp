#include "rendering2d/Render2D.h"

#include <chrono>
#include <cmath>
#include <map>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#endif

namespace snake::render2d {

#ifdef _WIN32
namespace {

struct State {
    HWND hwnd = nullptr;
    HDC windowDc = nullptr;
    HDC backDc = nullptr;
    HBITMAP backBitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    int width = 0;
    int height = 0;
    bool closeRequested = false;
    bool classRegistered = false;
    std::map<std::int64_t, HBITMAP> images;
    std::int64_t nextImageId = 1;
    std::chrono::steady_clock::time_point lastFrame = std::chrono::steady_clock::now();
    double delta = 0.0;
};

State& state() {
    static State s;
    return s;
}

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

COLORREF color(std::int64_t r, std::int64_t g, std::int64_t b) {
    return RGB(static_cast<BYTE>(r), static_cast<BYTE>(g), static_cast<BYTE>(b));
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CLOSE:
        state().closeRequested = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        state().hwnd = nullptr;
        state().closeRequested = true;
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

void pumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void releaseBackBuffer() {
    auto& s = state();
    if (s.backDc && s.oldBitmap) {
        SelectObject(s.backDc, s.oldBitmap);
        s.oldBitmap = nullptr;
    }
    if (s.backBitmap) {
        DeleteObject(s.backBitmap);
        s.backBitmap = nullptr;
    }
    if (s.backDc) {
        DeleteDC(s.backDc);
        s.backDc = nullptr;
    }
    if (s.windowDc && s.hwnd) {
        ReleaseDC(s.hwnd, s.windowDc);
        s.windowDc = nullptr;
    }
}

void ensureBackBuffer() {
    auto& s = state();
    if (!s.hwnd || s.backDc) {
        return;
    }
    s.windowDc = GetDC(s.hwnd);
    s.backDc = CreateCompatibleDC(s.windowDc);
    s.backBitmap = CreateCompatibleBitmap(s.windowDc, s.width, s.height);
    s.oldBitmap = SelectObject(s.backDc, s.backBitmap);
    SetBkMode(s.backDc, TRANSPARENT);
}

int keyCode(const std::string& key) {
    if (key == "Left") return VK_LEFT;
    if (key == "Right") return VK_RIGHT;
    if (key == "Up") return VK_UP;
    if (key == "Down") return VK_DOWN;
    if (key == "Space") return VK_SPACE;
    if (key == "Escape") return VK_ESCAPE;
    if (key == "Enter") return VK_RETURN;
    if (key == "Shift") return VK_SHIFT;
    if (key == "Ctrl" || key == "Control") return VK_CONTROL;
    if (key.size() == 1) {
        char c = key[0];
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return static_cast<unsigned char>(c);
    }
    return 0;
}

void updateDelta() {
    auto& s = state();
    const auto now = std::chrono::steady_clock::now();
    s.delta = std::chrono::duration<double>(now - s.lastFrame).count();
    s.lastFrame = now;
}

} // namespace
#endif

bool open(std::int64_t width, std::int64_t height, const std::string& title) {
#ifdef _WIN32
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        return false;
    }
    close();
    auto& s = state();
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!s.classRegistered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = windowProc;
        wc.hInstance = instance;
        wc.lpszClassName = L"SnakeRender2DWindow";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        if (!RegisterClassW(&wc)) {
            return false;
        }
        s.classRegistered = true;
    }

    RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    s.hwnd = CreateWindowExW(0, L"SnakeRender2DWindow", widen(title).c_str(), WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
                             nullptr, nullptr, instance, nullptr);
    if (!s.hwnd) {
        return false;
    }
    s.width = static_cast<int>(width);
    s.height = static_cast<int>(height);
    s.closeRequested = false;
    ShowWindow(s.hwnd, SW_SHOW);
    UpdateWindow(s.hwnd);
    ensureBackBuffer();
    clear(0, 0, 0);
    present();
    s.lastFrame = std::chrono::steady_clock::now();
    s.delta = 0.0;
    return true;
#else
    (void)width; (void)height; (void)title;
    return false;
#endif
}

void setTitle(const std::string& title) {
#ifdef _WIN32
    if (state().hwnd) {
        SetWindowTextW(state().hwnd, widen(title).c_str());
    }
#else
    (void)title;
#endif
}

void clear(std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    HBRUSH brush = CreateSolidBrush(color(r, g, b));
    RECT rect{0, 0, s.width, s.height};
    FillRect(s.backDc, &rect, brush);
    DeleteObject(brush);
#else
    (void)r; (void)g; (void)b;
#endif
}

void rectangle(double x, double y, double w, double h, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    HBRUSH brush = CreateSolidBrush(color(r, g, b));
    HGDIOBJ oldBrush = SelectObject(s.backDc, brush);
    HPEN pen = CreatePen(PS_SOLID, 1, color(r, g, b));
    HGDIOBJ oldPen = SelectObject(s.backDc, pen);
    Rectangle(s.backDc, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)),
              static_cast<int>(std::round(x + w)), static_cast<int>(std::round(y + h)));
    SelectObject(s.backDc, oldPen);
    SelectObject(s.backDc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
#else
    (void)x; (void)y; (void)w; (void)h; (void)r; (void)g; (void)b;
#endif
}

void circle(double x, double y, double radius, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    HBRUSH brush = CreateSolidBrush(color(r, g, b));
    HGDIOBJ oldBrush = SelectObject(s.backDc, brush);
    HPEN pen = CreatePen(PS_SOLID, 1, color(r, g, b));
    HGDIOBJ oldPen = SelectObject(s.backDc, pen);
    Ellipse(s.backDc, static_cast<int>(std::round(x - radius)), static_cast<int>(std::round(y - radius)),
            static_cast<int>(std::round(x + radius)), static_cast<int>(std::round(y + radius)));
    SelectObject(s.backDc, oldPen);
    SelectObject(s.backDc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
#else
    (void)x; (void)y; (void)radius; (void)r; (void)g; (void)b;
#endif
}

void line(double x1, double y1, double x2, double y2, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    HPEN pen = CreatePen(PS_SOLID, 2, color(r, g, b));
    HGDIOBJ oldPen = SelectObject(s.backDc, pen);
    MoveToEx(s.backDc, static_cast<int>(std::round(x1)), static_cast<int>(std::round(y1)), nullptr);
    LineTo(s.backDc, static_cast<int>(std::round(x2)), static_cast<int>(std::round(y2)));
    SelectObject(s.backDc, oldPen);
    DeleteObject(pen);
#else
    (void)x1; (void)y1; (void)x2; (void)y2; (void)r; (void)g; (void)b;
#endif
}

void triangle(double x1, double y1, double x2, double y2, double x3, double y3, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    POINT points[3] = {
        {static_cast<LONG>(std::round(x1)), static_cast<LONG>(std::round(y1))},
        {static_cast<LONG>(std::round(x2)), static_cast<LONG>(std::round(y2))},
        {static_cast<LONG>(std::round(x3)), static_cast<LONG>(std::round(y3))},
    };
    HBRUSH brush = CreateSolidBrush(color(r, g, b));
    HGDIOBJ oldBrush = SelectObject(s.backDc, brush);
    HPEN pen = CreatePen(PS_SOLID, 1, color(r, g, b));
    HGDIOBJ oldPen = SelectObject(s.backDc, pen);
    Polygon(s.backDc, points, 3);
    SelectObject(s.backDc, oldPen);
    SelectObject(s.backDc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
#else
    (void)x1; (void)y1; (void)x2; (void)y2; (void)x3; (void)y3; (void)r; (void)g; (void)b;
#endif
}

void text(double x, double y, const std::string& value, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    if (!s.backDc) return;
    SetTextColor(s.backDc, color(r, g, b));
    const auto wide = widen(value);
    TextOutW(s.backDc, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)), wide.c_str(), static_cast<int>(wide.size()));
#else
    (void)x; (void)y; (void)value; (void)r; (void)g; (void)b;
#endif
}

std::int64_t loadImage(const std::string& path) {
#ifdef _WIN32
    HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(nullptr, widen(path).c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE));
    if (!bitmap) {
        return 0;
    }
    auto& s = state();
    const std::int64_t id = s.nextImageId++;
    s.images[id] = bitmap;
    return id;
#else
    (void)path;
    return 0;
#endif
}

void drawImage(std::int64_t imageId, double x, double y) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    const auto found = s.images.find(imageId);
    if (!s.backDc || found == s.images.end()) return;
    BITMAP bitmap{};
    GetObject(found->second, sizeof(bitmap), &bitmap);
    HDC imageDc = CreateCompatibleDC(s.backDc);
    HGDIOBJ old = SelectObject(imageDc, found->second);
    BitBlt(s.backDc, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)), bitmap.bmWidth, bitmap.bmHeight, imageDc, 0, 0, SRCCOPY);
    SelectObject(imageDc, old);
    DeleteDC(imageDc);
#else
    (void)imageId; (void)x; (void)y;
#endif
}

void present() {
#ifdef _WIN32
    auto& s = state();
    pumpMessages();
    ensureBackBuffer();
    if (s.hwnd && s.windowDc && s.backDc) {
        BitBlt(s.windowDc, 0, 0, s.width, s.height, s.backDc, 0, 0, SRCCOPY);
    }
    updateDelta();
#endif
}

bool isOpen() {
#ifdef _WIN32
    pumpMessages();
    return state().hwnd != nullptr && !state().closeRequested;
#else
    return false;
#endif
}

bool closeRequested() {
#ifdef _WIN32
    pumpMessages();
    return state().closeRequested;
#else
    return true;
#endif
}

void close() {
#ifdef _WIN32
    auto& s = state();
    for (auto& [id, bitmap] : s.images) {
        (void)id;
        DeleteObject(bitmap);
    }
    s.images.clear();
    releaseBackBuffer();
    if (s.hwnd) {
        HWND hwnd = s.hwnd;
        s.hwnd = nullptr;
        DestroyWindow(hwnd);
    }
    s.closeRequested = true;
#endif
}

bool keyDown(const std::string& key) {
#ifdef _WIN32
    pumpMessages();
    const int code = keyCode(key);
    return code != 0 && (GetAsyncKeyState(code) & 0x8000) != 0;
#else
    (void)key;
    return false;
#endif
}

double mouseX() {
#ifdef _WIN32
    POINT point{};
    if (state().hwnd && GetCursorPos(&point)) {
        ScreenToClient(state().hwnd, &point);
        return static_cast<double>(point.x);
    }
#endif
    return 0.0;
}

double mouseY() {
#ifdef _WIN32
    POINT point{};
    if (state().hwnd && GetCursorPos(&point)) {
        ScreenToClient(state().hwnd, &point);
        return static_cast<double>(point.y);
    }
#endif
    return 0.0;
}

bool mouseDown(std::int64_t button) {
#ifdef _WIN32
    int code = VK_LBUTTON;
    if (button == 1) code = VK_RBUTTON;
    if (button == 2) code = VK_MBUTTON;
    return (GetAsyncKeyState(code) & 0x8000) != 0;
#else
    (void)button;
    return false;
#endif
}

double deltaTime() {
#ifdef _WIN32
    return state().delta;
#else
    return 0.0;
#endif
}

} // namespace snake::render2d
