#include "Browser.h"
#include "AdBlock.h"
#include "Downloader.h"
#include "Config.h"
#include <fstream>
#include <atomic>
#include <windows.h>
#include <string>
#include <vector>
#include <utility>
#include <cmath>

// WebView2 COM interfaces (header-only; the loader itself is loaded at runtime
// from WebView2Loader.dll, so no MSVC import library is needed and the MinGW
// build keeps working).
#include <WebView2.h>

namespace {

typedef HRESULT(STDAPICALLTYPE* CreateEnvFn)(
    PCWSTR browserExecutableFolder, PCWSTR userDataFolder,
    ICoreWebView2EnvironmentOptions* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* createdHandler);

HWND      g_hwnd = nullptr;
HMODULE   g_loaderDll = nullptr;
bool      g_loaderTried = false;

ICoreWebView2Environment* g_env = nullptr;
bool        g_creatingEnv = false;

// One browser tab: its own controller + webview inside the same window.
struct Tab {
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2*           webview = nullptr;
    bool        creating = false;
    std::string homeUrl;
    std::string pendingUrl;
    std::string url;      // last known URL (SourceChanged)
    std::string title;    // page title (DocumentTitleChanged)
};
std::vector<Tab*> g_tabs;
bool g_chromeBackend = false;
bool g_restoreTabs = true;
bool g_restored = false;   // tab session restored (once per app run)
int               g_active = -1;

bool        g_open = false;
bool        g_failed = false;
std::string g_userDataDir;
RECT        g_bounds = { 0, 0, 0, 0 };
bool        g_boundsSet = false;

// Pending "a page started a download" notifications for the UI.
std::vector<std::pair<std::string, int>> g_dlEvents;

void QueueDownloadEvent(const std::string& label, int kind) {
    if (g_dlEvents.size() < 8) g_dlEvents.push_back({ label, kind });
}

Tab* CurTab() {
    return (g_active >= 0 && g_active < (int)g_tabs.size()) ? g_tabs[g_active] : nullptr;
}
ICoreWebView2* ActiveWV() {
    Tab* t = CurTab();
    return t ? t->webview : nullptr;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)std::max(n, 0), L'\0');
    if (n > 0) ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}

CreateEnvFn LoadLoader() {
    if (g_loaderTried) return g_loaderDll ? (CreateEnvFn)::GetProcAddress(g_loaderDll, "CreateCoreWebView2EnvironmentWithOptions") : nullptr;
    g_loaderTried = true;
    // Prefer the DLL shipped next to the exe.
    char exe[MAX_PATH] = {};
    if (::GetModuleFileNameA(nullptr, exe, MAX_PATH)) {
        std::string p(exe);
        size_t slash = p.find_last_of("\\/");
        if (slash != std::string::npos) {
            p = p.substr(0, slash) + "\\WebView2Loader.dll";
            g_loaderDll = ::LoadLibraryA(p.c_str());
        }
    }
    if (!g_loaderDll) g_loaderDll = ::LoadLibraryA("WebView2Loader.dll");
    if (!g_loaderDll) return nullptr;
    return (CreateEnvFn)::GetProcAddress(g_loaderDll, "CreateCoreWebView2EnvironmentWithOptions");
}

void ApplyBounds() {
    Tab* t = CurTab();
    if (t && t->controller && g_boundsSet) t->controller->put_Bounds(g_bounds);
}

void DoNavigate(Tab* t) {
    if (t && t->webview && !t->pendingUrl.empty()) {
        t->webview->Navigate(Wide(t->pendingUrl).c_str());
        t->pendingUrl.clear();
    }
}

#include "BrowserEngine.inc"

// --- COM completion handlers (UI thread only, so plain refcounts are fine) ---
class ControllerHandler : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
    ULONG m_ref = 1;
    Tab*  m_tab;
public:
    explicit ControllerHandler(Tab* tab) : m_tab(tab) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller* controller) override {
        m_tab->creating = false;
        if (FAILED(result) || !controller) { g_failed = true; return S_OK; }
        m_tab->controller = controller;
        m_tab->controller->AddRef();
        m_tab->controller->get_CoreWebView2(&m_tab->webview);
        SetupWebView(m_tab);
        bool isActive = (m_tab == CurTab());
        if (isActive) ApplyBounds();
        m_tab->controller->put_IsVisible(isActive && g_open ? TRUE : FALSE);
        DoNavigate(m_tab);
        if (isActive && g_open) Browser::Focus();
        return S_OK;
    }
};

void CreateControllerFor(Tab* tab) {
    if (!g_env || !tab || tab->controller || tab->creating) return;
    tab->creating = true;
    auto* handler = new ControllerHandler(tab);
    HRESULT hr = g_env->CreateCoreWebView2Controller(g_hwnd, handler);
    handler->Release();
    if (FAILED(hr)) { tab->creating = false; g_failed = true; }
}

class EnvHandler : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
    ULONG m_ref = 1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* environment) override {
        g_creatingEnv = false;
        if (FAILED(result) || !environment) { g_failed = true; return S_OK; }
        g_env = environment;
        g_env->AddRef();
        for (Tab* t : g_tabs) CreateControllerFor(t);
        return S_OK;
    }
};

