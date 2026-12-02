#include "UIInternal.h"
#include "../Browser.h"
#include "../Downloader.h"
#include <shlobj.h>
#include <objbase.h>

// Settings side panel (slides in from the right). Fully usable with a controller:
// Up/Down = move, Left/Right or Confirm = change, Back = close.

namespace ui {
namespace {

enum Item { S_SOUND, S_VOLUME, S_ANIM, S_FULLSCREEN, S_CONFIRM, S_RUMBLE, S_MINIMIZE, S_ADBLOCK, S_DLLIMIT, S_ACCENT, S_AUTOSTART, S_DESKTOP, S_ENGINE, S_STICKSENS, S_SCROLLSENS, S_HOMEPAGE, S_RESTORETABS, S_EXIT, S_COUNT };

const char* kLabels[S_COUNT] = {
    "Sound effects", "Volume", "Animations", "Fullscreen",
    "Confirm button", "Controller rumble", "Minimize after launch", "Ad block - YouTube", "Download speed limit", "Accent color", "Start with Windows", "Desktop shortcut", "Browser engine", "Stick sensitivity (web)", "Scroll speed (web)", "Browser homepage", "Restore tabs on open", "Exit launcher"
};

const int kGeneralItems[] = { S_SOUND, S_VOLUME, S_ANIM, S_FULLSCREEN, S_CONFIRM, S_RUMBLE, S_MINIMIZE, S_DLLIMIT, S_ACCENT, S_AUTOSTART, S_DESKTOP, S_EXIT };
const int kBrowserItems[] = { S_ENGINE, S_ADBLOCK, S_STICKSENS, S_SCROLLSENS, S_HOMEPAGE, S_RESTORETABS };
int TabRowCount(const AppState& app) { return app.setTab == 1 ? (int)(sizeof(kBrowserItems) / sizeof(int)) : (int)(sizeof(kGeneralItems) / sizeof(int)); }
int TabItem(const AppState& app, int row) { return app.setTab == 1 ? kBrowserItems[row] : kGeneralItems[row]; }

float g_toggle[S_COUNT] = {};      // animated 0..1 switch positions

bool ToggleValue(const AppState& app, int item) {
    switch (item) {
        case S_SOUND:      return app.settings.soundEnabled;
        case S_ANIM:       return app.settings.fullAnimations;
        case S_FULLSCREEN: return app.settings.fullscreen;
        case S_CONFIRM:    return app.settings.swapConfirmBack;
        case S_RUMBLE:     return app.settings.rumbleFeedback;
        case S_MINIMIZE:   return app.settings.minimizeOnLaunch;
        case S_ADBLOCK:    return app.settings.adBlock;
        case S_AUTOSTART:  return app.settings.autoStart;
        case S_DESKTOP:    return app.settings.desktopShortcut;
        case S_RESTORETABS: return app.settings.restoreTabs;
        default:           return false;
    }
}

// Adds/removes the HKCU Run entry that starts PC Station with Windows.
void ApplyAutoStart(bool on) {
    HKEY key = nullptr;
    if (::RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        char path[MAX_PATH] = {};
        ::GetModuleFileNameA(nullptr, path, MAX_PATH);
        std::string cmd = "\"" + std::string(path) + "\"";
        ::RegSetValueExA(key, "PC Station", 0, REG_SZ,
                         (const BYTE*)cmd.c_str(), (DWORD)cmd.size() + 1);
    } else {
        ::RegDeleteValueA(key, "PC Station");
    }
    ::RegCloseKey(key);
}

// Creates/removes "PC Station.lnk" on the user's Desktop.
void ApplyDesktopShortcut(bool on) {
    char dir[MAX_PATH] = {};
    if (FAILED(::SHGetFolderPathA(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, dir)) || !dir[0]) return;
    std::string lnk = std::string(dir) + "\\PC Station.lnk";
    if (!on) { ::DeleteFileA(lnk.c_str()); return; }
    char exe[MAX_PATH] = {};
    ::GetModuleFileNameA(nullptr, exe, MAX_PATH);
    HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool init = SUCCEEDED(hr);
    IShellLinkA* link = nullptr;
    if (SUCCEEDED(::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                     IID_IShellLinkA, (void**)&link)) && link) {
        link->SetPath(exe);
        std::string wd = exe;
        size_t slash = wd.find_last_of('\\');
        if (slash != std::string::npos) wd = wd.substr(0, slash);
        link->SetWorkingDirectory(wd.c_str());
        link->SetIconLocation(exe, 0);
        link->SetDescription("PC Station - Play - Work - Create");
        IPersistFile* pf = nullptr;
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) {
            std::wstring wlnk(lnk.begin(), lnk.end());
            pf->Save(wlnk.c_str(), TRUE);
            pf->Release();
        }
        link->Release();
    }
    if (init) ::CoUninitialize();
}

