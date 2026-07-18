#include "rendering2d/Render2D.h"

#include "engine/FrameRuntime.h"

#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>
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
    ULONG_PTR gdiplusToken = 0;
    std::map<std::int64_t, std::unique_ptr<Gdiplus::Bitmap>> images;
    std::unordered_map<std::string, std::int64_t> imageCache;
    struct FontResource {
        std::unique_ptr<Gdiplus::PrivateFontCollection> collection;
        float pixelSize = 16.0f;
    };
    std::map<std::int64_t, FontResource> fonts;
    std::unordered_map<std::string, std::int64_t> fontCache;
    std::int64_t nextImageId = 1;
    std::int64_t nextFontId = 1;
    std::chrono::steady_clock::time_point lastFrame = std::chrono::steady_clock::now();
    double delta = 0.0;
};

State& state() {
    static State s;
    return s;
}

bool ensureGdiplus() {
    auto& s = state();
    if (s.gdiplusToken != 0) return true;
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&s.gdiplusToken, &input, nullptr) == Gdiplus::Ok;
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
    case WM_MOUSEWHEEL:
        engine::recordMouseWheel(static_cast<double>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA);
        return 0;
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
    engine::resetFrameState(s.hwnd);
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
    return loadTexture(path);
}

std::int64_t loadTexture(const std::string& path) {
#ifdef _WIN32
    auto& s = state();
    const auto cached = s.imageCache.find(path);
    if (cached != s.imageCache.end()) return cached->second;
    if (!ensureGdiplus()) return 0;
    Gdiplus::Bitmap source(widen(path).c_str());
    if (source.GetLastStatus() != Gdiplus::Ok || source.GetWidth() == 0 || source.GetHeight() == 0) return 0;
    auto bitmap = std::make_unique<Gdiplus::Bitmap>(source.GetWidth(), source.GetHeight(), PixelFormat32bppARGB);
    Gdiplus::Graphics copy(bitmap.get());
    if (copy.DrawImage(&source, 0, 0, source.GetWidth(), source.GetHeight()) != Gdiplus::Ok) return 0;
    const std::int64_t id = s.nextImageId++;
    s.images[id] = std::move(bitmap);
    s.imageCache[path] = id;
    return id;
#else
    (void)path;
    return 0;
#endif
}

void drawImage(std::int64_t imageId, double x, double y) {
    drawSprite(imageId, x, y);
}

void drawSprite(std::int64_t textureId, double x, double y, const SpriteOptions& options) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    const auto found = s.images.find(textureId);
    if (!s.backDc || found == s.images.end()) return;
    auto& bitmap = *found->second;
    const double sourceWidth = options.sourceWidth > 0.0 ? options.sourceWidth : static_cast<double>(bitmap.GetWidth());
    const double sourceHeight = options.sourceHeight > 0.0 ? options.sourceHeight : static_cast<double>(bitmap.GetHeight());
    const double width = options.width > 0.0 ? options.width : sourceWidth;
    const double height = options.height > 0.0 ? options.height : sourceHeight;

    Gdiplus::Graphics graphics(s.backDc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    const auto saved = graphics.Save();
    graphics.TranslateTransform(static_cast<Gdiplus::REAL>(x), static_cast<Gdiplus::REAL>(y));
    if (options.rotationDegrees != 0.0) {
        graphics.RotateTransform(static_cast<Gdiplus::REAL>(options.rotationDegrees));
    }
    graphics.TranslateTransform(static_cast<Gdiplus::REAL>(-options.originX), static_cast<Gdiplus::REAL>(-options.originY));

    const float red = static_cast<float>(options.tintR) / 255.0f;
    const float green = static_cast<float>(options.tintG) / 255.0f;
    const float blue = static_cast<float>(options.tintB) / 255.0f;
    const float alpha = static_cast<float>(options.tintA) / 255.0f;
    Gdiplus::ColorMatrix matrix = {
        red, 0, 0, 0, 0,
        0, green, 0, 0, 0,
        0, 0, blue, 0, 0,
        0, 0, 0, alpha, 0,
        0, 0, 0, 0, 1,
    };
    Gdiplus::ImageAttributes attributes;
    attributes.SetColorMatrix(&matrix);
    const Gdiplus::RectF destination(0.0f, 0.0f, static_cast<Gdiplus::REAL>(width), static_cast<Gdiplus::REAL>(height));
    graphics.DrawImage(&bitmap, destination,
                       static_cast<Gdiplus::REAL>(options.sourceX), static_cast<Gdiplus::REAL>(options.sourceY),
                       static_cast<Gdiplus::REAL>(sourceWidth), static_cast<Gdiplus::REAL>(sourceHeight),
                       Gdiplus::UnitPixel, &attributes);
    graphics.Restore(saved);
#else
    (void)textureId; (void)x; (void)y; (void)options;
#endif
}

