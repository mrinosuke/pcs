#include "UIInternal.h"

// Controller button glyphs (PlayStation shapes / Xbox letters), keyboard key caps
// and the bottom "legend" bar that changes with the device you used last.

namespace ui {
namespace {

enum class Face { South, East, West, North };

// 0 = PlayStation glyphs, 1 = Xbox/Switch letters, 2 = keyboard + mouse
int GlyphMode(const AppState& app) {
    if (app.input.LastSource() == InputSource::Gamepad && app.input.PadCount() > 0) {
        PadFamily f = app.input.Family();
        return (f == PadFamily::Xbox || f == PadFamily::Switch) ? 1 : 0;
    }
    return 2;
}

void DrawFace(ImDrawList* dl, ImVec2 c, float r, Face f, int mode, float a) {
    auto A = [&](int v) { return (int)(v * a); };
    if (mode == 0) {
        dl->AddCircleFilled(c, r, IM_COL32(18, 26, 44, A(235)), 28);
        dl->AddCircle(c, r, IM_COL32(210, 225, 255, A(150)), 28, 1.5f);
        float s = r * 0.46f;
        if (f == Face::South) {                       // cross
            ImU32 col = IM_COL32(100, 175, 255, A(255));
            dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, 2.2f);
            dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), col, 2.2f);
        } else if (f == Face::East) {                 // circle
            dl->AddCircle(c, s * 1.05f, IM_COL32(255, 100, 110, A(255)), 20, 2.2f);
        } else if (f == Face::West) {                 // square
            dl->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), IM_COL32(240, 125, 215, A(255)), 1.0f, 0, 2.2f);
        } else {                                      // triangle
            dl->AddTriangle(ImVec2(c.x, c.y - s * 1.1f), ImVec2(c.x - s * 1.05f, c.y + s * 0.85f),
                            ImVec2(c.x + s * 1.05f, c.y + s * 0.85f), IM_COL32(85, 235, 150, A(255)), 2.2f);
        }
    } else {
        ImU32 col = IM_COL32(100, 220, 110, A(255));
        const char* txt = "A";
        if (f == Face::East)  { col = IM_COL32(245, 90, 90, A(255));  txt = "B"; }
        if (f == Face::West)  { col = IM_COL32(75, 165, 255, A(255)); txt = "X"; }
        if (f == Face::North) { col = IM_COL32(250, 205, 70, A(255)); txt = "Y"; }
        dl->AddCircleFilled(c, r, IM_COL32(18, 26, 44, A(235)), 28);
        dl->AddCircle(c, r, col, 28, 1.8f);
        TextCenter(dl, fBold, r * 1.25f, c, col, txt);
    }
}

// Rounded cap with a label (keyboard key, shoulder button, Start/Options pill).
float DrawCap(ImDrawList* dl, float x, float yc, const char* label, float a) {
    float size = P(11);
    float w = TextW(fBold, size, label) + P(13);
    float h = P(19);
    if (dl) {
        ImVec2 mn(x, yc - h * 0.5f), mx(x + w, yc + h * 0.5f);
        dl->AddRectFilled(mn, mx, IM_COL32(24, 34, 58, (int)(200 * a)), P(5));
        dl->AddRect(mn, mx, IM_COL32(170, 195, 240, (int)(110 * a)), P(5), 0, 1.1f);
        TextCenter(dl, fBold, size, ImVec2(x + w * 0.5f, yc), IM_COL32(235, 242, 255, (int)(255 * a)), label);
    }
    return w;
}

void DrawDpad(ImDrawList* dl, ImVec2 c, float r, float a) {
    float t = r * 0.38f;
    ImU32 col = IM_COL32(220, 232, 255, (int)(235 * a));
    dl->AddRectFilled(ImVec2(c.x - t, c.y - r), ImVec2(c.x + t, c.y + r), col, 2.0f);
    dl->AddRectFilled(ImVec2(c.x - r, c.y - t), ImVec2(c.x + r, c.y + t), col, 2.0f);
}

} // namespace

