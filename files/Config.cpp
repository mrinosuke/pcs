#include "Config.h"
#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>

static std::string AppDataDir() {
    const char* appdata = std::getenv("APPDATA");
    return appdata ? std::string(appdata) : std::string(".");
}

std::string ConfigDir() { return AppDataDir() + "\\PCStation"; }

void EnsureConfigDir() {
    // One-time migration: the launcher used to store its data in %APPDATA%\Input.
    // If the new PCStation folder does not exist yet but the old one does, move it
    // over so the user's games and settings carry across the rebrand untouched.
    std::string dir = ConfigDir();
    if (::GetFileAttributesA(dir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::string old = AppDataDir() + "\\Input";
        if (::GetFileAttributesA(old.c_str()) != INVALID_FILE_ATTRIBUTES)
            ::MoveFileA(old.c_str(), dir.c_str());
    }
    CreateDirectoryA(dir.c_str(), nullptr);
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
std::string LauncherSettings::Path() { return ConfigDir() + "\\settings.cfg"; }

bool LauncherSettings::Save() const {
    EnsureConfigDir();
    std::ofstream f(Path(), std::ios::trunc);
    if (!f.is_open()) return false;
    f << "sound " << (soundEnabled ? 1 : 0) << "\n";
    f << "volume " << volumePct << "\n";
    f << "fullAnimations " << (fullAnimations ? 1 : 0) << "\n";
    f << "fullscreen " << (fullscreen ? 1 : 0) << "\n";
    f << "swapConfirmBack " << (swapConfirmBack ? 1 : 0) << "\n";
    f << "minimizeOnLaunch " << (minimizeOnLaunch ? 1 : 0) << "\n";
    f << "rumbleFeedback " << (rumbleFeedback ? 1 : 0) << "\n";
    f << "adBlock " << (adBlock ? 1 : 0) << "\n";
    f << "dlLimitMB " << dlLimitMB << "\n";
    f << "dlEngine " << dlEngine << "\n";
    f << "accent " << accent << "\n";
    f << "autoStart " << (autoStart ? 1 : 0) << "\n";
    f << "desktopShortcut " << (desktopShortcut ? 1 : 0) << "\n";
    f << "browserEngine " << browserEngine << "\n";
    f << "stickSens " << stickSens << "\n";
    f << "scrollSens " << scrollSens << "\n";
    f << "browserHome " << browserHome << "\n";
    f << "restoreTabs " << (restoreTabs ? 1 : 0) << "\n";
    return true;
}

bool LauncherSettings::Load() {
    std::ifstream f(Path());
    if (!f.is_open()) return false;
    std::string key;
    int value;
    while (f >> key >> value) {
        if (key == "sound") soundEnabled = (value != 0);
        else if (key == "volume") volumePct = std::clamp(value, 0, 100);
        else if (key == "fullAnimations") fullAnimations = (value != 0);
        else if (key == "fullscreen") fullscreen = (value != 0);
        else if (key == "swapConfirmBack") swapConfirmBack = (value != 0);
        else if (key == "minimizeOnLaunch") minimizeOnLaunch = (value != 0);
        else if (key == "rumbleFeedback") rumbleFeedback = (value != 0);
        else if (key == "adBlock") adBlock = (value != 0);
        else if (key == "dlLimitMB") dlLimitMB = std::clamp(value, 0, 500);
        else if (key == "dlEngine") dlEngine = std::clamp(value, 0, 2);
        else if (key == "accent") accent = std::clamp(value, 0, 5);
        else if (key == "autoStart") autoStart = (value != 0);
        else if (key == "desktopShortcut") desktopShortcut = (value != 0);
        else if (key == "browserEngine") browserEngine = value;
        else if (key == "stickSens") stickSens = value;
        else if (key == "scrollSens") scrollSens = value;
        else if (key == "browserHome") browserHome = value;
        else if (key == "restoreTabs") restoreTabs = (value != 0);
        // anything else (old mapper keys such as padType/turbo/...) is ignored
    }
    return true;
}

// ---------------------------------------------------------------------------
// Game library
// ---------------------------------------------------------------------------
std::string GameLibrary::Path() { return ConfigDir() + "\\games.cfg"; }

bool GameLibrary::Contains(const std::string& exePath) const {
    for (const auto& g : games) {
        if (_stricmp(g.exePath.c_str(), exePath.c_str()) == 0) return true;
    }
    return false;
}

bool GameLibrary::Save() const {
    EnsureConfigDir();
    std::ofstream f(Path(), std::ios::trunc);
    if (!f.is_open()) return false;
    for (const auto& g : games) {
        std::string cleanName = g.name;
        std::string cleanPath = g.exePath;
        for (char& ch : cleanName) if (ch == '|' || ch == '\n' || ch == '\r') ch = ' ';
        for (char& ch : cleanPath) if (ch == '|' || ch == '\n' || ch == '\r') ch = ' ';
        f << "-1|1|" << cleanName << "|" << cleanPath << "|" << g.lastPlayed << "|" << g.playCount << "|" << (g.favorite ? 1 : 0) << "\n";
    }
    return true;
}

bool GameLibrary::Load() {
    games.clear();
    std::ifstream f(Path());
    if (!f.is_open()) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();

        // split on '|' (Windows paths cannot contain it, names have it stripped on save)
        std::vector<std::string> parts;
        size_t start = 0;
        while (true) {
            size_t p = line.find('|', start);
            if (p == std::string::npos) { parts.push_back(line.substr(start)); break; }
            parts.push_back(line.substr(start, p - start));
            start = p + 1;
        }
        if (parts.size() < 4) continue;   // padPref|autoStart|name|path[|lastPlayed|playCount]

        GameEntry g;
        g.name    = parts[2];
        g.exePath = parts[3];
        if (parts.size() > 4) g.lastPlayed = std::atoll(parts[4].c_str());
        if (parts.size() > 5) g.playCount  = std::atoi(parts[5].c_str());
        if (parts.size() > 6) g.favorite   = (std::atoi(parts[6].c_str()) != 0);
        if (!g.name.empty() && !g.exePath.empty()) games.push_back(std::move(g));
    }
    return true;
}