void Apply(AppState& app) {
    Audio::SetEnabled(app.settings.soundEnabled);
    Audio::SetVolume(app.settings.volumePct / 100.0f);
}

// dir: -1 / +1 for left / right, 0 for confirm / click
void Change(AppState& app, int item, int dir) {
    LauncherSettings& s = app.settings;
    switch (item) {
        case S_SOUND:      s.soundEnabled = !s.soundEnabled; Apply(app); Audio::Play(Sfx::Toggle); break;
        case S_VOLUME: {
            int step = dir == 0 ? 10 : dir * 10;
            int v = s.volumePct + step;
            if (dir == 0 && v > 100) v = 0;                  // confirm wraps around
            s.volumePct = std::clamp(v, 0, 100);
            Apply(app);
            Audio::Play(Sfx::Move);
            break;
        }
        case S_ANIM:       s.fullAnimations = !s.fullAnimations; Audio::Play(Sfx::Toggle); break;
        case S_FULLSCREEN: s.fullscreen = !s.fullscreen; app.fullscreenDirty = true; Audio::Play(Sfx::Toggle); break;
        case S_CONFIRM:    s.swapConfirmBack = !s.swapConfirmBack; Audio::Play(Sfx::Toggle); break;
        case S_RUMBLE:
            s.rumbleFeedback = !s.rumbleFeedback;
            Audio::Play(Sfx::Toggle);
            if (s.rumbleFeedback) app.input.Rumble(0.5f, 120);
            break;
        case S_MINIMIZE:   s.minimizeOnLaunch = !s.minimizeOnLaunch; Audio::Play(Sfx::Toggle); break;
        case S_ADBLOCK:    s.adBlock = !s.adBlock; Browser::SetAdBlockEnabled(s.adBlock); Audio::Play(Sfx::Toggle); break;
        case S_ACCENT:     s.accent = (s.accent + (dir == 0 ? 1 : dir) + 6) % 6; ApplyAccent(s.accent); Audio::Play(Sfx::Toggle); break;
        case S_AUTOSTART:  s.autoStart = !s.autoStart; ApplyAutoStart(s.autoStart); Audio::Play(Sfx::Toggle); break;
        case S_DESKTOP:    s.desktopShortcut = !s.desktopShortcut; ApplyDesktopShortcut(s.desktopShortcut); Audio::Play(Sfx::Toggle); break;
        case S_DLLIMIT: {
            static const int kSteps[] = { 0, 1, 2, 5, 10, 20, 50 };
            int idx = 0;
            for (int i = 0; i < 7; ++i) if (kSteps[i] == s.dlLimitMB) idx = i;
            idx = (idx + (dir == 0 ? 1 : dir) + 7) % 7;
            s.dlLimitMB = kSteps[idx];
            Downloader::SetSpeedLimitMB(s.dlLimitMB);
            Audio::Play(Sfx::Toggle);
            break;
        }
        case S_ENGINE:     s.browserEngine = (s.browserEngine + (dir == 0 ? 1 : dir) + 2) % 2; Browser::SetChromeBackend(s.browserEngine == 1); Audio::Play(Sfx::Toggle); break;
        case S_STICKSENS: {
            int v = s.stickSens + (dir == 0 ? 25 : dir * 25);
            if (dir == 0 && v > 300) v = 25;
            s.stickSens = std::clamp(v, 25, 300);
            Browser::SetChromeSens(s.stickSens / 100.0f, s.scrollSens / 100.0f);
            Audio::Play(Sfx::Move);
            break;
        }
        case S_SCROLLSENS: {
            int v = s.scrollSens + (dir == 0 ? 25 : dir * 25);
            if (dir == 0 && v > 300) v = 25;
            s.scrollSens = std::clamp(v, 25, 300);
            Browser::SetChromeSens(s.stickSens / 100.0f, s.scrollSens / 100.0f);
            Audio::Play(Sfx::Move);
            break;
        }
        case S_HOMEPAGE:    s.browserHome = (s.browserHome + (dir == 0 ? 1 : dir) + 3) % 3; Audio::Play(Sfx::Toggle); break;
        case S_RESTORETABS: s.restoreTabs = !s.restoreTabs; Browser::SetRestoreTabs(s.restoreTabs); Audio::Play(Sfx::Toggle); break;
        case S_EXIT:       if (dir == 0) { app.quitRequested = true; Audio::Play(Sfx::Back); } return;
    }
    s.Save();
}

} // namespace

