// CS MemViz: the window, DirectX 11 and the main loop.
// memviz_app.h has what the app does, memviz_ui.h has what is on the screen.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX // g++ already defines it
#define NOMINMAX
#endif

#include <windows.h>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "memviz_app.h"
#include "memviz_ui.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi.h>
#include <shellapi.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")

static const wchar_t* const WINDOW_CLASS = L"CS MemViz";

// DIRECTX 11 GLOBALS
static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

// Filled by WndProc, used by the main loop.
static std::vector<std::filesystem::path> g_droppedFiles;
static float g_newDpiScale = 0.0f;   // the window moved to a screen with another DPI

bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// On Windows 11 the title bar continues the blue of the app. Older versions ignore this.
static void ColorTitleBar(HWND hwnd)
{
    const COLORREF fill = COVER & 0xFFFFFF, text = WHITE & 0xFFFFFF; // the same byte order, without alpha
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &fill, sizeof(fill));
    DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
}

static HWND OpenAppWindow(HINSTANCE instance)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = WINDOW_CLASS;
    // icon 1 of memviz.rc, large for Alt+Tab and the taskbar, small for the title bar
    const auto loadIcon = [&](int width, int height) {
        return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(width), GetSystemMetrics(height), 0));
    };
    wc.hIcon = loadIcon(SM_CXICON, SM_CYICON);
    wc.hIconSm = loadIcon(SM_CXSMICON, SM_CYSMICON);
    if (!RegisterClassExW(&wc)) return nullptr;

    // in the middle of the screen, and never larger than it
    const POINT corner = { 0, 0 };
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(corner, MONITOR_DEFAULTTOPRIMARY));
    RECT screen = { 0, 0, 1280, 800 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &screen, 0);
    const int screenW = screen.right - screen.left, screenH = screen.bottom - screen.top;
    const int width = std::min(static_cast<int>(1360 * scale), screenW), height = std::min(static_cast<int>(860 * scale), screenH);

    HWND hwnd = CreateWindowW(WINDOW_CLASS, L"CS MemViz", WS_OVERLAPPEDWINDOW, screen.left + (screenW - width) / 2,
                              screen.top + (screenH - height) / 2, width, height, nullptr, nullptr, instance, nullptr);
    if (hwnd) {
        ColorTitleBar(hwnd);
        DragAcceptFiles(hwnd, TRUE);
    }
    return hwnd;
}

static bool StartImGui(HWND hwnd)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr; // there are no window positions to remember
    LoadFonts();
    ApplyTheme(ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd));

    if (!ImGui_ImplWin32_Init(hwnd)) return false;
    if (ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext)) return true;
    ImGui_ImplWin32_Shutdown();
    return false;
}

// Returns false when the window was closed.
static bool HandleMessages(int* framesLeft)
{
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_QUIT) return false;
        *framesLeft = 5; // ImGui needs a few frames to react to a click
    }
    return true;
}

static void DrawFrame(App& app)
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    DrawWindow(app);
    ImGui::Render();

    g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr); // the app covers all of it, so no clear
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_pSwapChain->Present(1, 0); // waits for the screen
}

// CS_MemViz.exe list.c does the same as dropping list.c on the window.
static void TakeCommandLine()
{
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; i < count; ++i) g_droppedFiles.push_back(args[i]);
    LocalFree(args);
}

