#include "UIInternal.h"

// Animated background: accent-tinted gradient, breathing glows, aurora ribbons,
// drifting stardust, shooting stars and a vignette.

namespace ui {
namespace {

void Glow(ImDrawList* dl, ImVec2 c, float radius, const ImVec4& col, float alpha) {
    const int layers = 10;
    for (int k = 0; k < layers; ++k) {
        float r = radius * (1.0f - (float)k / layers);
        dl->AddCircleFilled(c, r, Col(col, alpha / layers * 1.6f), 40);
    }
}

} // namespace

void DrawBackground(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float t, float dt) {
    const bool full = app.settings.fullAnimations;
    const ImVec4 ac = app.accent;
    ImVec2 wmax(wp.x + ws.x, wp.y + ws.y);

    // --- base gradient tinted by the selected game's accent ---
    ImVec4 navyTop(0.030f, 0.050f, 0.110f, 1.0f), navyBot(0.020f, 0.030f, 0.065f, 1.0f);
    ImVec4 top = Mix(navyTop, ImVec4(ac.x * 0.30f, ac.y * 0.30f, ac.z * 0.30f, 1.0f), 0.55f);
    ImVec4 bot = Mix(navyBot, ImVec4(ac.x * 0.12f, ac.y * 0.12f, ac.z * 0.12f, 1.0f), 0.45f);
    dl->AddRectFilledMultiColor(wp, wmax, Col(top), Col(top), Col(bot), Col(bot));

    // --- breathing glows ---
    float r1 = std::max(ws.x, ws.y) * 0.55f;
    Glow(dl, ImVec2(wp.x + ws.x * (0.74f + 0.05f * std::sin(t * 0.35f)), wp.y + ws.y * (0.30f + 0.04f * std::cos(t * 0.42f))),
         r1, ac, 0.34f + 0.05f * std::sin(t * 0.8f));
    Glow(dl, ImVec2(wp.x + ws.x * (0.22f + 0.04f * std::cos(t * 0.28f)), wp.y + ws.y * (0.80f + 0.04f * std::sin(t * 0.31f))),
         r1 * 0.75f, kCyan, 0.14f);

    // --- aurora ribbons ---
    const int waves = full ? 4 : 2;
    for (int w = 0; w < waves; ++w) {
        ImVec2 pts[40];
        float baseY = wp.y + ws.y * (0.46f + w * 0.08f);
        float amp = P(26.0f + w * 9.0f);
        float speed = 0.55f + w * 0.2f;
        for (int i = 0; i < 40; ++i) {
            float u = (float)i / 39.0f;
            pts[i] = ImVec2(wp.x + u * ws.x,
                            baseY + std::sin(u * 5.0f + t * speed + w * 1.4f) * amp +
                            std::sin(u * 11.0f - t * speed * 0.7f) * amp * 0.25f);
        }
        ImVec4 wc = Mix(ac, kBlueHover, 0.5f);
        dl->AddPolyline(pts, 40, Col(wc, 0.05f), 0, P(9.0f));
        dl->AddPolyline(pts, 40, Col(wc, 0.10f), 0, P(4.0f));
        dl->AddPolyline(pts, 40, Col(kCyan, 0.16f), 0, P(1.4f));
    }

    // --- stardust with parallax ---
    const int count = full ? 64 : 20;
    for (int i = 0; i < count; ++i) {
        float depth = 0.35f + 0.65f * (float)((i * 37) % 100) / 100.0f;
        float px = std::fmod(i * 173.0f + t * (6.0f + 16.0f * depth), ws.x);
        float py = std::fmod(i * 97.0f + ws.y - t * (4.0f + 9.0f * depth) + std::sin(t * 0.5f + i) * 18.0f, ws.y);
        if (py < 0) py += ws.y;
        float tw = 0.5f + 0.5f * std::sin(t * (1.0f + depth) + i * 0.9f);
        dl->AddCircleFilled(ImVec2(wp.x + px, wp.y + py), P(0.9f + depth * 1.7f),
                            IM_COL32(170, 220, 255, (int)(25 + 75 * tw * depth)));
    }

    // --- shooting star ---
    if (full) {
        app.shootNext -= dt;
        if (app.shootT < 0.0f && app.shootNext <= 0.0f) {
            app.shootT = 0.0f;
            app.shootSeed = (float)(std::fmod(t * 7.13f, 1.0f));
            app.shootNext = 6.0f + 6.0f * std::fmod(t * 3.7f, 1.0f);
        }
        if (app.shootT >= 0.0f) {
            app.shootT += dt;
            float u = app.shootT / 0.9f;
            if (u >= 1.0f) {
                app.shootT = -1.0f;
            } else {
                ImVec2 start(wp.x + ws.x * (0.25f + 0.6f * app.shootSeed), wp.y + ws.y * 0.05f);
                ImVec2 dir(-0.8f, 0.5f);
                float travel = ws.x * 0.45f * EaseOutCubic(u);
                float fade = std::sin(u * 3.14159f);
                for (int k = 0; k < 10; ++k) {
                    float back = k * P(14.0f);
                    ImVec2 a(start.x + dir.x * (travel - back), start.y + dir.y * (travel - back));
                    ImVec2 b(start.x + dir.x * (travel - back - P(14.0f)), start.y + dir.y * (travel - back - P(14.0f)));
                    dl->AddLine(a, b, IM_COL32(220, 240, 255, (int)(210 * fade * (1.0f - k / 10.0f))), P(2.0f) * (1.0f - k / 14.0f));
                }
            }
        }
    }

    // --- vignette ---
    const ImU32 dark = IM_COL32(0, 0, 0, 120), clear = IM_COL32(0, 0, 0, 0);
    float v = std::min(ws.x, ws.y) * 0.22f;
    dl->AddRectFilledMultiColor(wp, ImVec2(wmax.x, wp.y + v), dark, dark, clear, clear);
    dl->AddRectFilledMultiColor(ImVec2(wp.x, wmax.y - v), wmax, clear, clear, dark, dark);
    dl->AddRectFilledMultiColor(wp, ImVec2(wp.x + v, wmax.y), dark, clear, clear, dark);
    dl->AddRectFilledMultiColor(ImVec2(wmax.x - v, wp.y), wmax, clear, dark, dark, clear);
}

} // namespace ui