void ApplySettingsToAudio(AppState& app) { Apply(app); }

void OpenSettings(AppState& app) {
    if (app.setOpen) return;
    app.padMenuOpen = false;
    app.setOpen = true;
    app.setCursor = 0;
    app.setHiY = 0.0f;
    Audio::Play(Sfx::Open);
}

void CloseSettings(AppState& app) {
    if (!app.setOpen) return;
    app.setOpen = false;
    app.settings.Save();
    Audio::Play(Sfx::Close);
}

void HandleSettingsNav(AppState& app, const NavSignals& nav) {
    if (nav.back || nav.settings) { CloseSettings(app); return; }
    if (app.input.PadPressed(PB_L1) && app.setTab != 0) { app.setTab = 0; app.setCursor = 0; app.setHiY = 0.0f; Audio::Play(Sfx::Move); }
    if (app.input.PadPressed(PB_R1) && app.setTab != 1) { app.setTab = 1; app.setCursor = 0; app.setHiY = 0.0f; Audio::Play(Sfx::Move); }
    int n = TabRowCount(app);
    if (nav.up)   { app.setCursor = (app.setCursor + n - 1) % n; Audio::Play(Sfx::Move); }
    if (nav.down) { app.setCursor = (app.setCursor + 1) % n; Audio::Play(Sfx::Move); }
    int item = TabItem(app, app.setCursor);
    if (nav.left)  Change(app, item, -1);
    if (nav.right) Change(app, item, +1);
    if (nav.confirm) Change(app, item, 0);
}

