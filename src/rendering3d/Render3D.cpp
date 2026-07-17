#include "rendering3d/Render3D.h"

#include <chrono>
#include <cstring>
#include <cmath>
#include <iterator>

#ifdef _WIN32
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <wrl/client.h>
#include <windows.h>
#endif

namespace snake::render3d {

#ifdef _WIN32
namespace {

using Microsoft::WRL::ComPtr;
using namespace DirectX;

struct Vertex {
    XMFLOAT3 position;
    XMFLOAT3 normal;
};

struct Constants {
    XMMATRIX worldViewProjection;
    XMMATRIX world;
    XMFLOAT4 color;
    XMFLOAT4 lightDirection;
};

struct ObjectState {
    XMFLOAT3 position{0.0f, 0.0f, 0.0f};
    XMFLOAT3 rotation{0.0f, 0.0f, 0.0f};
    XMFLOAT3 scale{1.0f, 1.0f, 1.0f};
    XMFLOAT4 color{0.15f, 0.75f, 0.95f, 1.0f};
};

struct State {
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    bool classRegistered = false;
    bool closeRequested = true;
    double fovDegrees = 70.0;
    XMFLOAT3 lightDirection{-0.4f, -1.0f, 0.6f};
    ObjectState cube;
    bool cubeCreated = false;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapChain;
    ComPtr<ID3D11RenderTargetView> renderTarget;
    ComPtr<ID3D11Texture2D> depthTexture;
    ComPtr<ID3D11DepthStencilView> depthView;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11PixelShader> pixelShader;
    ComPtr<ID3D11InputLayout> inputLayout;
    ComPtr<ID3D11Buffer> vertexBuffer;
    ComPtr<ID3D11Buffer> indexBuffer;
    ComPtr<ID3D11Buffer> constantBuffer;
    UINT indexCount = 0;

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

int keyCode(const std::string& key) {
    if (key == "Left") return VK_LEFT;
    if (key == "Right") return VK_RIGHT;
    if (key == "Up") return VK_UP;
    if (key == "Down") return VK_DOWN;
    if (key == "Space") return VK_SPACE;
    if (key == "Escape") return VK_ESCAPE;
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

bool compileShaders() {
    auto& s = state();
    static const char* shaderSource = R"(
cbuffer SnakeConstants : register(b0)
{
    matrix worldViewProjection;
    matrix world;
    float4 materialColor;
    float4 lightDirection;
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
};

VSOutput vsMain(VSInput input)
{
    VSOutput output;
    output.position = mul(worldViewProjection, float4(input.position, 1.0));
    output.normal = normalize(mul((float3x3)world, input.normal));
    return output;
}

float4 psMain(VSOutput input) : SV_TARGET
{
    float diffuse = saturate(dot(normalize(input.normal), normalize(-lightDirection.xyz)));
    float brightness = 0.22 + diffuse * 0.78;
    return float4(materialColor.rgb * brightness, 1.0);
}
)";

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errors;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG;
#endif
    HRESULT hr = D3DCompile(shaderSource, std::strlen(shaderSource), nullptr, nullptr, nullptr, "vsMain", "vs_4_0",
                            flags, 0, vsBlob.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) return false;
    hr = D3DCompile(shaderSource, std::strlen(shaderSource), nullptr, nullptr, nullptr, "psMain", "ps_4_0",
                    flags, 0, psBlob.GetAddressOf(), errors.ReleaseAndGetAddressOf());
    if (FAILED(hr)) return false;

    hr = s.device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, s.vertexShader.GetAddressOf());
    if (FAILED(hr)) return false;
    hr = s.device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, s.pixelShader.GetAddressOf());
    if (FAILED(hr)) return false;

    D3D11_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    hr = s.device->CreateInputLayout(layout, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), s.inputLayout.GetAddressOf());
    return SUCCEEDED(hr);
}

bool createDepthBuffer() {
    auto& s = state();
    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = static_cast<UINT>(s.width);
    depthDesc.Height = static_cast<UINT>(s.height);
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    HRESULT hr = s.device->CreateTexture2D(&depthDesc, nullptr, s.depthTexture.GetAddressOf());
    if (FAILED(hr)) return false;
    hr = s.device->CreateDepthStencilView(s.depthTexture.Get(), nullptr, s.depthView.GetAddressOf());
    return SUCCEEDED(hr);
}