std::int64_t loadFont(const std::string& path, std::int64_t pixelSize) {
#ifdef _WIN32
    if (pixelSize <= 0 || !ensureGdiplus()) return 0;
    auto& s = state();
    const std::string key = path + ":" + std::to_string(pixelSize);
    const auto cached = s.fontCache.find(key);
    if (cached != s.fontCache.end()) return cached->second;
    auto collection = std::make_unique<Gdiplus::PrivateFontCollection>();
    if (collection->AddFontFile(widen(path).c_str()) != Gdiplus::Ok || collection->GetFamilyCount() < 1) return 0;
    const std::int64_t id = s.nextFontId++;
    s.fonts.emplace(id, State::FontResource{std::move(collection), static_cast<float>(pixelSize)});
    s.fontCache[key] = id;
    return id;
#else
    (void)path; (void)pixelSize;
    return 0;
#endif
}

void drawText(std::int64_t fontId, const std::string& value, double x, double y,
              std::int64_t r, std::int64_t g, std::int64_t b, std::int64_t a) {
#ifdef _WIN32
    auto& s = state();
    ensureBackBuffer();
    const auto found = s.fonts.find(fontId);
    if (!s.backDc || found == s.fonts.end()) return;
    Gdiplus::FontFamily family;
    int count = 0;
    if (found->second.collection->GetFamilies(1, &family, &count) != Gdiplus::Ok || count == 0) return;
    Gdiplus::Font font(&family, found->second.pixelSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Graphics graphics(s.backDc);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    Gdiplus::SolidBrush brush(Gdiplus::Color(static_cast<BYTE>(a), static_cast<BYTE>(r), static_cast<BYTE>(g), static_cast<BYTE>(b)));
    const auto wide = widen(value);
    graphics.DrawString(wide.c_str(), static_cast<INT>(wide.size()), &font,
                        Gdiplus::PointF(static_cast<Gdiplus::REAL>(x), static_cast<Gdiplus::REAL>(y)), &brush);
#else
    (void)fontId; (void)value; (void)x; (void)y; (void)r; (void)g; (void)b; (void)a;
#endif
}

std::pair<double, double> measureText(std::int64_t fontId, const std::string& value) {
#ifdef _WIN32
    auto& s = state();
    const auto found = s.fonts.find(fontId);
    if (found == s.fonts.end()) return {0.0, 0.0};
    Gdiplus::FontFamily family;
    int count = 0;
    if (found->second.collection->GetFamilies(1, &family, &count) != Gdiplus::Ok || count == 0) return {0.0, 0.0};
    Gdiplus::Font font(&family, found->second.pixelSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Bitmap surface(1, 1, PixelFormat32bppARGB);
    Gdiplus::Graphics graphics(&surface);
    const auto wide = widen(value);
    Gdiplus::RectF bounds;
    graphics.MeasureString(wide.c_str(), static_cast<INT>(wide.size()), &font, Gdiplus::PointF(0.0f, 0.0f), &bounds);
    return {static_cast<double>(bounds.Width), static_cast<double>(bounds.Height)};
#else
    (void)fontId; (void)value;
    return {0.0, 0.0};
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
    engine::updateFrame(s.hwnd);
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
    s.images.clear();
    s.imageCache.clear();
    s.fonts.clear();
    s.fontCache.clear();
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
    return engine::keyDown(key);
}

double mouseX() {
    return engine::mousePosition().first;
}

double mouseY() {
    return engine::mousePosition().second;
}

bool mouseDown(std::int64_t button) {
    if (button == 0) return engine::mouseDown("Left");
    if (button == 1) return engine::mouseDown("Right");
    if (button == 2) return engine::mouseDown("Middle");
    return false;
}

double deltaTime() {
    return engine::deltaTime();
}

} // namespace snake::render2d