void DrawSettings(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t) {
    app.setT = Damp(app.setT, app.setOpen ? 1.0f : 0.0f, dt, 13.0f);
    if (app.setT < 0.01f && !app.setOpen) { app.setT = 0.0f; return; }
    float e = EaseOutCubic(app.setT);

    // click-blocking dim layer
    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##SetDim", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::GetWindowDrawList()->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(2, 4, 10, (int)(150 * e)));
    bool outsideClick = ImGui::InvisibleButton("##dimclick", ws);
    ImGui::End();
    ImGui::PopStyleVar();
    if (outsideClick && app.setOpen) CloseSettings(app);

    float pw = std::min(P(440), ws.x * 0.92f);
    ImVec2 ppos(wp.x + ws.x - pw * e, wp.y);
    ImGui::SetNextWindowPos(ppos);
    ImGui::SetNextWindowSize(ImVec2(pw, ws.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("##Settings", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mn = ImGui::GetWindowPos();
    ImVec2 mx(mn.x + pw, mn.y + ws.y);

    dl->AddRectFilled(mn, mx, IM_COL32(7, 11, 23, 248));
    dl->AddRectFilledMultiColor(mn, mx, Col(app.accent, 0.10f), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), Col(app.accent, 0.04f));
    dl->AddLine(mn, ImVec2(mn.x, mx.y), Col(kBlueHover, 0.6f), 1.5f);

    float pad = P(34);
    Text(dl, fBold, P(32), ImVec2(mn.x + pad, mn.y + P(30)), IM_COL32(255, 255, 255, 255), "Settings");
    std::string sub = app.input.PadCount() > 0 ? app.input.PadName() : "No controller connected";
    Text(dl, fReg, P(14), ImVec2(mn.x + pad, mn.y + P(72)), Col(kMuted), FitText(fReg, P(14), sub, pw - pad * 2).c_str());

    // tab pills: General | Browser (L1 / R1 or click)
    {
        const char* tabNames[2] = { "General", "Browser" };
        float tx = mn.x + pad;
        for (int ti = 0; ti < 2; ++ti) {
            float tw = P(118);
            ImVec2 tmn(tx, mn.y + P(98)), tmx(tx + tw, mn.y + P(128));
            ImGui::SetCursorScreenPos(tmn);
            ImGui::PushID(600 + ti);
            bool tc = ImGui::InvisibleButton("##tab", ImVec2(tw, P(30)));
            ImGui::PopID();
            bool sel = app.setTab == ti;
            dl->AddRectFilled(tmn, tmx, sel ? Col(kCyan, 0.30f) : IM_COL32(255, 255, 255, 14), P(15));
            dl->AddRect(tmn, tmx, sel ? Col(kCyan, 0.8f) : IM_COL32(255, 255, 255, 40), P(15), 0, 1.2f);
            TextCenter(dl, fBold, P(14), ImVec2((tmn.x + tmx.x) * 0.5f, (tmn.y + tmx.y) * 0.5f),
                       sel ? IM_COL32(255, 255, 255, 255) : Col(kMuted), tabNames[ti]);
            if (tc && app.setTab != ti) { app.setTab = ti; app.setCursor = 0; app.setHiY = 0.0f; Audio::Play(Sfx::Move); }
            tx += tw + P(10);
        }
        Text(dl, fReg, P(12), ImVec2(tx + P(6), mn.y + P(107)), Col(kMuted, 0.8f), "L1 / R1 switches tab");
    }

    const float rowH = P(40);
    const float top = mn.y + P(142);
    float targetHi = top + app.setCursor * rowH;
    if (app.setHiY <= 0.0f) app.setHiY = targetHi;
    app.setHiY = Damp(app.setHiY, targetHi, dt, 18.0f);
    dl->AddRectFilled(ImVec2(mn.x + P(18), app.setHiY + P(2)), ImVec2(mx.x - P(18), app.setHiY + rowH - P(2)),
                      IM_COL32(255, 255, 255, 26), P(14));
    float pulse = 0.55f + 0.45f * std::sin(t * 5.0f);
    dl->AddRect(ImVec2(mn.x + P(18), app.setHiY + P(2)), ImVec2(mx.x - P(18), app.setHiY + rowH - P(2)),
                Col(kCyan, 0.55f * pulse), P(14), 0, 1.8f);

    for (int row = 0; row < TabRowCount(app); ++row) {
        int i = TabItem(app, row);
        float y = top + row * rowH;
        ImVec2 rmn(mn.x + P(18), y), rmx(mx.x - P(18), y + rowH);

        ImGui::SetCursorScreenPos(rmn);
        ImGui::PushID(500 + i);
        bool clicked = ImGui::InvisibleButton("##row", ImVec2(rmx.x - rmn.x, rowH));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hov && ImGui::GetIO().MouseDelta.y != 0.0f) app.setCursor = row;

        bool focus = (app.setCursor == row);
        ImU32 lc = (i == S_EXIT) ? Col(kRed) : (focus ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 213, 238, 235));
        Text(dl, focus ? fBold : fReg, P(18), ImVec2(mn.x + pad, y + (rowH - P(18)) * 0.5f), lc, kLabels[i]);

        float rx = mx.x - pad;
        float cy = y + rowH * 0.5f;
        if (i == S_VOLUME) {
            float sw = P(150), sh = P(6);
            ImVec2 smn(rx - sw - P(52), cy - sh * 0.5f), smx(rx - P(52), cy + sh * 0.5f);
            float f = app.settings.volumePct / 100.0f;
            dl->AddRectFilled(smn, smx, IM_COL32(255, 255, 255, 40), sh);
            dl->AddRectFilled(smn, ImVec2(smn.x + sw * f, smx.y), Col(kCyan, 0.95f), sh);
            dl->AddCircleFilled(ImVec2(smn.x + sw * f, cy), P(9), IM_COL32(255, 255, 255, 255), 20);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d%%", app.settings.volumePct);
            Text(dl, fBold, P(16), ImVec2(rx - TextW(fBold, P(16), buf), cy - P(8)), IM_COL32(235, 242, 255, 255), buf);
            if (clicked) {
                float mxp = ImGui::GetIO().MousePos.x;
                if (mxp >= smn.x - P(10) && mxp <= smx.x + P(10)) {
                    int v = (int)std::round(Clamp01((mxp - smn.x) / sw) * 10.0f) * 10;
                    app.settings.volumePct = v; Apply(app); app.settings.Save(); Audio::Play(Sfx::Move);
                } else Change(app, i, 0);
                app.setCursor = row;
            }
        } else if (i == S_EXIT) {
            if (clicked) { app.setCursor = row; Change(app, i, 0); }
        } else {
            bool on = ToggleValue(app, i);
            if (i == S_ANIM || i == S_CONFIRM || i == S_DLLIMIT || i == S_ACCENT || i == S_ENGINE || i == S_STICKSENS || i == S_SCROLLSENS || i == S_HOMEPAGE) {
                char limBuf[32] = {};
                if (i == S_DLLIMIT) {
                    if (app.settings.dlLimitMB <= 0) std::snprintf(limBuf, sizeof(limBuf), "Unlimited");
                    else std::snprintf(limBuf, sizeof(limBuf), "%d MB/s", app.settings.dlLimitMB);
                }
                else if (i == S_ENGINE) std::snprintf(limBuf, sizeof(limBuf), "%s", app.settings.browserEngine == 1 ? "Chrome" : "Built-in");
                else if (i == S_STICKSENS) std::snprintf(limBuf, sizeof(limBuf), "%.2fx", app.settings.stickSens / 100.0f);
                else if (i == S_SCROLLSENS) std::snprintf(limBuf, sizeof(limBuf), "%.2fx", app.settings.scrollSens / 100.0f);
                else if (i == S_HOMEPAGE) { const char* hn[3] = { "Google", "YouTube", "DuckDuckGo" }; std::snprintf(limBuf, sizeof(limBuf), "%s", hn[std::clamp(app.settings.browserHome, 0, 2)]); }
                const char* v = (i == S_ANIM) ? (on ? "Full" : "Reduced")
                              : (i == S_CONFIRM) ? (on ? "Circle / B" : "Cross / A")
                              : (i == S_ACCENT) ? AccentName(app.settings.accent)
                              : limBuf;
                std::string txt = std::string("<  ") + v + "  >";
                float w = TextW(fBold, P(16), txt.c_str());
                Text(dl, fBold, P(16), ImVec2(rx - w, cy - P(8)), focus ? Col(kCyan) : IM_COL32(200, 215, 240, 235), txt.c_str());
            } else {
                g_toggle[i] = Damp(g_toggle[i], on ? 1.0f : 0.0f, dt, 18.0f);
                float tw = P(54), th = P(28);
                ImVec2 tmn(rx - tw, cy - th * 0.5f), tmx(rx, cy + th * 0.5f);
                ImVec4 offC(0.16f, 0.21f, 0.33f, 1.0f);
                dl->AddRectFilled(tmn, tmx, Col(Mix(offC, kBlue, g_toggle[i])), th * 0.5f);
                dl->AddRect(tmn, tmx, Col(kCyan, 0.15f + 0.4f * g_toggle[i]), th * 0.5f, 0, 1.2f);
                float kx = Lerp(tmn.x + th * 0.5f, tmx.x - th * 0.5f, g_toggle[i]);
                dl->AddCircleFilled(ImVec2(kx, cy), th * 0.38f, IM_COL32(245, 248, 255, 255), 20);
            }
            if (clicked) { app.setCursor = row; Change(app, i, 0); }
        }
    }

    // footer
    float fy = mx.y - P(88);
    Text(dl, fReg, P(12.5f), ImVec2(mn.x + pad, fy), Col(kMuted, 0.9f), "Put your own WAV files in the \"sounds\" folder next to");
    Text(dl, fReg, P(12.5f), ImVec2(mn.x + pad, fy + P(18)), Col(kMuted, 0.9f), "PCStation.exe (select.wav, move.wav, boot.wav ...).");
    Text(dl, fBold, P(13), ImVec2(mn.x + pad, fy + P(44)), IM_COL32(220, 230, 245, 255), "PC Station v6.7 - by MR. INOSUKE");
    Text(dl, fReg, P(11.5f), ImVec2(mn.x + pad, fy + P(64)), Col(kMuted, 0.7f), "Ad block: Brave adblock-rust - Downloads: libcurl - Browser: WebView2 / Chrome");

    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace ui
