#include "UIInternal.h"
#include "../Browser.h"
#include <commdlg.h>
#include <shellapi.h>
#include <numeric>

// Everything that changes the game library: add, remove, sort, launch, drag & drop.

namespace {
std::vector<std::string> g_drops;

std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
}

void QueueDroppedFile(const std::string& path) { g_drops.push_back(path); }

namespace ui {

// ---- built-in YouTube entry -------------------------------------------------
// Stored in the normal library with a sentinel path so it sorts/saves like any
// other entry, but it is created automatically, pinned to the front, and can
// never be removed or duplicated. Launching it opens YouTube inside a Chrome
// app window (--app mode: no tabs, no address bar, feels built into PC Station).
static const char* kYouTubePath = "pcstation://youtube";

bool IsYouTube(const GameEntry& g) { return g.exePath == kYouTubePath; }

void EnsureYouTubeEntry(AppState& app) {
    int found = -1;
    for (int i = (int)app.library.games.size() - 1; i >= 0; --i) {
        if (!IsYouTube(app.library.games[i])) continue;
        if (found >= 0) app.library.games.erase(app.library.games.begin() + i);   // drop duplicates
        else found = i;
    }
    // Erasing duplicates may have shifted the surviving entry - find it again.
    found = -1;
    for (int i = 0; i < (int)app.library.games.size(); ++i)
        if (IsYouTube(app.library.games[i])) { found = i; break; }
    bool changed = false;
    if (found < 0) {
        GameEntry g;
        g.name = "YouTube";
        g.exePath = kYouTubePath;
        app.library.games.insert(app.library.games.begin(), g);
        changed = true;
    } else {
        if (app.library.games[found].name != "YouTube") { app.library.games[found].name = "YouTube"; changed = true; }
        if (found != 0) {
            GameEntry g = app.library.games[found];
            app.library.games.erase(app.library.games.begin() + found);
            app.library.games.insert(app.library.games.begin(), g);
            changed = true;
        }
    }
    if (changed) { app.library.Save(); app.tileSel.clear(); app.orderDirty = true; }
}

std::string FindChromePath() {
    // 1) Registry App Paths (the reliable, official location)
    const char* key = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\chrome.exe";
    for (HKEY root : { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER }) {
        HKEY h = nullptr;
        if (::RegOpenKeyExA(root, key, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) continue;
        char buf[MAX_PATH] = {};
        DWORD type = 0, size = sizeof(buf);
        LONG rc = ::RegQueryValueExA(h, nullptr, nullptr, &type, (LPBYTE)buf, &size);
        ::RegCloseKey(h);
        if (rc == ERROR_SUCCESS && type == REG_SZ && buf[0] &&
            ::GetFileAttributesA(buf) != INVALID_FILE_ATTRIBUTES)
            return buf;
    }
    // 2) Standard install folders
    const char* vars[] = { "ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA" };
    for (const char* var : vars) {
        char base[MAX_PATH] = {};
        if (!::GetEnvironmentVariableA(var, base, MAX_PATH)) continue;
        std::string p = std::string(base) + "\\Google\\Chrome\\Application\\chrome.exe";
        if (::GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return "";
}

void OpenLinkExternal(AppState& app, const std::string& url, const std::string& label) {
    std::string chrome = FindChromePath();
    if (!chrome.empty()) {
        std::string args = "--app=" + url + " --start-maximized";
        HINSTANCE res = ::ShellExecuteA(app.hwnd, "open", chrome.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)res > 32) { Audio::Play(Sfx::Success); PushToast(app, "Opening " + label + " in Chrome", 1); return; }
    }
    HINSTANCE res = ::ShellExecuteA(app.hwnd, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)res > 32) { Audio::Play(Sfx::Success); PushToast(app, "Opening " + label, 1); }
    else { Audio::Play(Sfx::Error); PushToast(app, "Could not open " + label, 2); }
}

void OpenYouTube(AppState& app, bool inBrowser) {
    const std::string url = "https://www.youtube.com";
    HINSTANCE res;
    if (!inBrowser) {
        std::string chrome = FindChromePath();
        if (!chrome.empty()) {
            std::string args = "--app=" + url + " --start-maximized";
            res = ::ShellExecuteA(app.hwnd, "open", chrome.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
            if ((INT_PTR)res > 32) { Audio::Play(Sfx::Success); PushToast(app, "Opening YouTube in Chrome", 1); return; }
        }
    }
    res = ::ShellExecuteA(app.hwnd, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)res > 32) { Audio::Play(Sfx::Success); PushToast(app, "Opening YouTube", 1); }
    else { Audio::Play(Sfx::Error); PushToast(app, "Could not open YouTube", 2); }
}

const char* SortName(int mode) {
    switch (mode) {
        case 1:  return "Recently played";
        case 2:  return "A to Z";
        default: return "Library order";
    }
}

std::string FileTitleFromPath(const std::string& path) {
    size_t slash = path.find_last_of("\\/");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    return base;
}

std::string FormatAgo(int64_t t) {
    if (t <= 0) return "Never played";
    int64_t diff = (int64_t)std::time(nullptr) - t;
    char buf[48];
    if (diff < 60)            return "Played just now";
    if (diff < 3600)          { std::snprintf(buf, sizeof(buf), "Played %d min ago", (int)(diff / 60)); return buf; }
    if (diff < 86400)         { std::snprintf(buf, sizeof(buf), "Played %d h ago", (int)(diff / 3600)); return buf; }
    if (diff < 86400 * 30)    { std::snprintf(buf, sizeof(buf), "Played %d d ago", (int)(diff / 86400)); return buf; }
    std::snprintf(buf, sizeof(buf), "Played %d mo ago", (int)(diff / (86400 * 30)));
    return buf;
}

int SelectedLib(const AppState& app) {
    if (app.selected < 0 || app.selected >= (int)app.order.size()) return -1;
    int lib = app.order[app.selected];
    return (lib >= 0 && lib < (int)app.library.games.size()) ? lib : -1;
}

void SelectLib(AppState& app, int lib) {
    for (int i = 0; i < (int)app.order.size(); ++i)
        if (app.order[i] == lib) { app.selected = i; return; }
}

void RebuildOrder(AppState& app, int keepLib) {
    const int n = (int)app.library.games.size();
    app.order.resize(n);
    std::iota(app.order.begin(), app.order.end(), 0);

    const auto& games = app.library.games;
    if (app.sortMode == 1) {
        std::stable_sort(app.order.begin(), app.order.end(),
                         [&](int a, int b) { return games[a].lastPlayed > games[b].lastPlayed; });
    } else if (app.sortMode == 2) {
        std::stable_sort(app.order.begin(), app.order.end(),
                         [&](int a, int b) { return Lower(games[a].name) < Lower(games[b].name); });
    }

    // Favorites are pinned ahead of the other games (stable: the chosen
    // sort order is kept inside each group).
    std::stable_partition(app.order.begin(), app.order.end(),
                          [&](int a) { return games[a].favorite; });

    // The built-in YouTube entry always stays first, whatever the sort mode.
    for (int i = 1; i < (int)app.order.size(); ++i) {
        if (IsYouTube(games[app.order[i]])) {
            int yt = app.order[i];
            app.order.erase(app.order.begin() + i);
            app.order.insert(app.order.begin(), yt);
            break;
        }
    }

    // Library filters: the favorites-only chip and the top-bar search
    // text narrow the ribbon (the "Add Game" tile always stays at the end).
    if (app.libFavOnly || app.libQuery[0] != '\0') {
        std::string q = Lower(app.libQuery);
        std::vector<int> kept;
        kept.reserve(app.order.size());
        for (int li : app.order) {
            const GameEntry& g = games[li];
            if (app.libFavOnly && !g.favorite) continue;
            if (!q.empty() && Lower(g.name).find(q) == std::string::npos) continue;
            kept.push_back(li);
        }
        app.order.swap(kept);
    }

    if ((int)app.tileSel.size() != n) { app.tileSel.assign(n, 0.0f); app.tileVel.assign(n, 0.0f); }

    if (keepLib >= 0) SelectLib(app, keepLib);
    app.selected = std::clamp(app.selected, 0, (int)app.order.size());   // order.size() == the "Add Game" tile
    app.orderDirty = false;
}

void CycleSort(AppState& app, int dir) {
    int keep = SelectedLib(app);
    app.sortMode = (app.sortMode + dir + 3) % 3;
    RebuildOrder(app, keep);
    app.sortChipT = 2.6f;
    Audio::Play(Sfx::Tab);
}

bool AddGame(AppState& app, const std::string& nameIn, const std::string& pathIn, bool toast) {
    std::string path = pathIn;
    if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);

    DWORD attr = ::GetFileAttributesA(path.c_str());
    if (path.empty() || attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        if (toast) PushToast(app, "File not found: " + (path.empty() ? std::string("(empty path)") : FileTitleFromPath(path)), 2);
        Audio::Play(Sfx::Error);
        return false;
    }
    if (app.library.Contains(path)) {
        for (int i = 0; i < (int)app.library.games.size(); ++i)
            if (_stricmp(app.library.games[i].exePath.c_str(), path.c_str()) == 0) { SelectLib(app, i); break; }
        if (toast) PushToast(app, "Already in your library", 0);
        Audio::Play(Sfx::Error);
        return false;
    }

    GameEntry g;
    g.name = nameIn.empty() ? FileTitleFromPath(path) : nameIn;
    g.exePath = path;
    app.library.games.push_back(g);
    app.library.Save();

    int newLib = (int)app.library.games.size() - 1;
    app.tileSel.clear();                       // force re-size in RebuildOrder
    RebuildOrder(app, newLib);
    SelectLib(app, newLib);
    app.zone = 1;
    app.flashLib = newLib;
    app.flashT = 1.2f;
    app.lastSelected = -2;

    ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
    SpawnSparks(app, c, GameAccent(app.library.games[newLib]), 36);
    Audio::Play(Sfx::Success);
    if (toast) PushToast(app, "Added " + g.name, 1);
    return true;
}

void RemoveSelected(AppState& app) {
    int lib = SelectedLib(app);
    if (lib < 0) return;
    if (IsYouTube(app.library.games[lib])) {
        app.removeArmed = 0.0f;
        PushToast(app, "YouTube is built into PC Station and stays on the home screen", 0);
        Audio::Play(Sfx::Error);
        return;
    }
    std::string name = app.library.games[lib].name;
    ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
    SpawnSparks(app, c, kRed, 30);

    app.library.games.erase(app.library.games.begin() + lib);
    app.library.Save();
    app.tileSel.clear();
    RebuildOrder(app, -1);
    app.zone = 1;
    app.removeArmed = 0.0f;
    app.lastSelected = -2;
    Audio::Play(Sfx::Remove);
    PushToast(app, "Removed " + name, 0);
}

void StartLaunch(AppState& app, int lib) {
    if (app.launching || lib < 0 || lib >= (int)app.library.games.size()) return;
    app.launching = true;
    app.launchT = 0.0f;
    app.launchFired = false;
    app.launchLib = lib;
    app.launchFromMin = app.selTileMin;
    app.launchFromMax = app.selTileMax;

    ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
    SpawnRipple(app, c, GameAccent(app.library.games[lib]), P(260));
    SpawnSparks(app, c, GameAccent(app.library.games[lib]), 44, 1.3f);
    Audio::Play(Sfx::Launch);
    if (app.settings.rumbleFeedback) app.input.Rumble(0.5f, 140);
}

void UpdateLaunch(AppState& app, float dt) {
    if (!app.launching) return;
    app.launchT += dt;

    if (!app.launchFired && app.launchT >= 0.55f) {
        app.launchFired = true;
        if (app.launchLib < 0 || app.launchLib >= (int)app.library.games.size()) { app.launching = false; return; }
        GameEntry& g = app.library.games[app.launchLib];

        if (IsYouTube(g)) {
            // Open INSIDE PC Station (embedded WebView2). If the loader DLL is
            // missing we can tell right away and fall back to the Chrome window;
            // if the WebView2 Runtime is missing, UI.cpp notices Browser::Failed()
            // and falls back then.
            app.browserFallbackUrl = "https://www.youtube.com";
            bool chromeOk = Browser::ChromeBackend() && Browser::OpenChrome("https://www.youtube.com");
            bool embedded = !chromeOk && Browser::LoaderPresent() &&
                            Browser::Open(app.hwnd, "https://www.youtube.com", ConfigDir() + "\\WebView2");
            if (chromeOk) {
                PushToast(app, "YouTube opened in Chrome", 1);
            } else if (embedded) {
                app.browserOpen = true;
                app.browserCursorX = -1.0f;
                app.browserCursorY = -1.0f;
            } else {
                OpenYouTube(app, false);
            }
            g.lastPlayed = (int64_t)std::time(nullptr);
            g.playCount++;
            app.library.Save();
            app.launchT = 2.4f;   // finish the launch animation right away
            return;
        }

        std::string workDir;
        size_t pos = g.exePath.find_last_of("\\/");
        if (pos != std::string::npos) workDir = g.exePath.substr(0, pos);

        HINSTANCE res = ::ShellExecuteA(app.hwnd, "open", g.exePath.c_str(), nullptr,
                                        workDir.empty() ? nullptr : workDir.c_str(), SW_SHOWNORMAL);
        if ((INT_PTR)res <= 32) {
            app.launching = false;
            PushToast(app, "Could not start " + g.name, 2);
            Audio::Play(Sfx::Error);
            if (app.settings.rumbleFeedback) app.input.Rumble(0.9f, 220);
            return;
        }
        g.lastPlayed = (int64_t)std::time(nullptr);
        g.playCount++;
        app.library.Save();
        if (app.sortMode == 1) app.orderDirty = true;      // re-sorted after the animation ends
    }

    if (app.launchT >= 2.4f) {
        app.launching = false;
        if (app.settings.minimizeOnLaunch && app.launchFired) app.minimizeRequested = true;
    }
}

void OpenFolder(AppState& app, int lib) {
    if (lib < 0 || lib >= (int)app.library.games.size()) return;
    if (IsYouTube(app.library.games[lib])) { OpenYouTube(app, true); return; }
    const std::string& path = app.library.games[lib].exePath;
    std::string args = "/select,\"" + path + "\"";
    ::ShellExecuteA(app.hwnd, "open", "explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    Audio::Play(Sfx::Select);
}

void ProcessDrops(AppState& app) {
    if (g_drops.empty() || app.launching || !app.bootDone) return;
    std::vector<std::string> drops;
    drops.swap(g_drops);
    int added = 0;
    for (const std::string& p : drops) {
        std::string ext = Lower(p.size() > 4 ? p.substr(p.size() - 4) : p);
        bool ok = (ext == ".exe" || ext == ".lnk" || ext == ".bat" || ext == ".cmd" || ext == ".url");
        if (!ok) { PushToast(app, "Unsupported file: " + FileTitleFromPath(p), 2); Audio::Play(Sfx::Error); continue; }
        if (AddGame(app, "", p, true)) ++added;
    }
    if (added > 1) PushToast(app, std::to_string(added) + " games added", 1);
}

bool BrowseExe(HWND hwnd, char* outPath, size_t maxLen, char* outName, size_t nameMaxLen) {
    OPENFILENAMEA ofn = {};
    char fileBuf[512] = "";
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = "Games & Shortcuts (*.exe;*.lnk;*.bat)\0*.exe;*.lnk;*.bat\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = sizeof(fileBuf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!::GetOpenFileNameA(&ofn)) return false;

    std::snprintf(outPath, maxLen, "%s", fileBuf);
    if (outName && outName[0] == '\0') {
        std::string title = FileTitleFromPath(fileBuf);
        std::snprintf(outName, nameMaxLen, "%s", title.c_str());
    }
    return true;
}

} // namespace ui