bool createDeviceResources() {
    auto& s = state();
    DXGI_SWAP_CHAIN_DESC swapDesc{};
    swapDesc.BufferCount = 1;
    swapDesc.BufferDesc.Width = static_cast<UINT>(s.width);
    swapDesc.BufferDesc.Height = static_cast<UINT>(s.height);
    swapDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapDesc.OutputWindow = s.hwnd;
    swapDesc.SampleDesc.Count = 1;
    swapDesc.Windowed = TRUE;

    D3D_FEATURE_LEVEL featureLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL chosen{};
    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                               featureLevels, 3, D3D11_SDK_VERSION, &swapDesc,
                                               s.swapChain.GetAddressOf(), s.device.GetAddressOf(), &chosen,
                                               s.context.GetAddressOf());
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                           featureLevels, 3, D3D11_SDK_VERSION, &swapDesc,
                                           s.swapChain.GetAddressOf(), s.device.GetAddressOf(), &chosen,
                                           s.context.GetAddressOf());
    }
    if (FAILED(hr)) return false;

    ComPtr<ID3D11Texture2D> backBuffer;
    hr = s.swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()));
    if (FAILED(hr)) return false;
    hr = s.device->CreateRenderTargetView(backBuffer.Get(), nullptr, s.renderTarget.GetAddressOf());
    if (FAILED(hr)) return false;
    if (!createDepthBuffer()) return false;

    D3D11_VIEWPORT viewport{};
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    viewport.Width = static_cast<float>(s.width);
    viewport.Height = static_cast<float>(s.height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    s.context->RSSetViewports(1, &viewport);

    if (!compileShaders()) return false;

    D3D11_BUFFER_DESC constantDesc{};
    constantDesc.ByteWidth = sizeof(Constants);
    constantDesc.Usage = D3D11_USAGE_DEFAULT;
    constantDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    hr = s.device->CreateBuffer(&constantDesc, nullptr, s.constantBuffer.GetAddressOf());
    return SUCCEEDED(hr);
}

void releaseResources() {
    auto& s = state();
    s.constantBuffer.Reset();
    s.indexBuffer.Reset();
    s.vertexBuffer.Reset();
    s.inputLayout.Reset();
    s.pixelShader.Reset();
    s.vertexShader.Reset();
    s.depthView.Reset();
    s.depthTexture.Reset();
    s.renderTarget.Reset();
    s.swapChain.Reset();
    s.context.Reset();
    s.device.Reset();
    s.cubeCreated = false;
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
        wc.lpszClassName = L"SnakeRender3DWindow";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (!RegisterClassW(&wc)) {
            return false;
        }
        s.classRegistered = true;
    }
    RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    s.hwnd = CreateWindowExW(0, L"SnakeRender3DWindow", widen(title).c_str(), WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
                             nullptr, nullptr, instance, nullptr);
    if (!s.hwnd) return false;
    s.width = static_cast<int>(width);
    s.height = static_cast<int>(height);
    s.closeRequested = false;
    ShowWindow(s.hwnd, SW_SHOW);
    UpdateWindow(s.hwnd);
    if (!createDeviceResources()) {
        close();
        return false;
    }
    s.lastFrame = std::chrono::steady_clock::now();
    s.delta = 0.0;
    return true;
#else
    (void)width; (void)height; (void)title;
    return false;
#endif
}

bool createScene() {
#ifdef _WIN32
    return state().device != nullptr;
#else
    return false;
#endif
}

std::int64_t createCamera(double fovDegrees) {
#ifdef _WIN32
    state().fovDegrees = fovDegrees <= 1.0 ? 70.0 : fovDegrees;
    return 1;
#else
    (void)fovDegrees;
    return 0;
#endif
}

std::int64_t createCube(double size) {
#ifdef _WIN32
    auto& s = state();
    if (!s.device) return 0;
    const float h = static_cast<float>(size * 0.5);
    Vertex vertices[] = {
        {{-h, -h, -h}, {0, 0, -1}}, {{-h, h, -h}, {0, 0, -1}}, {{h, h, -h}, {0, 0, -1}}, {{h, -h, -h}, {0, 0, -1}},
        {{-h, -h, h}, {0, 0, 1}}, {{h, -h, h}, {0, 0, 1}}, {{h, h, h}, {0, 0, 1}}, {{-h, h, h}, {0, 0, 1}},
        {{-h, h, -h}, {0, 1, 0}}, {{-h, h, h}, {0, 1, 0}}, {{h, h, h}, {0, 1, 0}}, {{h, h, -h}, {0, 1, 0}},
        {{-h, -h, -h}, {0, -1, 0}}, {{h, -h, -h}, {0, -1, 0}}, {{h, -h, h}, {0, -1, 0}}, {{-h, -h, h}, {0, -1, 0}},
        {{-h, -h, -h}, {-1, 0, 0}}, {{-h, -h, h}, {-1, 0, 0}}, {{-h, h, h}, {-1, 0, 0}}, {{-h, h, -h}, {-1, 0, 0}},
        {{h, -h, -h}, {1, 0, 0}}, {{h, h, -h}, {1, 0, 0}}, {{h, h, h}, {1, 0, 0}}, {{h, -h, h}, {1, 0, 0}},
    };
    unsigned short indices[] = {
        0, 1, 2, 0, 2, 3,
        4, 5, 6, 4, 6, 7,
        8, 9, 10, 8, 10, 11,
        12, 13, 14, 12, 14, 15,
        16, 17, 18, 16, 18, 19,
        20, 21, 22, 20, 22, 23,
    };

    D3D11_BUFFER_DESC vertexDesc{};
    vertexDesc.ByteWidth = sizeof(vertices);
    vertexDesc.Usage = D3D11_USAGE_DEFAULT;
    vertexDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vertexData{};
    vertexData.pSysMem = vertices;
    HRESULT hr = s.device->CreateBuffer(&vertexDesc, &vertexData, s.vertexBuffer.ReleaseAndGetAddressOf());
    if (FAILED(hr)) return 0;

    D3D11_BUFFER_DESC indexDesc{};
    indexDesc.ByteWidth = sizeof(indices);
    indexDesc.Usage = D3D11_USAGE_DEFAULT;
    indexDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA indexData{};
    indexData.pSysMem = indices;
    hr = s.device->CreateBuffer(&indexDesc, &indexData, s.indexBuffer.ReleaseAndGetAddressOf());
    if (FAILED(hr)) return 0;
    s.indexCount = static_cast<UINT>(std::size(indices));
    s.cubeCreated = true;
    return 1;
#else
    (void)size;
    return 0;
#endif
}