// Draws only when something happens: after a message, while the paper glides, and
// otherwise once a second to look for new runs.
static void MainLoop(HWND hwnd)
{
    App app;
    TakeCommandLine();
    int framesLeft = 5;
    while (HandleMessages(&framesLeft)) {
        if (!g_droppedFiles.empty()) {
            app.OpenFiles(g_droppedFiles);
            g_droppedFiles.clear();
        }
        if (g_newDpiScale > 0) {
            ApplyTheme(g_newDpiScale);
            g_newDpiScale = 0;
        }

        app.Update();
        const bool visible = !IsIconic(hwnd);
        if (visible) DrawFrame(app);

        if (framesLeft > 0) --framesLeft;
        const bool gliding = visible && app.open.CurrentView().Moving();
        if (!visible || (framesLeft == 0 && !gliding))
            MsgWaitForMultipleObjectsEx(0, nullptr, app.Busy() ? 100 : 1000, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

int main()
{
    ImGui_ImplWin32_EnableDpiAwareness();
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const HWND hwnd = OpenAppWindow(instance);
    if (hwnd == nullptr) return 1;

    bool ok = CreateDeviceD3D(hwnd);
    if (ok) {
        ShowWindow(hwnd, SW_SHOWDEFAULT);
        UpdateWindow(hwnd);
        ok = StartImGui(hwnd);
        if (ok) {
            MainLoop(hwnd);
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplWin32_Shutdown();
        }
        ImGui::DestroyContext();
    }

    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassW(WINDOW_CLASS, instance);
    return ok ? 0 : 1;
}

// ---------------------------------------------------------------- DirectX 11

//device and swap change
bool CreateDeviceD3D(HWND hWnd)
{
    DXGI_SWAP_CHAIN_DESC sd = {};

    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0
    };
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createDeviceFlags,
        featureLevelArray,
        2,
        D3D11_SDK_VERSION,
        &sd,
        &g_pSwapChain,
        &g_pd3dDevice,
        &featureLevel,
        &g_pd3dDeviceContext
    );

    // Retry with the software renderer if hardware is unsupported.
    if (res == DXGI_ERROR_UNSUPPORTED) {

        res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    }

    if (FAILED(res)) {
        return false;
    }

    CreateRenderTarget();

    if (g_mainRenderTargetView == nullptr) {
        CleanupDeviceD3D();
        return false;
    }

    return true;
}

//dir  cleanup dev
void CleanupDeviceD3D()
{
    CleanupRenderTarget();

    if (g_pSwapChain) {
        g_pSwapChain->Release();
        g_pSwapChain = nullptr;
    }

    if (g_pd3dDeviceContext) {
        g_pd3dDeviceContext->Release();
        g_pd3dDeviceContext = nullptr;
    }

    if (g_pd3dDevice) {
        g_pd3dDevice->Release();
        g_pd3dDevice = nullptr;
    }
}

//dir  create render target
void CreateRenderTarget()
{
    if (g_pSwapChain == nullptr || g_pd3dDevice == nullptr) {
        return;
    }

    ID3D11Texture2D* pBackBuffer = nullptr;

    HRESULT hr = g_pSwapChain->GetBuffer(
        0,
        IID_PPV_ARGS(&pBackBuffer)
    );

    if (FAILED(hr) || pBackBuffer == nullptr) {
        return;
    }

    hr = g_pd3dDevice->CreateRenderTargetView(
        pBackBuffer,
        nullptr,
        &g_mainRenderTargetView
    );

    pBackBuffer->Release();

    if (FAILED(hr)) {
        g_mainRenderTargetView = nullptr;
    }
}

// same here but with the func above but i clean up
void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

// ---------------------------------------------------------------- messages

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static void ResizeSwapChain(UINT width, UINT height)
{
    if (g_pd3dDevice == nullptr || width == 0 || height == 0) return;
    CleanupRenderTarget();
    if (SUCCEEDED(g_pSwapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0)))
        CreateRenderTarget();
}

static void TakeDroppedFiles(HDROP drop)
{
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
        std::wstring path(DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
        path.resize(DragQueryFileW(drop, i, &path[0], static_cast<UINT>(path.size())));
        g_droppedFiles.push_back(path);
    }
    DragFinish(drop);
}

//msg handler
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) ResizeSwapChain(LOWORD(lParam), HIWORD(lParam));
        return 0;

    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = { 860, 560 };
        return 0;

    case WM_DPICHANGED: {
        g_newDpiScale = LOWORD(wParam) / 96.0f;
        const RECT* r = reinterpret_cast<const RECT*>(lParam); // Windows suggests the new size
        SetWindowPos(hWnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_DROPFILES:
        TakeDroppedFiles(reinterpret_cast<HDROP>(wParam));
        return 0;

    case WM_SYSCOMMAND:
        // disable the alt application menu.
        if ((wParam & 0xFFF0) == SC_KEYMENU)
            return 0;
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}