float DrawHint(ImDrawList* dl, const AppState& app, float x, float y, Action act, const char* label, float alpha) {
    const int mode = GlyphMode(app);
    const bool swap = app.settings.swapConfirmBack;
    const float r = P(9.5f);
    float gw = 0.0f;

    if (mode == 2) {
        const char* key = "";
        switch (act) {
            case Action::Confirm:    key = "Enter"; break;
            case Action::Back:       key = "Esc"; break;
            case Action::Add:        key = "N"; break;
            case Action::Options:    key = "O"; break;
            case Action::Sort:       key = "Q  E"; break;
            case Action::Settings:   key = "F1"; break;
            case Action::Fullscreen: key = "F11"; break;
            case Action::Move:       key = "Arrows"; break;
        }
        gw = DrawCap(dl, x, y, key, alpha);
    } else {
        switch (act) {
            case Action::Confirm:
            case Action::Back:
            case Action::Add:
            case Action::Options: {
                Face f = Face::South;
                if (act == Action::Confirm) f = swap ? Face::East : Face::South;
                if (act == Action::Back)    f = swap ? Face::South : Face::East;
                if (act == Action::Add)     f = Face::West;
                if (act == Action::Options) f = Face::North;
                if (dl) DrawFace(dl, ImVec2(x + r, y), r, f, mode, alpha);
                gw = r * 2.0f;
                break;
            }
            case Action::Sort:     gw = DrawCap(dl, x, y, mode == 0 ? "L1  R1" : "LB  RB", alpha); break;
            case Action::Settings: gw = DrawCap(dl, x, y, mode == 0 ? "Options" : "Menu", alpha); break;
            case Action::Move:
                if (dl) DrawDpad(dl, ImVec2(x + r, y), r * 0.85f, alpha);
                gw = r * 2.0f;
                break;
            case Action::Fullscreen: return 0.0f;      // keyboard only
        }
    }

    float size = P(13);
    float tx = x + gw + P(6);
    if (dl) Text(dl, fReg, size, ImVec2(tx, y - size * 0.5f), IM_COL32(205, 218, 240, (int)(200 * alpha)), label);
    return gw + P(6) + TextW(fReg, size, label);
}

void DrawLegend(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, int context, const char* confirmLabel, float dt) {
    int mode = GlyphMode(app);
    if (mode != app.legendMode) { app.legendMode = mode; app.legendFade = 0.0f; }
    app.legendFade = std::min(1.0f, app.legendFade + dt * 4.0f);
    float a = EaseOutCubic(app.legendFade) * Clamp01(app.introT * 2.0f);

    float barH = P(38);
    ImVec2 bmin(wp.x, wp.y + ws.y - barH), bmax(wp.x + ws.x, wp.y + ws.y);
    dl->AddRectFilled(bmin, bmax, IM_COL32(5, 8, 16, (int)(105 * Clamp01(app.introT * 2.0f))));
    dl->AddLine(bmin, ImVec2(bmax.x, bmin.y), IM_COL32(70, 105, 175, (int)(38 * a)), 1.0f);

    struct Item { Action a; const char* label; };
    Item items[8];
    int n = 0;
    if (context == 0) {
        items[n++] = { Action::Move, "Navigate" };
        items[n++] = { Action::Confirm, confirmLabel };
        items[n++] = { Action::Back, "Back" };
        items[n++] = { Action::Add, "Add Game" };
        items[n++] = { Action::Sort, "Sort" };
        items[n++] = { Action::Settings, "Settings" };
        items[n++] = { Action::Fullscreen, "Fullscreen" };
    } else if (context == 1) {
        items[n++] = { Action::Move, "Select" };
        items[n++] = { Action::Confirm, "Confirm" };
        items[n++] = { Action::Back, "Close" };
    } else {
        items[n++] = { Action::Move, "Navigate" };
        items[n++] = { Action::Confirm, "Change" };
        items[n++] = { Action::Back, "Close" };
    }

    const float gap = P(22);
    float widths[8];
    float total = 0.0f;
    int shown = 0;
    for (int i = 0; i < n; ++i) {
        widths[i] = DrawHint(nullptr, app, 0, 0, items[i].a, items[i].label, 1.0f);
        if (widths[i] > 0.0f) { total += widths[i]; ++shown; }
    }
    total += gap * std::max(0, shown - 1);

    float x = wp.x + (ws.x - total) * 0.5f;
    float y = bmin.y + barH * 0.5f;
    a *= 0.8f;   // keep the whole legend subtle
    for (int i = 0; i < n; ++i) {
        if (widths[i] <= 0.0f) continue;
        DrawHint(dl, app, x, y, items[i].a, items[i].label, a);
        x += widths[i] + gap;
    }
}

} // namespace ui
