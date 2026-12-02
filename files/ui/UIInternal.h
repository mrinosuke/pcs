#pragma once
// Shared declarations for all files inside files/ui/.
// Every UI piece lives in its own .cpp so it is easy to change one thing at a time:
//
//   Common.cpp         colors, easing, springs, text helpers
//   Theme.cpp          ImGui theme + font loading
//   Icons.cpp          game icon textures, accent colors, game "art" drawing
//   Glyphs.cpp         controller / keyboard button glyphs + bottom legend bar
//   Background.cpp     animated background (aurora, glows, stars, vignette)
//   Effects.cpp        ripples, sparks, toast notifications
//   Splash.cpp         boot splash animation
//   Library.cpp        add / remove / sort / launch logic, drag & drop
//   TopBar.cpp         top navigation pills, controller chip, clock
//   Ribbon.cpp         horizontal game tile ribbon
//   Hero.cpp           big title, info, Play / Folder / Remove buttons, poster
//   LaunchOverlay.cpp  "launching game" animation
//   AddModal.cpp       Add Game dialog
//   Settings.cpp       settings side panel
//   Navigation.cpp     which button does what (gamepad / keyboard / mouse)
//   UI.cpp             frame orchestration (RenderMainUI)

#include "../UI.h"
#include "../Audio.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace ui {

// ---- palette -------------------------------------------------------------
extern const ImVec4 kText, kMuted, kBlue, kBlueHover, kGreen, kAmber, kRed;
extern ImVec4 kCyan;   // the accent color - switchable in Settings
void ApplyAccent(int idx);
const char* AccentName(int idx);

// ---- per-frame globals (set in UI.cpp every frame) ------------------------
extern float S;                 // UI scale (window size / 1280x720)
extern ImFont* fReg;            // 32px regular, scaled down when drawn
extern ImFont* fBold;           // 32px bold
inline float P(float v) { return v * S; }

// ---- math / easing --------------------------------------------------------
float Clamp01(float x);
float Lerp(float a, float b, float t);
float EaseOutCubic(float t);
float EaseOutBack(float t);
float EaseInOut(float t);
float Damp(float a, float b, float dt, float speed);        // frame-rate independent smoothing
void  Spring(float& pos, float& vel, float target, float dt); // slightly under-damped spring
ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t);

// ---- colors ---------------------------------------------------------------
ImU32 Col(const ImVec4& c, float alphaMul = 1.0f);
ImU32 ColA(ImU32 c, float alphaMul);

// ---- text -----------------------------------------------------------------
float TextW(ImFont* f, float size, const char* s);
void  Text(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 col, const char* s);
void  TextCenter(ImDrawList* dl, ImFont* f, float size, ImVec2 center, ImU32 col, const char* s);
std::string FitText(ImFont* f, float size, const std::string& s, float maxW);

// ---- icons ----------------------------------------------------------------
ID3D11ShaderResourceView* GetIconTexture(const std::string& exePath);
ImVec4 GameAccent(const GameEntry& g);
void DrawGameArt(ImDrawList* dl, const GameEntry& g, ImVec2 mn, ImVec2 mx, float round, float alpha);
void ReleaseIcons();
ID3D11ShaderResourceView* LoadLogoTexture(HINSTANCE hInst);   // app icon as a texture (boot splash)
float LogoAspect();                                           // width / height of the trimmed logo

// ---- glyphs / legend ------------------------------------------------------
enum class Action { Confirm, Back, Add, Options, Sort, Settings, Fullscreen, Move };
// dl == nullptr -> only measure. Returns the width used.
float DrawHint(ImDrawList* dl, const AppState& app, float x, float y, Action a, const char* label, float alpha);
// context: 0 = home, 1 = add dialog, 2 = settings panel
void DrawLegend(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, int context, const char* confirmLabel, float dt);

// ---- background / effects -------------------------------------------------
void DrawBackground(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float t, float dt);
void SpawnRipple(AppState& app, ImVec2 pos, const ImVec4& col, float maxR);
void SpawnSparks(AppState& app, ImVec2 pos, const ImVec4& col, int count, float speed = 1.0f);
void UpdateEffects(AppState& app, float dt);
void DrawRippleSparks(AppState& app, ImDrawList* dl);
void DrawToasts(AppState& app, ImDrawList* fg, ImVec2 wp, ImVec2 ws);
void DrawSplash(AppState& app, ImDrawList* fg, ImVec2 wp, ImVec2 ws);

// ---- library logic (Library.cpp) -------------------------------------------
void RebuildOrder(AppState& app, int keepLib);              // keepLib: library index to keep selected, -1 none
int  SelectedLib(const AppState& app);                      // -1 when the "Add Game" tile is selected
void SelectLib(AppState& app, int lib);
void CycleSort(AppState& app, int dir);
const char* SortName(int mode);
bool AddGame(AppState& app, const std::string& name, const std::string& path, bool toast);
void RemoveSelected(AppState& app);
void StartLaunch(AppState& app, int lib);
void UpdateLaunch(AppState& app, float dt);
void OpenFolder(AppState& app, int lib);
void ProcessDrops(AppState& app);
bool BrowseExe(HWND hwnd, char* outPath, size_t maxLen, char* outName, size_t nameMaxLen);
// ---- built-in YouTube entry (exactly one, pinned first, opens in Chrome) ----
bool IsYouTube(const GameEntry& g);
void EnsureYouTubeEntry(AppState& app);
void OpenYouTube(AppState& app, bool inBrowser);   // false = Chrome app mode, true = default browser
void OpenLinkExternal(AppState& app, const std::string& url, const std::string& label);  // Chrome --app window, else default browser
void OpenLinkInBrowser(AppState& app, const std::string& url, const std::string& label); // embedded WebView2 with ad blocking
std::string FindChromePath();
std::string FormatAgo(int64_t unixTime);
std::string FileTitleFromPath(const std::string& path);

// ---- panels ---------------------------------------------------------------
void DrawTopBar(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse);
void DrawRibbon(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse);
void DrawHero(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse);
void DrawLaunchOverlay(AppState& app, ImDrawList* fg, ImVec2 wp, ImVec2 ws, float t);
void DrawAddModal(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t);
void DrawDownloadsPanel(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t);
void OpenDownloads(AppState& app);
void CloseDownloads(AppState& app);
void HandleDownloadsNav(AppState& app, const NavSignals& nav);
void OpenOsk(AppState& app, int target);
void DrawOsk(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float t);
void HandleOskNav(AppState& app, const NavSignals& nav);
void DrawSettings(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t);

void ApplySettingsToAudio(AppState& app);
void OpenAdd(AppState& app);
void CloseAdd(AppState& app);
void OpenSettings(AppState& app);
void CloseSettings(AppState& app);

// ---- navigation (Navigation.cpp / AddModal.cpp / Settings.cpp) ---------------
void ActivateSelected(AppState& app);            // confirm on the selected tile
void ActivateHero(AppState& app, int btn);       // 0 Play/Add, 1 Open Folder, 2 Remove
int  HeroButtonCount(const AppState& app);
void HandleMainNav(AppState& app, const NavSignals& nav);
void HandleBrowserNav(AppState& app, const NavSignals& nav, float dt);   // controller control of the embedded page
void DrawBrowserBar(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse);
void CloseBrowser(AppState& app);
void HandlePadMenuNav(AppState& app, const NavSignals& nav);
void HandleAddNav(AppState& app, const NavSignals& nav);
void HandleSettingsNav(AppState& app, const NavSignals& nav);
void MoveSelection(AppState& app, int dir);

} // namespace ui