// Start a tab's controller, creating the shared environment first if needed.
void KickTab(Tab* tab) {
    if (!tab || tab->controller || tab->creating) return;
    if (g_env) { CreateControllerFor(tab); return; }
    if (g_creatingEnv) return;
    CreateEnvFn create = LoadLoader();
    if (!create) { g_failed = true; return; }
    g_creatingEnv = true;
    auto* handler = new EnvHandler();
    HRESULT hr = create(nullptr, Wide(g_userDataDir).c_str(), nullptr, handler);
    handler->Release();
    if (FAILED(hr)) { g_creatingEnv = false; g_failed = true; }
}

} // namespace

namespace Browser {

bool LoaderPresent() { return LoadLoader() != nullptr; }

bool Open(void* hwnd, const std::string& url, const std::string& userDataDir) {
    if (!LoadLoader()) return false;
    g_hwnd = (HWND)hwnd;
    g_userDataDir = userDataDir;
    g_open = true;
    g_failed = false;

    if (!g_tabs.empty()) {
        Tab* t = CurTab();
        t->homeUrl = url;
        t->pendingUrl = url;
        if (t->controller) {
            ApplyBounds();
            t->controller->put_IsVisible(TRUE);
            DoNavigate(t);
            Focus();
        } else {
            KickTab(t);
        }
        return true;
    }
    // First open of this run: restore the tab session saved by the last
    // one (tabs.txt), then open the requested page as its own tab too -
    // unless it is already among the restored tabs.
    if (!g_restored && g_restoreTabs) {
        g_restored = true;
        std::vector<std::string> saved;
        int savedActive = 0;
        std::ifstream f(ConfigDir() + "\\tabs.txt");
        std::string line;
        bool firstLine = true;
        while (f && std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (firstLine && line.size() > 1 && line[0] == 'A') { savedActive = std::atoi(line.c_str() + 1); firstLine = false; continue; }
            firstLine = false;
            if (line.rfind("http", 0) == 0) saved.push_back(line);
        }
        if (!saved.empty()) {
            for (const std::string& u : saved) {
                auto* t2 = new Tab();
                t2->homeUrl = u;
                t2->pendingUrl = u;
                g_tabs.push_back(t2);
            }
            g_active = std::clamp(savedActive, 0, (int)g_tabs.size() - 1);
            bool present = false;
            for (Tab* t2 : g_tabs) if (t2->pendingUrl == url) present = true;
            if (!present) {
                auto* t2 = new Tab();
                t2->homeUrl = url;
                t2->pendingUrl = url;
                g_tabs.push_back(t2);
                g_active = (int)g_tabs.size() - 1;
            }
            KickTab(CurTab());
            return true;
        }
    }
    auto* tab = new Tab();
    tab->homeUrl = url;
    tab->pendingUrl = url;
    g_tabs.push_back(tab);
    g_active = 0;
    KickTab(tab);
    return true;
}

void Close() {
    g_open = false;
    Tab* t = CurTab();
    if (t) {
        t->pendingUrl.clear();
        if (t->webview) t->webview->Stop();
        if (t->controller) t->controller->put_IsVisible(FALSE);
    }
}

bool IsOpen() { return g_open; }
bool IsReady() { return ActiveWV() != nullptr; }
bool Failed() { return g_failed; }
void ClearFailed() { g_failed = false; }

void SetBounds(int x, int y, int w, int h) {
    RECT r = { x, y, x + std::max(w, 0), y + std::max(h, 0) };
    if (!g_boundsSet || r.left != g_bounds.left || r.top != g_bounds.top ||
        r.right != g_bounds.right || r.bottom != g_bounds.bottom) {
        g_bounds = r;
        g_boundsSet = true;
        ApplyBounds();
    }
}

void Navigate(const std::string& url) {
    Tab* t = CurTab();
    if (!t) return;
    t->pendingUrl = url;
    DoNavigate(t);
}

void GoHome() {
    Tab* t = CurTab();
    if (t && !t->homeUrl.empty()) Navigate(t->homeUrl);
}

std::string CurrentUrl() {
    Tab* t = CurTab();
    if (!t) return {};
    if (!t->webview) return t->homeUrl;
    LPWSTR src = nullptr;
    if (FAILED(t->webview->get_Source(&src)) || !src) return t->homeUrl;
    std::string url = NarrowFromWide(src);
    ::CoTaskMemFree(src);
    return url.empty() ? t->homeUrl : url;
}

void GoBack() {
    ICoreWebView2* wv = ActiveWV();
    if (!wv) return;
    BOOL can = FALSE;
    if (SUCCEEDED(wv->get_CanGoBack(&can)) && can) wv->GoBack();
}

void GoForward() {
    ICoreWebView2* wv = ActiveWV();
    if (!wv) return;
    BOOL can = FALSE;
    if (SUCCEEDED(wv->get_CanGoForward(&can)) && can) wv->GoForward();
}

void Reload() { if (ICoreWebView2* wv = ActiveWV()) wv->Reload(); }

void ZoomStep(int dir) {
    Tab* t = CurTab();
    if (!t || !t->controller) return;
    double z = 1.0;
    if (FAILED(t->controller->get_ZoomFactor(&z)) || z <= 0) z = 1.0;
    z = std::clamp(z * (dir > 0 ? 1.25 : 0.8), 0.25, 3.0);
    t->controller->put_ZoomFactor(z);
}

void ZoomReset() {
    Tab* t = CurTab();
    if (t && t->controller) t->controller->put_ZoomFactor(1.0);
}

int ZoomPercent() {
    Tab* t = CurTab();
    if (!t || !t->controller) return 100;
    double z = 1.0;
    if (FAILED(t->controller->get_ZoomFactor(&z)) || z <= 0) return 100;
    return (int)std::lround(z * 100.0);
}

void Focus() {
    Tab* t = CurTab();
    if (t && t->controller) t->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

// --- tabs ---
int TabCount() { return (int)g_tabs.size(); }
int ActiveTab() { return g_active; }

void SwitchTab(int index) {
    if (index < 0 || index >= (int)g_tabs.size() || index == g_active) return;
    Tab* old = CurTab();
    if (old && old->controller) old->controller->put_IsVisible(FALSE);
    g_active = index;
    Tab* t = CurTab();
    if (t) {
        if (t->controller) {
            ApplyBounds();
            t->controller->put_IsVisible(TRUE);
            Focus();
        } else {
            KickTab(t);
        }
    }
}

void NewTab(const std::string& url) {
    std::string u = url.empty() ? "https://www.google.com" : url;
    Tab* old = CurTab();
    if (old && old->controller) old->controller->put_IsVisible(FALSE);
    auto* tab = new Tab();
    tab->homeUrl = u;
    tab->pendingUrl = u;
    g_tabs.push_back(tab);
    g_active = (int)g_tabs.size() - 1;
    g_open = true;
    KickTab(tab);
}

void CloseTab(int index) {
    if (index < 0 || index >= (int)g_tabs.size()) return;
    Tab* t = g_tabs[index];
    bool wasActive = (index == g_active);
    if (t->controller) { t->controller->Close(); t->controller->Release(); }
    if (t->webview) t->webview->Release();
    delete t;
    g_tabs.erase(g_tabs.begin() + index);
    if (g_tabs.empty()) {
        g_active = -1;
        g_open = false;
        return;
    }
    if (index < g_active) g_active--;
    else if (wasActive) g_active = std::min(index, (int)g_tabs.size() - 1);
    Tab* a = CurTab();
    if (a && a->controller) {
        ApplyBounds();
        a->controller->put_IsVisible(g_open ? TRUE : FALSE);
        if (g_open) Focus();
    }
}

std::string TabTitle(int index) {
    if (index < 0 || index >= (int)g_tabs.size()) return {};
    return g_tabs[index]->title;
}

std::string TabUrl(int index) {
    if (index < 0 || index >= (int)g_tabs.size()) return {};
    Tab* t = g_tabs[index];
    return !t->url.empty() ? t->url : t->homeUrl;
}

bool ConsumeDownloadEvent(std::string& label, int& kind) {
    if (g_dlEvents.empty()) return false;
    label = g_dlEvents.front().first;
    kind = g_dlEvents.front().second;
    g_dlEvents.erase(g_dlEvents.begin());
    return true;
}

void SendChar(char c) {
    Focus();
    SHORT scan = ::VkKeyScanA(c);
    if (scan == -1) return;
    SendVirtualKey((unsigned short)(scan & 0xFF));
}

void SendVirtualKey(unsigned short vk) {
    Focus();
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = vk;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = vk; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ::SendInput(2, in, sizeof(INPUT));
}

void SetChromeBackend(bool on) { g_chromeBackend = on; }
bool ChromeBackend() { return g_chromeBackend; }
void SetRestoreTabs(bool on) { g_restoreTabs = on; }

std::atomic<bool> g_openDlReq{ false };
void RequestOpenDownloads() { g_openDlReq = true; }
bool ConsumeOpenDownloadsRequest() { return g_openDlReq.exchange(false); }

void SetVisible(bool visible) {
    static bool s_last = true;
    if (visible == s_last) return;
    s_last = visible;
    Tab* t = CurTab();
    if (t && t->controller) t->controller->put_IsVisible(visible ? TRUE : FALSE);
}

void SetAdBlockEnabled(bool enabled) {
    g_adBlock = enabled;   // read live by the engine event handlers
}

bool AdBlockEnabled() { return g_adBlock; }

void Shutdown() {
    g_open = false;
    for (Tab* t : g_tabs) {
        if (t->controller) { t->controller->Close(); t->controller->Release(); }
        if (t->webview) t->webview->Release();
        delete t;
    }
    g_tabs.clear();
    g_active = -1;
    if (g_env) { g_env->Release(); g_env = nullptr; }
}

} // namespace Browser
