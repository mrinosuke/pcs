#pragma once
#include "imgui.h"
#include "Config.h"
#include "HubData.h"
#include "Input.h"
#include <d3d11.h>
#include <windows.h>
#include <string>
#include <vector>

struct Toast {
    std::string text;
    int   kind = 0;          // 0 info, 1 success, 2 error
    float age = 0.0f;
    float life = 3.2f;
    float slotY = 0.0f;      // smoothly animated stack position
};

struct Ripple { ImVec2 pos; float age; float maxR; ImU32 col; };

struct Spark  { ImVec2 pos; ImVec2 vel; float age; float life; ImU32 col; float size; };

struct AppState {
    // ---- data ----
    LauncherSettings settings;
    GameLibrary library;
    InputManager input;
    HWND hwnd = nullptr;
    HINSTANCE hInstance = nullptr;

    // ---- requests to main.cpp ----
    bool quitRequested = false;
    bool fullscreenDirty = false;      // settings.fullscreen changed -> main applies it
    bool minimizeRequested = false;

    // ---- fonts ----
    ImFont* fontRegular = nullptr;     // 18 px, used by ImGui widgets
    ImFont* fontBig = nullptr;         // 32 px regular (scaled down for custom drawing)
    ImFont* fontBold = nullptr;        // 32 px bold
    ImFont* fontMono = nullptr;        // unused fallback slot

    // ---- boot splash / intro ----
    float bootT = 0.0f;
    bool  bootDone = false;
    bool  bootSoundPlayed = false;
    float introT = 0.0f;               // 0..1+ after boot: staggered UI fade-in
    ID3D11ShaderResourceView* logoTex = nullptr;

    // ---- navigation ----
    int   sortMode = 0;                // 0 = library order, 1 = recently played, 2 = A-Z
    char  libQuery[128] = "";          // library search text (top bar)
    bool  libFavOnly = false;          // library filter: favorites only
    std::vector<int> order;            // display index -> library index
    bool  orderDirty = true;
    int   selected = 0;                // display index; == order.size() means "Add Game" tile
    int   zone = 1;                    // 0 top bar, 1 ribbon, 2 hero buttons
    int   topBtn = 0;                  // 0 Games, 1 Add Game, 2 Settings
    int   heroBtn = 0;                 // 0 Play, 1 Open Folder, 2 Remove
    float removeArmed = 0.0f;          // seconds left in "press again to remove"

    // ---- ribbon animation ----
    float scroll = 0.0f;
    std::vector<float> tileSel, tileVel;   // spring state per library index
    float addTileSel = 0.0f, addTileVel = 0.0f;
    float edgeBump = 0.0f;                 // small shake when pushing past the ends
    int   lastSelected = -2;
    float heroT = 1.0f;                    // 0..1 hero cross-fade / slide
    int   heroDir = 1;
    float sortChipT = 0.0f;
    ImVec2 selTileMin = ImVec2(0, 0), selTileMax = ImVec2(0, 0);

    // ---- colors / background ----
    ImVec4 accent = ImVec4(0.0f, 0.44f, 0.91f, 1.0f);
    float pillX = 0.0f, pillW = 0.0f;      // sliding highlight in the top bar

    // ---- embedded browser (YouTube inside the app) ----
    bool  browserOpen = false;
    float browserCursorX = -1.0f, browserCursorY = -1.0f;   // client px, -1 = center on open
    float browserWheelAcc = 0.0f;

    // ---- controller selector (clickable chip in the top bar) ----
    bool  padMenuOpen = false;
    int   padMenuCursor = 0;
    float padMenuT = 0.0f;                 // 0..1 open animation
    ImVec2 padChipMin = ImVec2(0, 0), padChipMax = ImVec2(0, 0);
    float shootT = -1.0f; float shootNext = 4.0f; float shootSeed = 0.0f;
    float padChipFlash = 0.0f;

    // ---- launch animation ----
    bool  launching = false;
    float launchT = 0.0f;
    bool  launchFired = false;
    int   launchLib = -1;
    ImVec2 launchFromMin = ImVec2(0, 0), launchFromMax = ImVec2(0, 0);

    // ---- add-game hub ----
    bool  addOpen = false;
    float addT = 0.0f;
    int   addFocus = 0;                // legacy manual-add buttons: 0 Browse, 1 Add, 2 Cancel
    char  newName[128] = "";
    char  newPath[512] = "";
    int   addTab = 0;                  // 0 Local, 1 Official, 2 Unofficial, 3 PCS
    int   addZone = 1;                 // 0 = tab column, 1 = content
    int   addCursor = 0;               // cursor inside the content list
    int   addTop = 0;                  // first visible row (scroll window)
    std::vector<DetectedGame> localGames;
    std::vector<LinkCard> unofficialCards;
    std::vector<LinkCard> pcsCards;
    bool  linkAskOpen = false;         // "open in built-in or Chrome?" dialog
    int   linkAskCursor = 0;           // 0 built-in (recommended), 1 Chrome
    std::string linkAskUrl, linkAskLabel;
    bool  pcsFormOpen = false;         // PCS "add new game" form
    bool  bmOpen = false;              // browser bookmarks panel
    bool  bookmarksLoaded = false;
    std::vector<LinkCard> bookmarks;
    bool  histOpen = false;            // browser history panel
    bool  histLoaded = false;
    std::vector<LinkCard> history;     // visited pages, most recent first
    bool  pcsPickOpen = false;         // PCS "which source?" picker
    int   pcsPickCursor = 0;
    int   pcsPickCard = -1;
    char  pcsName[128] = "";
    char  pcsUrl[512] = "";
    char  pcsIcon[512] = "";
    std::string browserFallbackUrl;    // opened externally if WebView2 fails

    // ---- downloads panel (aria2 engine) ----
    bool  dlOpen = false;
    float dlT = 0.0f;
    int   dlCursor = 0;                // 0 = Paste & Add, 1.. = download items
    char  dlUrl[1024] = "";
    // ---- on-screen keyboard ----
    bool  oskOpen = false;
    int   oskTarget = 0;   // 0 search, 1 address, 2 download URL, 3 PCS name, 4 PCS link, 5 PCS icon
    char  oskBuf[1024] = "";
    int   oskRow = 1, oskCol = 0;
    bool  oskShift = false;
    float dlPollAcc = 0.0f;
    int   flashLib = -1;
    float flashT = 0.0f;

    // ---- settings panel ----
    bool  setOpen = false;
    float setT = 0.0f;
    int   setCursor = 0;
    int   setTab = 0;   // Settings tab: 0 General, 1 Browser
    float setHiY = 0.0f;

    // ---- misc animation lists ----
    std::vector<Toast> toasts;
    std::vector<Ripple> ripples;
    std::vector<Spark> sparks;
    float heroBtnAnim[4] = {0, 0, 0, 0};
    float legendFade = 1.0f;
    int   legendMode = -1;
    float topBtnAnim[3] = {0, 0, 0};
    float lastMoveSfx = -1.0f;

    bool  wantsTextInput = false;      // ImGui text field active -> mute keyboard navigation
};

void LoadAppFonts(AppState& app);
void ApplyTheme();
void InitUI(AppState& app);                       // after D3D + ImGui init
void ShutdownUI(AppState& app);
void RenderMainUI(AppState& app, float dt, float t);
void QueueDroppedFile(const std::string& path);   // drag & drop from Explorer
void PushToast(AppState& app, const std::string& msg, int kind = 0);
ID3D11Device* GetD3D11Device();
