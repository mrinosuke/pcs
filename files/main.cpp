#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <chrono>
#include <string>

#include "resource.h"
#include "UI.h"
#include "Browser.h"
#include "AdBlock.h"
#include "Downloader.h"
#include "Config.h"

// PC Station - a game launcher with an animated home screen (Play - Work - Create).
// Navigation works with any controller (XInput, DirectInput, PlayStation, Switch, generic),
// keyboard and mouse. There is no controller mapping / virtual pad in this build.

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

ID3D11Device* GetD3D11Device() { return g_pd3dDevice; }

bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static HICON LoadAppIcon(HINSTANCE hInstance, int cx, int cy) {
    HICON icon = (HICON)::LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR);
    if (!icon) icon = ::LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    return icon;
}

// ---------------------------------------------------------------------------
// Borderless fullscreen toggle (F11 / Alt+Enter / Settings)
// ---------------------------------------------------------------------------
static bool g_isFullscreen = false;
static WINDOWPLACEMENT g_prevPlacement = { sizeof(WINDOWPLACEMENT) };
static LONG_PTR g_prevStyle = 0;

static void SetFullscreen(HWND hwnd, bool on) {
    if (on == g_isFullscreen) return;
    if (on) {
        g_prevStyle = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
        ::GetWindowPlacement(hwnd, &g_prevPlacement);
        MONITORINFO mi = { sizeof(mi) };
        if (::GetMonitorInfoW(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            ::SetWindowLongPtrW(hwnd, GWL_STYLE, g_prevStyle & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
            ::SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                           mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                           SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_isFullscreen = true;
        }
    } else {
        ::SetWindowLongPtrW(hwnd, GWL_STYLE, g_prevStyle);
        ::SetWindowPlacement(hwnd, &g_prevPlacement);
        ::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_isFullscreen = false;
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, hInstance, nullptr, nullptr, nullptr, nullptr, L"PCStationWndClass", nullptr };
    wc.hIcon = LoadAppIcon(hInstance, 32, 32);
    wc.hIconSm = LoadAppIcon(hInstance, 16, 16);
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"PC Station",
        WS_OVERLAPPEDWINDOW, 80, 50, 1280, 760, nullptr, nullptr, wc.hInstance, nullptr);

    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ::DragAcceptFiles(hwnd, TRUE);      // drop a game .exe onto the window to add it
    ::ShowWindow(hwnd, nCmdShow);
    ::UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ApplyTheme();

    AppState app;
    app.hwnd = hwnd;
    app.hInstance = hInstance;
    LoadAppFonts(app);

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    EnsureConfigDir();
    InitUI(app);
    if (app.settings.fullscreen) SetFullscreen(hwnd, true);

    ::timeBeginPeriod(1);
    using Clock = std::chrono::steady_clock;
    const auto startTime = Clock::now();
    auto lastFrame = startTime;

    bool done = false;
    while (!done) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        const bool visible = ::IsWindowVisible(hwnd) && !::IsIconic(hwnd);
        if (!visible) {
            app.input.Update(hwnd, false, false);     // keep draining controller hot-plug events
            ::Sleep(50);
            lastFrame = Clock::now();
            continue;
        }

        // While a game is in front, render at a relaxed rate so the launcher stays light.
        const bool foreground = (::GetForegroundWindow() == hwnd);
        auto now = Clock::now();
        double sinceLast = std::chrono::duration<double>(now - lastFrame).count();
        if (!foreground && sinceLast < 0.066) {
            app.input.Update(hwnd, false, false);
            ::Sleep(8);
            continue;
        }
        lastFrame = now;
        float dt = (float)std::min(sinceLast, 0.1);
        float t = (float)std::chrono::duration<double>(now - startTime).count();

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        RenderMainUI(app, dt, t);

        ImGui::Render();
        const float clearColor[4] = { 0.020f, 0.030f, 0.060f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clearColor);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);                  // vsync -> smooth animations

        // requests coming from the UI
        if (app.fullscreenDirty) { app.fullscreenDirty = false; SetFullscreen(hwnd, app.settings.fullscreen); }
        if (app.minimizeRequested) { app.minimizeRequested = false; ::ShowWindow(hwnd, SW_MINIMIZE); }
        if (app.quitRequested) { app.quitRequested = false; ::PostMessage(hwnd, WM_CLOSE, 0, 0); }
    }

    ::timeEndPeriod(1);

    Browser::Shutdown();
    AdBlock::Shutdown();
    Downloader::Shutdown();
    ShutdownUI(app);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}

// -----------------------------------------------------------------------
// D3D11 helpers
// -----------------------------------------------------------------------
bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    HRESULT res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    if (res == DXGI_ERROR_UNSUPPORTED)
        res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
            featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    if (res != S_OK) return false;

    // We handle fullscreen ourselves (borderless) - stop DXGI from hijacking Alt+Enter.
    IDXGIDevice* dxgiDevice = nullptr;
    if (SUCCEEDED(g_pd3dDevice->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) && dxgiDevice) {
        IDXGIAdapter* adapter = nullptr;
        if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) && adapter) {
            IDXGIFactory* factory = nullptr;
            if (SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))) && factory) {
                factory->MakeWindowAssociation(hWnd, DXGI_MWA_NO_ALT_ENTER);
                factory->Release();
            }
            adapter->Release();
        }
        dxgiDevice->Release();
    }

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
    pBackBuffer->Release();
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = 960;
        mmi->ptMinTrackSize.y = 600;
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        UINT count = ::DragQueryFileA(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            char buf[MAX_PATH] = {};
            if (::DragQueryFileA(drop, i, buf, MAX_PATH)) QueueDroppedFile(buf);
        }
        ::DragFinish(drop);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;      // no Alt-menu beep
        break;
    case WM_CLOSE:
        ::DestroyWindow(hWnd);
        return 0;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}
