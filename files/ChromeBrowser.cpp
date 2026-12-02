#include "Browser.h"
#include "Config.h"

#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ---------------------------------------------------------------------------
// Chrome backend: when the user picks Chrome in Settings > Browser, pages
// open in a real Chrome app window (--app) with its own profile under
// %APPDATA%\PCStation\Chrome, so sign-ins persist and downloads / site
// compatibility are Chrome's own. While that window is in the foreground a
// small thread maps the gamepad onto the system cursor:
//   left stick = mouse, A = click, B = back (Alt+Left), Y = reload (F5),
//   right stick / D-pad = scroll, Start = close the window.
// ---------------------------------------------------------------------------

namespace Browser {
namespace {

std::atomic<bool> g_threadRun{ false };
std::mutex g_mtx;
HANDLE g_proc = nullptr;   // first chrome process we launched
DWORD  g_pid = 0;          // process that owns the Chrome window (adopted)
float  g_stickSens = 1.0f;
float  g_scrollSens = 1.0f;

typedef DWORD (WINAPI* XInputGetStateFn)(DWORD, XINPUT_STATE*);
XInputGetStateFn g_getState = nullptr;

bool LoadXInput() {
    if (g_getState) return true;
    const char* dlls[] = { "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll" };
    for (const char* d : dlls) {
        HMODULE h = ::LoadLibraryA(d);
        if (h) {
            g_getState = (XInputGetStateFn)::GetProcAddress(h, "XInputGetState");
            if (g_getState) return true;
        }
    }
    return false;
}

std::string FindChromeExe() {
    char buf[MAX_PATH] = {};
    DWORD type = 0, size = sizeof(buf);
    // App Paths registration (per-machine, then per-user).
    if (::RegGetValueA(HKEY_LOCAL_MACHINE,
                       "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\chrome.exe",
                       "", RRF_RT_REG_SZ, &type, buf, &size) == ERROR_SUCCESS && buf[0])
        return buf;
    size = sizeof(buf); buf[0] = '\0';
    if (::RegGetValueA(HKEY_CURRENT_USER,
                       "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\chrome.exe",
                       "", RRF_RT_REG_SZ, &type, buf, &size) == ERROR_SUCCESS && buf[0])
        return buf;
    // Standard install locations.
    const char* vars[] = { "ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA" };
    for (const char* v : vars) {
        char dir[MAX_PATH] = {};
        if (::GetEnvironmentVariableA(v, dir, MAX_PATH)) {
            std::string p = std::string(dir) + "\\Google\\Chrome\\Application\\chrome.exe";
            if (::GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
        }
    }
    return "";
}

struct FindCtx { DWORD pid; HWND hwnd; };
BOOL CALLBACK FindWndCb(HWND h, LPARAM lp) {
    auto* ctx = (FindCtx*)lp;
    if (!::IsWindowVisible(h)) return TRUE;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(h, &pid);
    if (pid == ctx->pid && ::GetWindow(h, GW_OWNER) == nullptr) { ctx->hwnd = h; return FALSE; }
    return TRUE;
}
HWND FindWindowForPid(DWORD pid) {
    FindCtx ctx{ pid, nullptr };
    ::EnumWindows(FindWndCb, (LPARAM)&ctx);
    return ctx.hwnd;
}

// Finds any visible top-level window owned by a chrome.exe process (used to
// adopt the real browser process after a launch hands off to it).
BOOL CALLBACK FindChromeCb(HWND h, LPARAM lp) {
    auto* ctx = (FindCtx*)lp;
    if (!::IsWindowVisible(h) || ::GetWindow(h, GW_OWNER) != nullptr) return TRUE;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(h, &pid);
    HANDLE p = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return TRUE;
    char name[MAX_PATH] = {};
    DWORD n = MAX_PATH;
    bool isChrome = ::QueryFullProcessImageNameA(p, 0, name, &n) &&
                    std::string(name).find("chrome.exe") != std::string::npos;
    ::CloseHandle(p);
    if (isChrome) { ctx->pid = pid; ctx->hwnd = h; return FALSE; }
    return TRUE;
}

void MouseClick() {
    INPUT in[2] = {};
    in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    ::SendInput(2, in, sizeof(INPUT));
}
void Wheel(int delta) {
    INPUT in = {};
    in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_WHEEL; in.mi.mouseData = (DWORD)delta;
    ::SendInput(1, &in, sizeof(INPUT));
}
void KeyCombo(WORD vk, bool alt, bool ctrl) {
    std::vector<INPUT> in;
    auto push = [&](WORD k, bool up, bool ext = false) {
        INPUT i = {}; i.type = INPUT_KEYBOARD; i.ki.wVk = k;
        if (up) i.ki.dwFlags |= KEYEVENTF_KEYUP;
        if (ext) i.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        in.push_back(i);
    };
    if (alt) push(VK_MENU, false);
    if (ctrl) push(VK_CONTROL, false);
    push(vk, false, true); push(vk, true, true);
    if (ctrl) push(VK_CONTROL, true);
    if (alt) push(VK_MENU, true);
    ::SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}
void KeyTap(WORD vk) {
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = vk;
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = vk; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ::SendInput(2, in, sizeof(INPUT));
}

float Dead(float v) {
    float f = v / 32767.0f;
    return std::fabs(f) < 0.18f ? 0.0f : f;
}

void PadThread() {
    LoadXInput();
    WORD prev = 0;
    float wheelAcc = 0.0f;
    DWORD last = ::GetTickCount();
    int adoptTick = 0;
    while (g_threadRun.load()) {
        ::Sleep(8);
        // Stay alive while our Chrome window exists, even if the process we
        // launched handed off to an already-running Chrome.
        bool procAlive = false;
        {
            std::lock_guard<std::mutex> lk(g_mtx);
            procAlive = g_proc && ::WaitForSingleObject(g_proc, 0) == WAIT_TIMEOUT;
        }
        if (!procAlive && ++adoptTick >= 40) {
            adoptTick = 0;
            FindCtx ctx{ 0, nullptr };
            ::EnumWindows(FindChromeCb, (LPARAM)&ctx);
            if (ctx.hwnd) {
                std::lock_guard<std::mutex> lk(g_mtx);
                g_pid = ctx.pid;
            } else if (!FindWindowForPid(g_pid)) {
                break;   // Chrome is gone - session over
            }
        }
        HWND fg = ::GetForegroundWindow();
        DWORD fgPid = 0;
        if (fg) ::GetWindowThreadProcessId(fg, &fgPid);
        if (!fg || fgPid != g_pid || !g_getState) { prev = 0; continue; }

        XINPUT_STATE st{};
        bool got = false;
        for (DWORD i = 0; i < 4 && !got; ++i)
            got = g_getState(i, &st) == ERROR_SUCCESS;
        if (!got) continue;

        DWORD now = ::GetTickCount();
        float dt = std::min((now - last) / 1000.0f, 0.05f);
        last = now;

        float lx = Dead((float)st.Gamepad.sThumbLX), ly = Dead((float)st.Gamepad.sThumbLY);
        if (lx != 0.0f || ly != 0.0f) {
            POINT p{};
            ::GetCursorPos(&p);
            p.x += (LONG)(lx * 1500.0f * g_stickSens * dt);
            p.y -= (LONG)(ly * 1500.0f * g_stickSens * dt);
            ::SetCursorPos(p.x, p.y);
        }
        float ry = Dead((float)st.Gamepad.sThumbRY);
        if (ry != 0.0f) {
            wheelAcc += ry * 1200.0f * g_scrollSens * dt;
            int step = (int)wheelAcc;
            if (step != 0) { Wheel(step); wheelAcc -= (float)step; }
        }
        WORD b = st.Gamepad.wButtons;
        auto pressed = [&](WORD m) { return (b & m) && !(prev & m); };
        if (pressed(XINPUT_GAMEPAD_A)) MouseClick();
        if (pressed(XINPUT_GAMEPAD_B)) KeyCombo(VK_LEFT, true, false);   // Alt+Left = back
        if (pressed(XINPUT_GAMEPAD_Y)) KeyTap(VK_F5);
        if (pressed(XINPUT_GAMEPAD_DPAD_UP))   Wheel((int)(240 * g_scrollSens));
        if (pressed(XINPUT_GAMEPAD_DPAD_DOWN)) Wheel(-(int)(240 * g_scrollSens));
        if (pressed(XINPUT_GAMEPAD_START)) ::PostMessage(fg, WM_CLOSE, 0, 0);
        prev = b;
    }
    g_threadRun = false;
}

} // namespace

void SetChromeSens(float stick, float scroll) {
    g_stickSens = stick;
    g_scrollSens = scroll;
}

bool OpenChrome(const std::string& url) {
    std::string exe = FindChromeExe();
    if (exe.empty()) return false;
    std::string profile = ConfigDir() + "\\Chrome";
    std::string args = "\"" + exe + "\" --user-data-dir=\"" + profile +
                       "\" --no-first-run --app=\"" + url + "\"";
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<char> cmd(args.begin(), args.end());
    cmd.push_back('\0');
    if (!::CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0,
                          nullptr, nullptr, &si, &pi))
        return false;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        if (g_proc) ::CloseHandle(g_proc);
        g_proc = pi.hProcess;
        g_pid = pi.dwProcessId;
    }
    ::CloseHandle(pi.hThread);
    if (!g_threadRun.exchange(true)) std::thread(PadThread).detach();
    return true;
}

bool ChromeActive() {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (g_proc && ::WaitForSingleObject(g_proc, 0) == WAIT_TIMEOUT) return true;
    return g_pid != 0 && FindWindowForPid(g_pid) != nullptr;
}

void CloseChrome() {
    DWORD pid = 0;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        pid = g_pid;
    }
    if (HWND w = FindWindowForPid(pid)) ::PostMessage(w, WM_CLOSE, 0, 0);
}

} // namespace Browser
