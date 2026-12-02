#include "UIInternal.h"

// "Launching" animation: the selected tile expands to fill the window, the game art
// pulses in the middle with a spinner, then everything fades away.
// Timeline (app.launchT): 0-0.55 expand | 0.55-1.9 hold | 1.9-2.4 fade out.

namespace ui {

void DrawLaunchOverlay(AppState& app, ImDrawList* fg, ImVec2 wp, ImVec2 ws, float t) {
    if (!app.launching || app.launchLib < 0 || app.launchLib >= (int)app.library.games.size()) return;
    const GameEntry& g = app.library.games[app.launchLib];
    ImVec4 accent = GameAccent(g);

    float lt = app.launchT;
    float e = EaseInOut(lt / 0.55f);
    float fade = 1.0f - Clamp01((lt - 1.9f) / 0.5f);

    ImVec2 full0 = wp, full1(wp.x + ws.x, wp.y + ws.y);
    ImVec2 mn(Lerp(app.launchFromMin.x, full0.x, e), Lerp(app.launchFromMin.y, full0.y, e));
    ImVec2 mx(Lerp(app.launchFromMax.x, full1.x, e), Lerp(app.launchFromMax.y, full1.y, e));
    float round = Lerp(P(20), 0.0f, e);

    ImVec4 bg = Mix(ImVec4(0.02f, 0.03f, 0.07f, 1), ImVec4(accent.x * 0.22f, accent.y * 0.22f, accent.z * 0.22f, 1), 0.7f);
    fg->AddRectFilled(mn, mx, Col(bg, (0.55f + 0.45f * e) * fade), round);

    if (e < 1.0f) {
        fg->AddRect(mn, mx, IM_COL32(255, 255, 255, (int)(200 * (1.0f - e) * fade)), round, 0, P(3));
    }

    float ca = Clamp01((lt - 0.35f) / 0.3f) * fade;
    if (ca <= 0.0f) return;

    ImVec2 c(wp.x + ws.x * 0.5f, wp.y + ws.y * 0.5f - P(30));

    // soft glow behind the art
    for (int k = 1; k <= 8; ++k)
        fg->AddCircleFilled(c, P(100) + P(18) * k, Col(accent, 0.03f * ca), 48);

    float pulse = 1.0f + 0.035f * std::sin(t * 4.0f);
    float as = P(150) * pulse * Lerp(0.85f, 1.0f, EaseOutBack((lt - 0.35f) / 0.5f));
    DrawGameArt(fg, g, ImVec2(c.x - as * 0.5f, c.y - as * 0.5f), ImVec2(c.x + as * 0.5f, c.y + as * 0.5f), P(30), ca);

    TextCenter(fg, fBold, P(34), ImVec2(c.x, c.y + as * 0.5f + P(42)), IM_COL32(255, 255, 255, (int)(255 * ca)), g.name.c_str());

    int dots = (int)(t * 2.5f) % 4;
    char msg[32];
    std::snprintf(msg, sizeof(msg), IsYouTube(g) ? "Opening YouTube%.*s" : "Starting game%.*s", dots, "...");
    TextCenter(fg, fReg, P(17), ImVec2(c.x, c.y + as * 0.5f + P(78)), IM_COL32(190, 205, 230, (int)(255 * ca)), msg);

    // spinner arc
    ImVec2 sc(c.x, c.y + as * 0.5f + P(122));
    float r = P(16);
    fg->AddCircle(sc, r, IM_COL32(255, 255, 255, (int)(40 * ca)), 32, P(3));
    const int seg = 24;
    ImVec2 pts[seg + 1];
    float a0 = t * 5.5f;
    for (int i = 0; i <= seg; ++i) {
        float a = a0 + (float)i / seg * 4.0f;
        pts[i] = ImVec2(sc.x + std::cos(a) * r, sc.y + std::sin(a) * r);
    }
    fg->AddPolyline(pts, seg + 1, Col(kCyan, ca), 0, P(3.2f));
}

} // namespace ui
