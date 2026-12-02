#include "UIInternal.h"
#include "../resource.h"
#include "../Browser.h"
#include "../AdBlock.h"
#include "../Downloader.h"

// Frame orchestration: updates state, routes input to the right layer
// (splash > launch animation > dialogs > home), then draws everything in order.

using namespace ui;

void InitUI(AppState& app) {
    app.settings.Load();
    Browser::SetAdBlockEnabled(app.settings.adBlock);
    AdBlock::InitAsync();   // Brave engine: load filter lists in the background
    Downloader::InitAsync();
    Downloader::SetSpeedLimitMB(app.settings.dlLimitMB);   // aria2 engine: spawn in the background
    ApplyAccent(app.settings.accent);
    Browser::SetChromeBackend(app.settings.browserEngine == 1);
    Browser::SetRestoreTabs(app.settings.restoreTabs);
    Browser::SetChromeSens(app.settings.stickSens / 100.0f, app.settings.scrollSens / 100.0f);
    app.library.Load();
    EnsureYouTubeEntry(app);          // exactly one built-in YouTube entry, always first

    Audio::Init();
    ApplySettingsToAudio(app);
    app.input.Init();

    app.logoTex = LoadLogoTexture(app.hInstance);

    RebuildOrder(app, -1);
    app.selected = 0;                 // first game (or the "Add Game" tile when the library is empty)
    app.zone = 1;
    app.bootT = 0.0f;
    app.bootDone = false;
    app.introT = 0.0f;
}

void ShutdownUI(AppState& app) {
    app.settings.Save();
    if (app.logoTex) { app.logoTex->Release(); app.logoTex = nullptr; }
    ReleaseIcons();
    app.input.Shutdown();
    Audio::Shutdown();
}

void RenderMainUI(AppState& app, float dt, float t) {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 wp(0, 0);
    const ImVec2 ws = io.DisplaySize;
    if (ws.x < 8 || ws.y < 8) return;

    // ---- per-frame globals ----
    S = std::clamp(std::min(ws.x / 1280.0f, ws.y / 720.0f), 0.75f, 1.8f);
    fReg = app.fontBig;
    fBold = app.fontBold;
    dt = std::min(dt, 0.05f);

    // ---- input ----
    app.input.Update(app.hwnd, app.wantsTextInput, app.settings.swapConfirmBack);
    const NavSignals nav = app.input.Nav();

    PadEvent pe;
    while (app.input.PopPadEvent(&pe)) {
        PushToast(app, (pe.connected ? "Controller connected: " : "Controller disconnected: ") + pe.name, pe.connected ? 1 : 0);
        Audio::Play(pe.connected ? Sfx::Connect : Sfx::Disconnect);
        app.padChipFlash = 1.2f;
    }

    if (nav.fullscreen) {
        app.settings.fullscreen = !app.settings.fullscreen;
        app.fullscreenDirty = true;
        app.settings.Save();
        Audio::Play(Sfx::Toggle);
    }

    // ---- boot sequence ----
    if (!app.bootDone) {
        if (!app.bootSoundPlayed) { Audio::Play(Sfx::Boot); app.bootSoundPlayed = true; }
        app.bootT += dt;
        if (nav.any() && app.bootT > 0.6f && app.bootT < 2.3f) app.bootT = 2.3f;   // skip splash
        if (app.bootT >= 3.0f) app.bootDone = true;
    }
    if (app.bootT >= 2.2f) app.introT = std::min(3.0f, app.introT + dt * 0.9f);

    // ---- layer routing ----
    const bool dialogOpen = app.addOpen || app.setOpen || app.dlOpen;
    if (app.bootDone && !app.launching) {
        if (app.oskOpen)      HandleOskNav(app, nav);
        else if (app.dlOpen)       HandleDownloadsNav(app, nav);
        else if (app.browserOpen)  HandleBrowserNav(app, nav, dt);
        else if (app.padMenuOpen)  HandlePadMenuNav(app, nav);
        else if (app.addOpen)      HandleAddNav(app, nav);
        else if (app.setOpen) HandleSettingsNav(app, nav);
        else {
            HandleMainNav(app, nav);
            float wheel = io.MouseWheel + io.MouseWheelH;
            if (wheel > 0.0f)      MoveSelection(app, -1);
            else if (wheel < 0.0f) MoveSelection(app, +1);
        }
    }

    // ---- state upkeep ----
    if (app.orderDirty && !app.launching) RebuildOrder(app, SelectedLib(app));
    app.heroBtn = std::clamp(app.heroBtn, 0, HeroButtonCount(app) - 1);
    if (app.selected != app.lastSelected) {
        app.heroT = 0.0f;
        app.lastSelected = app.selected;
        app.removeArmed = 0.0f;
    }
    ProcessDrops(app);
    UpdateLaunch(app, dt);
    UpdateEffects(app, dt);

    // accent follows the selected game
    {
        int lib = SelectedLib(app);
        ImVec4 target = (lib >= 0) ? GameAccent(app.library.games[lib]) : kBlue;
        app.accent.x = Damp(app.accent.x, target.x, dt, 3.0f);
        app.accent.y = Damp(app.accent.y, target.y, dt, 3.0f);
        app.accent.z = Damp(app.accent.z, target.z, dt, 3.0f);
    }

    const bool allowMouse = app.bootDone && !app.launching && !dialogOpen && app.addT < 0.05f && app.setT < 0.05f;
    const bool allowMouseHome = allowMouse && !app.padMenuOpen;   // ribbon/hero rest while the pad menu is up

    // ---- draw: home screen window ----
    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##Home", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    DrawBackground(app, dl, wp, ws, t, dt);
    if (app.browserOpen) {
        DrawBrowserBar(app, dl, wp, ws, dt, t, app.bootDone && !app.launching);
    } else if (app.introT > 0.0f) {
        DrawRibbon(app, dl, wp, ws, dt, t, allowMouseHome);
        DrawHero(app, dl, wp, ws, dt, t, allowMouseHome);
        DrawTopBar(app, dl, wp, ws, dt, t, allowMouse);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);

    // ---- dialogs (real ImGui windows) ----
    if (!app.addOpen && app.addT <= 0.0f) app.wantsTextInput = false;
    DrawAddModal(app, wp, ws, dt, t);
    DrawDownloadsPanel(app, wp, ws, dt, t);
    // keep the TopBar download badge fresh while the panel is closed
    static float s_dlBadgeAcc = 0.0f;
    s_dlBadgeAcc += dt;
    if (s_dlBadgeAcc > 2.0f && !app.dlOpen) { s_dlBadgeAcc = 0.0f; Downloader::PollLight(); }
    DrawSettings(app, wp, ws, dt, t);
    if (!app.addOpen) app.wantsTextInput = false;

    // ---- foreground layer: effects, legend, launch animation, toasts, splash ----
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    DrawRippleSparks(app, fg);
    if (!app.browserOpen) {
        int ctx = app.setOpen ? 2 : (app.addOpen ? 1 : 0);
        int lib = SelectedLib(app);
        DrawLegend(app, fg, wp, ws, ctx, lib >= 0 ? "Play" : "Add Game", dt);
    }
    DrawLaunchOverlay(app, fg, wp, ws, t);
    if (app.oskOpen) DrawOsk(app, fg, wp, ws, t);
    DrawToasts(app, fg, wp, ws);
    if (!app.bootDone) DrawSplash(app, fg, wp, ws);
}
