#pragma once
#include <string>
#include <vector>
#include <cstdint>

// ---------------------------------------------------------------------------
// Launcher settings (remembered between runs) - %APPDATA%\PCStation\settings.cfg
// Old controller-mapper keys in an existing settings.cfg are simply ignored.
// ---------------------------------------------------------------------------
struct LauncherSettings {
    bool soundEnabled      = true;
    int  volumePct         = 70;     // 0..100
    bool fullAnimations    = true;   // false = "Reduced" (fewer particles, no shooting stars)
    bool fullscreen        = false;
    bool swapConfirmBack   = false;  // true = Circle/B confirms, Cross/A goes back (Japan style)
    bool minimizeOnLaunch  = false;  // minimize the launcher after a game starts
    bool rumbleFeedback    = true;   // tiny controller rumble on launch / errors
    bool adBlock           = true;   // Brave-style ad block inside the YouTube browser
    int  dlLimitMB         = 0;      // download speed limit in MB/s (0 = unlimited)
    int  dlEngine          = 0;      // download engine: 0 Auto, 1 Built-in, 2 aria2 only
    int  accent            = 0;      // accent color preset (see ui::ApplyAccent)
    bool autoStart         = false;  // launch PC Station when Windows starts
    bool desktopShortcut   = false;  // keep a "PC Station" shortcut on the Desktop
    int  browserEngine     = 0;      // web engine: 0 = built-in (WebView2), 1 = Chrome
    int  stickSens         = 100;    // web cursor speed, percent (25-300)
    int  scrollSens        = 100;    // web scroll speed, percent (25-300)
    int  browserHome       = 0;      // new-tab page: 0 Google, 1 YouTube, 2 DuckDuckGo
    bool restoreTabs       = true;   // reopen last session's tabs in the built-in browser

    static std::string Path();
    bool Load();
    bool Save() const;
};

// ---------------------------------------------------------------------------
// Game library entry - %APPDATA%\PCStation\games.cfg
// Line format (still readable by the old app):
//   -1|1|<name>|<exePath>|<lastPlayedUnix>|<playCount>
// ---------------------------------------------------------------------------
struct GameEntry {
    std::string name;
    std::string exePath;
    int64_t lastPlayed = 0;   // unix time, 0 = never
    int     playCount  = 0;
    bool    favorite   = false;   // pinned ahead of other games in the ribbon
};

class GameLibrary {
public:
    std::vector<GameEntry> games;

    static std::string Path();
    bool Load();
    bool Save() const;
    bool Contains(const std::string& exePath) const;
};

// Creates %APPDATA%\PCStation\ if needed and returns its path.
std::string ConfigDir();
void EnsureConfigDir();
