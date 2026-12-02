#include "UIInternal.h"

// Lower half of the home screen: big animated title, info chips, Play / Open Folder /
// Remove buttons (Remove asks for a second press) and the floating poster on the right.

namespace ui {

int HeroButtonCount(const AppState& app) { return SelectedLib(app) >= 0 ? 4 : 1; }

void ActivateHero(AppState& app, int btn) {
    int lib = SelectedLib(app);
    if (lib < 0) { OpenAdd(app); return; }

    ImVec2 c((app.selTileMin.x + app.selTileMax.x) * 0.5f, (app.selTileMin.y + app.selTileMax.y) * 0.5f);
    if (btn == 0) {
        StartLaunch(app, lib);
    } else if (btn == 1) {
        SpawnRipple(app, c, kCyan, P(120));
        OpenFolder(app, lib);
    } else if (btn == 2) {
        GameEntry& g = app.library.games[lib];
        g.favorite = !g.favorite;
        app.library.Save();
        app.orderDirty = true;   // favorites jump ahead of the other games
        PushToast(app, g.name + (g.favorite ? " added to Favorites" : " removed from Favorites"), 1);
        Audio::Play(Sfx::Toggle);
    } else if (btn == 3) {
        if (IsYouTube(app.library.games[lib])) {
            PushToast(app, "YouTube is built into PC Station and stays on the home screen", 0);
            Audio::Play(Sfx::Error);
            return;
        }
        if (app.removeArmed > 0.0f) {
            RemoveSelected(app);
        } else {
            app.removeArmed = 3.0f;
            Audio::Play(Sfx::Toggle, 1.0f, 0.8f);
        }
    }
}

namespace {

// Draws one pill button. Returns true when clicked with the mouse.
bool HeroButton(AppState& app, ImDrawList* dl, int idx, ImVec2 pos, float w, float h, const char* label,
                bool primary, bool danger, float alpha, float dt, float t, bool allowMouse) {
    bool clicked = false, hovered = false;
    if (allowMouse && alpha > 0.7f) {
        ImGui::SetCursorScreenPos(pos);
        ImGui::PushID(9000 + idx);
        clicked = ImGui::InvisibleButton("##hb", ImVec2(w, h));
        hovered = ImGui::IsItemHovered();
        ImGui::PopID();
    }
    bool focused = (app.zone == 2 && app.heroBtn == idx);
    float& k = app.heroBtnAnim[idx];
    k = Damp(k, (focused || hovered) ? 1.0f : 0.0f, dt, 16.0f);

    float grow = P(3.5f) * k;
    ImVec2 mn(pos.x - grow, pos.y - grow), mx(pos.x + w + grow, pos.y + h + grow);
    float r = (h + grow * 2.0f) * 0.5f;

    ImU32 fill, textCol;
    if (danger)       { fill = Col(Mix(ImVec4(0.55f, 0.14f, 0.18f, 1), kRed, k), alpha); textCol = IM_COL32(255, 240, 240, (int)(255 * alpha)); }
    else if (primary) { fill = IM_COL32(235 + (int)(20 * k), 242 + (int)(13 * k), 255, (int)(255 * alpha)); textCol = IM_COL32(8, 14, 30, (int)(255 * alpha)); }
    else              { fill = IM_COL32(30 + (int)(18 * k), 44 + (int)(24 * k), 74 + (int)(30 * k), (int)(225 * alpha)); textCol = IM_COL32(235, 242, 255, (int)(255 * alpha)); }

    dl->AddRectFilled(ImVec2(mn.x, mn.y + P(4)), ImVec2(mx.x, mx.y + P(6)), IM_COL32(0, 0, 0, (int)(70 * alpha)), r);
    dl->AddRectFilled(mn, mx, fill, r);

    float fs = P(17);
    ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
    if (primary && !danger && idx == 0 && (std::strcmp(label, "Play") == 0 || std::strcmp(label, "Watch") == 0)) {
        float s = P(8.5f);
        float tw = TextW(fBold, fs, label);
        float ix = c.x - (tw + s * 2.0f + P(10)) * 0.5f;
        dl->AddTriangleFilled(ImVec2(ix, c.y - s), ImVec2(ix, c.y + s), ImVec2(ix + s * 1.6f, c.y), textCol);
        Text(dl, fBold, fs, ImVec2(ix + s * 1.6f + P(10), c.y - fs * 0.5f), textCol, label);
    } else {
        TextCenter(dl, fBold, fs, c, textCol, label);
    }

    if (focused) {
        float pulse = 0.65f + 0.35f * std::sin(t * 5.0f);
        dl->AddRect(ImVec2(mn.x - P(4), mn.y - P(4)), ImVec2(mx.x + P(4), mx.y + P(4)), Col(kCyan, pulse * alpha), r + P(4), 0, P(2.5f));
        dl->AddRect(ImVec2(mn.x - P(8), mn.y - P(8)), ImVec2(mx.x + P(8), mx.y + P(8)), Col(kCyan, 0.18f * pulse * alpha), r + P(8), 0, P(4.0f));
    }
    return clicked;
}

void DrawChip(ImDrawList* dl, float& x, float y, const char* text, float alpha, const ImVec4& dot) {
    float fs = P(14);
    float w = TextW(fReg, fs, text) + P(34);
    float h = P(28);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(255, 255, 255, (int)(18 * alpha)), h * 0.5f);
    dl->AddCircleFilled(ImVec2(x + P(14), y + h * 0.5f), P(3.5f), Col(dot, alpha), 12);
    Text(dl, fReg, fs, ImVec2(x + P(24), y + (h - fs) * 0.5f), IM_COL32(215, 226, 245, (int)(255 * alpha)), text);
    x += w + P(10);
}

} // namespace

