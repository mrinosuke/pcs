#include "UIInternal.h"

// Which button does what on the home screen.
//   Zones: 0 = top bar, 1 = game ribbon, 2 = Play / Folder / Remove buttons.

namespace ui {

void MoveSelection(AppState& app, int dir) {
    int n = (int)app.order.size();
    int next = app.selected + dir;
    if (next < 0 || next > n) {
        app.edgeBump = (dir > 0) ? 1.0f : -1.0f;               // little "bounce" at the ends
        Audio::Play(Sfx::Move, 0.55f, 0.65f);
        return;
    }
    app.selected = next;
    app.heroDir = dir;
    app.removeArmed = 0.0f;
    Audio::Play(Sfx::Move, 1.0f, 1.0f + 0.02f * (float)(next % 5));
}

void ActivateSelected(AppState& app) {
    int lib = SelectedLib(app);
    ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
    if (lib >= 0) {
        StartLaunch(app, lib);
    } else {
        SpawnRipple(app, c, kCyan, P(150));
        OpenAdd(app);
    }
}

void HandleMainNav(AppState& app, const NavSignals& nav) {
    const int lib = SelectedLib(app);

    // ---- global shortcuts ----
    if (nav.settings) { OpenSettings(app); return; }
    if (nav.add)      { OpenAdd(app); return; }
    if (nav.l1)       CycleSort(app, -1);
    if (nav.r1)       CycleSort(app, +1);
    if (nav.remove && lib >= 0) { app.zone = 2; app.heroBtn = 3; ActivateHero(app, 3); return; }

    switch (app.zone) {
    case 0:   // ---- top bar (0 Games, 1 Add Game, 2 Settings, 3 controller chip) ----
        if (nav.left)  { app.topBtn = (app.topBtn + 3) % 4; Audio::Play(Sfx::Tab); }
        if (nav.right) { app.topBtn = (app.topBtn + 1) % 4; Audio::Play(Sfx::Tab); }
        if (nav.down || nav.back) { app.zone = 1; Audio::Play(Sfx::Move); }
        if (nav.confirm) {
            if (app.topBtn == 0) { app.zone = 1; Audio::Play(Sfx::Tab); }
            else if (app.topBtn == 1) OpenAdd(app);
            else if (app.topBtn == 2) OpenSettings(app);
            else {
                if (app.input.PadCount() > 0) {
                    app.padMenuCursor = app.input.SelectedPad();
                    app.padMenuOpen = true;
                    Audio::Play(Sfx::Open);
                } else {
                    PushToast(app, "No controller connected", 0);
                    Audio::Play(Sfx::Error);
                }
            }
        }
        break;

    case 1:   // ---- ribbon ----
        if (nav.left)  MoveSelection(app, -1);
        if (nav.right) MoveSelection(app, +1);
        if (nav.up)    { app.zone = 0; app.topBtn = 0; Audio::Play(Sfx::Move); }
        if (nav.down || nav.options) { app.zone = 2; app.heroBtn = 0; Audio::Play(Sfx::Move); }
        if (nav.confirm) ActivateSelected(app);
        break;

    case 2: { // ---- hero buttons ----
        int count = HeroButtonCount(app);
        int old = app.heroBtn;
        if (nav.left)  app.heroBtn = std::max(0, app.heroBtn - 1);
        if (nav.right) app.heroBtn = std::min(count - 1, app.heroBtn + 1);
        if (app.heroBtn != old) { app.removeArmed = 0.0f; Audio::Play(Sfx::Move); }
        else if (nav.left || nav.right) Audio::Play(Sfx::Move, 0.55f, 0.65f);
        if (nav.up || nav.back || nav.options) { app.zone = 1; app.removeArmed = 0.0f; Audio::Play(Sfx::Back); }
        if (nav.confirm) {
            ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
            if (app.heroBtn == 0) SpawnRipple(app, c, kCyan, P(140));
            ActivateHero(app, app.heroBtn);
        }
        break;
    }
    }
}

void HandlePadMenuNav(AppState& app, const NavSignals& nav) {
    int count = app.input.PadCount();
    if (count <= 0) { app.padMenuOpen = false; return; }
    app.padMenuCursor = std::clamp(app.padMenuCursor, 0, count - 1);
    if (nav.back || nav.settings) { app.padMenuOpen = false; Audio::Play(Sfx::Close); return; }
    if (nav.up)   { app.padMenuCursor = (app.padMenuCursor + count - 1) % count; Audio::Play(Sfx::Move); }
    if (nav.down) { app.padMenuCursor = (app.padMenuCursor + 1) % count; Audio::Play(Sfx::Move); }
    if (nav.confirm) {
        app.input.SelectPad(app.padMenuCursor);
        app.input.PlaySelectFeedback();
        PushToast(app, "Controller: " + app.input.PadName(), 1);
        Audio::Play(Sfx::Select);
        app.padMenuOpen = false;
    }
}

} // namespace ui