void setPosition(std::int64_t id, double x, double y, double z) {
#ifdef _WIN32
    if (id == 1) state().cube.position = XMFLOAT3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
#else
    (void)id; (void)x; (void)y; (void)z;
#endif
}

void setRotation(std::int64_t id, double x, double y, double z) {
#ifdef _WIN32
    if (id == 1) state().cube.rotation = XMFLOAT3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
#else
    (void)id; (void)x; (void)y; (void)z;
#endif
}

void setScale(std::int64_t id, double x, double y, double z) {
#ifdef _WIN32
    if (id == 1) state().cube.scale = XMFLOAT3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
#else
    (void)id; (void)x; (void)y; (void)z;
#endif
}

void setMaterialColor(std::int64_t id, std::int64_t r, std::int64_t g, std::int64_t b) {
#ifdef _WIN32
    if (id == 1) {
        state().cube.color = XMFLOAT4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f, 1.0f);
    }
#else
    (void)id; (void)r; (void)g; (void)b;
#endif
}

void setDirectionalLight(double x, double y, double z) {
#ifdef _WIN32
    state().lightDirection = XMFLOAT3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
#else
    (void)x; (void)y; (void)z;
#endif
}

void render() {
#ifdef _WIN32
    auto& s = state();
    pumpMessages();
    if (!s.device || !s.context || !s.swapChain || s.closeRequested) {
        return;
    }
    if (!s.cubeCreated) {
        createCube(1.0);
    }

    const float clearColor[4] = {0.04f, 0.05f, 0.07f, 1.0f};
    s.context->OMSetRenderTargets(1, s.renderTarget.GetAddressOf(), s.depthView.Get());
    s.context->ClearRenderTargetView(s.renderTarget.Get(), clearColor);
    s.context->ClearDepthStencilView(s.depthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

    UINT stride = sizeof(Vertex);
    UINT offset = 0;
    s.context->IASetInputLayout(s.inputLayout.Get());
    s.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    s.context->IASetVertexBuffers(0, 1, s.vertexBuffer.GetAddressOf(), &stride, &offset);
    s.context->IASetIndexBuffer(s.indexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    s.context->VSSetShader(s.vertexShader.Get(), nullptr, 0);
    s.context->PSSetShader(s.pixelShader.Get(), nullptr, 0);

    const auto& cube = s.cube;
    XMMATRIX world =
        XMMatrixScaling(cube.scale.x, cube.scale.y, cube.scale.z) *
        XMMatrixRotationRollPitchYaw(cube.rotation.x, cube.rotation.y, cube.rotation.z) *
        XMMatrixTranslation(cube.position.x, cube.position.y, cube.position.z);
    XMMATRIX view = XMMatrixLookAtLH(XMVectorSet(0.0f, 0.0f, -4.5f, 1.0f), XMVectorZero(), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    XMMATRIX projection = XMMatrixPerspectiveFovLH(XMConvertToRadians(static_cast<float>(s.fovDegrees)),
                                                   static_cast<float>(s.width) / static_cast<float>(s.height), 0.1f, 100.0f);

    Constants constants{};
    constants.worldViewProjection = XMMatrixTranspose(world * view * projection);
    constants.world = XMMatrixTranspose(world);
    constants.color = cube.color;
    constants.lightDirection = XMFLOAT4(s.lightDirection.x, s.lightDirection.y, s.lightDirection.z, 0.0f);
    s.context->UpdateSubresource(s.constantBuffer.Get(), 0, nullptr, &constants, 0, 0);
    s.context->VSSetConstantBuffers(0, 1, s.constantBuffer.GetAddressOf());
    s.context->PSSetConstantBuffers(0, 1, s.constantBuffer.GetAddressOf());

    s.context->DrawIndexed(s.indexCount, 0, 0);
    s.swapChain->Present(1, 0);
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
    releaseResources();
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

double deltaTime() {
#ifdef _WIN32
    return state().delta;
#else
    return 0.0;
#endif
}

} // namespace snake::render3d