void DrawHero(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse) {
    if (app.introT < 0.35f) return;
    app.heroT = std::min(1.0f, app.heroT + dt * 2.6f);
    auto stg = [&](float k) { return EaseOutCubic(app.heroT * 1.7f - k * 0.3f) * EaseOutCubic((app.introT - 0.35f) * 2.0f); };

    const int n = (int)app.order.size();
    const int lib = SelectedLib(app);
    const float padX = P(40);
    const float heroTop = wp.y + P(110) + P(168) + P(58);
    const float x0 = wp.x + padX;
    const float textMaxW = ws.x * 0.52f;
    const float bob = std::sin(t * 1.3f) * P(5.0f);

    ImVec4 accent = (lib >= 0) ? GameAccent(app.library.games[lib]) : kBlueHover;

    // ---------------- poster (right) ----------------
    {
        float e = stg(0.4f);
        float ps = P(232);
        ImVec2 mn(wp.x + ws.x - padX - ps - P(26) + (1.0f - e) * P(70), heroTop - P(34) + bob);
        ImVec2 mx(mn.x + ps, mn.y + ps);
        if (e > 0.01f) {
            for (int k = 1; k <= 9; ++k) {
                float g = P(9.0f) * k;
                dl->AddRectFilled(ImVec2(mn.x - g, mn.y - g), ImVec2(mx.x + g, mx.y + g), Col(accent, 0.028f * e), P(28) + g);
            }
            if (lib >= 0) {
                dl->AddRectFilled(ImVec2(mn.x, mn.y + P(18)), ImVec2(mx.x, mx.y + P(22)), IM_COL32(0, 0, 0, (int)(80 * e)), P(30));
                DrawGameArt(dl, app.library.games[lib], mn, mx, P(28), e);
            } else {
                ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
                for (int k = 0; k < 3; ++k) {
                    float u = std::fmod(t * 0.45f + k / 3.0f, 1.0f);
                    dl->AddCircle(c, P(40) + P(86) * u, Col(kCyan, (1.0f - u) * 0.5f * e), 56, P(2.0f));
                }
                dl->AddCircleFilled(c, P(52), Col(kBlue, 0.25f * e), 48);
                dl->AddCircle(c, P(52), Col(kCyan, 0.9f * e), 48, P(2.5f));
                float arm = P(20);
                dl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), Col(kCyan, e), P(4));
                dl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), Col(kCyan, e), P(4));
            }
        }
    }

    // ---------------- left column ----------------
    const float slide = P(38) * app.heroDir;
    if (lib >= 0) {
        const GameEntry& g = app.library.games[lib];

        float e0 = stg(0.0f);
        float titleSize = P(48);
        float tw = TextW(fBold, titleSize, g.name.c_str());
        if (tw > textMaxW) titleSize = std::max(P(26), titleSize * textMaxW / tw);
        Text(dl, fBold, titleSize, ImVec2(x0 + (1.0f - e0) * slide, heroTop), IM_COL32(255, 255, 255, (int)(255 * e0)), g.name.c_str());

        const bool yt = IsYouTube(g);
        float e1 = stg(1.0f);
        float cx = x0 + (1.0f - e1) * slide * 0.7f;
        float cy = heroTop + P(66);
        if (yt) {
            DrawChip(dl, cx, cy, g.lastPlayed > 0 ? "Opened before" : "Not opened yet", e1, g.lastPlayed > 0 ? kGreen : kMuted);
            DrawChip(dl, cx, cy, "Built-in app", e1, kRed);
        } else {
            DrawChip(dl, cx, cy, FormatAgo(g.lastPlayed).c_str(), e1, g.lastPlayed > 0 ? kGreen : kMuted);
        }
        char buf[48];
        std::snprintf(buf, sizeof(buf), g.playCount == 1 ? "%d launch" : "%d launches", g.playCount);
        if (g.playCount > 0) DrawChip(dl, cx, cy, buf, e1, kCyan);
        if (g.favorite) DrawChip(dl, cx, cy, "Favorite", e1, kAmber);

        float e2 = stg(1.6f);
        std::string path = yt ? std::string("youtube.com - opens inside Chrome (app window)")
                              : FitText(fReg, P(13), g.exePath, textMaxW);
        Text(dl, fReg, P(13), ImVec2(x0 + (1.0f - e2) * slide * 0.5f, heroTop + P(104)), Col(kMuted, e2 * 0.9f), path.c_str());

        float e3 = stg(2.0f);
        float by = heroTop + P(138) + (1.0f - e3) * P(18);
        float bh = P(48);
        bool armed = app.removeArmed > 0.0f;
        const GameEntry& gsel = app.library.games[SelectedLib(app)];
        if (HeroButton(app, dl, 0, ImVec2(x0, by), P(150), bh, yt ? "Watch" : "Play", true, false, e3, dt, t, allowMouse)) { app.zone = 2; app.heroBtn = 0; ActivateHero(app, 0); }
        if (HeroButton(app, dl, 1, ImVec2(x0 + P(162), by), P(160), bh, yt ? "In Browser" : "Open Folder", false, false, e3, dt, t, allowMouse)) { app.zone = 2; app.heroBtn = 1; ActivateHero(app, 1); }
        if (HeroButton(app, dl, 2, ImVec2(x0 + P(334), by), P(150), bh, gsel.favorite ? "Favorited" : "Favorite", false, false, e3, dt, t, allowMouse)) { app.zone = 2; app.heroBtn = 2; ActivateHero(app, 2); }
        float rw = armed ? P(240) : P(150);
        if (HeroButton(app, dl, 3, ImVec2(x0 + P(496), by), rw, bh, yt ? "Built-in" : (armed ? "Press again to remove" : "Remove"), false, armed && !yt, e3, dt, t, allowMouse)) { app.zone = 2; app.heroBtn = 3; ActivateHero(app, 3); }
    } else {
        float e0 = stg(0.0f);
        const char* title = (n == 0) ? "Your library is empty" : "Add a game";
        Text(dl, fBold, P(44), ImVec2(x0 + (1.0f - e0) * slide, heroTop), IM_COL32(255, 255, 255, (int)(255 * e0)), title);

        float e1 = stg(1.0f);
        Text(dl, fReg, P(18), ImVec2(x0, heroTop + P(64)), Col(kMuted, e1), "Drag and drop a game (.exe, .lnk or .bat) onto this window,");
        Text(dl, fReg, P(18), ImVec2(x0, heroTop + P(90)), Col(kMuted, e1), "or use the button below to browse for it.");

        float e3 = stg(2.0f);
        if (HeroButton(app, dl, 0, ImVec2(x0, heroTop + P(138) + (1.0f - e3) * P(18)), P(190), P(48), "+ Add Game", true, false, e3, dt, t, allowMouse)) {
            app.zone = 2; app.heroBtn = 0; ActivateHero(app, 0);
        }
    }
}

} // namespace ui
