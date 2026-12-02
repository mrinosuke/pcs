#include "UIInternal.h"

// The horizontal tile ribbon: spring-animated sizes, smooth scrolling, accent glow,
// shine sweep on the selected tile, staggered intro, and the final "+ Add Game" tile.

namespace ui {

void DrawRibbon(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse) {
    const int n = (int)app.order.size();
    const int total = n + 1;                         // last tile = "+ Add Game"
    if ((int)app.tileSel.size() != n) { app.tileSel.assign(n, 0.0f); app.tileVel.assign(n, 0.0f); }

    const float padX = P(40);
    const float top = wp.y + P(110);
    const float baseSz = P(118), selSz = P(168), gap = P(22), round = P(20);
    const float viewW = ws.x - padX * 2.0f;

    // ---- springs ----
    for (int i = 0; i < n; ++i) {
        int lib = app.order[i];
        Spring(app.tileSel[lib], app.tileVel[lib], (i == app.selected) ? 1.0f : 0.0f, dt);
    }
    Spring(app.addTileSel, app.addTileVel, (app.selected == n) ? 1.0f : 0.0f, dt);

    // ---- layout ----
    std::vector<float> sz(total), left(total);
    float cursor = 0.0f;
    for (int i = 0; i < total; ++i) {
        float s = (i == n) ? app.addTileSel : app.tileSel[app.order[i]];
        s = std::clamp(s, -0.15f, 1.25f);
        sz[i] = baseSz + (selSz - baseSz) * s;
        left[i] = cursor;
        cursor += sz[i] + gap;
    }
    float totalW = cursor - gap;
    float maxScroll = std::max(0.0f, totalW - viewW);
    int selIdx = std::clamp(app.selected, 0, total - 1);
    float target = std::clamp(left[selIdx] + sz[selIdx] * 0.5f - viewW * 0.36f, 0.0f, maxScroll);
    app.scroll = Damp(app.scroll, target, dt, 9.0f);
    app.edgeBump = Damp(app.edgeBump, 0.0f, dt, 8.0f);
    float bumpOff = -app.edgeBump * P(28);

    // ---- header line: sort chip + count ----
    if (n > 1 || app.sortChipT > 0.0f) {
        float a = EaseOutCubic(app.introT * 2.0f) * (0.42f + 0.58f * Clamp01(app.sortChipT));
        char buf[96];
        std::snprintf(buf, sizeof(buf), "SORT   %s", SortName(app.sortMode));
        Text(dl, fBold, P(13), ImVec2(wp.x + padX, top - P(34)), Col(app.sortChipT > 0.0f ? kCyan : kMuted, a), buf);
    }
    if (n > 0) {
        int gameCount = 0;
        for (int lib : app.order) if (!IsYouTube(app.library.games[lib])) ++gameCount;
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d game%s", gameCount, gameCount == 1 ? "" : "s");
        float w = TextW(fReg, P(14), buf);
        Text(dl, fReg, P(14), ImVec2(wp.x + ws.x - padX - w, top - P(34)), Col(kMuted, 0.6f * EaseOutCubic(app.introT * 2.0f)), buf);
    }

    // ---- tiles ----
    const float bob = std::sin(t * 1.6f) * P(2.5f);
    float x = wp.x + padX - app.scroll + bumpOff;
    for (int i = 0; i < total; ++i) {
        const bool isAdd = (i == n);
        const bool isSel = (i == app.selected);
        const int lib = isAdd ? -1 : app.order[i];
        float sel = std::clamp(isAdd ? app.addTileSel : app.tileSel[lib], 0.0f, 1.0f);
        float appear = EaseOutCubic(app.introT * 1.8f - i * 0.12f);
        float size = sz[i];

        float ty = top + (selSz - size) * 0.55f + bob * sel + (1.0f - appear) * P(46);
        ImVec2 mn(x, ty), mx(x + size, ty + size);
        x += size + gap;
        if (mx.x < wp.x - P(60) || mn.x > wp.x + ws.x + P(60)) continue;     // off-screen
        if (appear <= 0.01f) continue;

        if (isSel) { app.selTileMin = mn; app.selTileMax = mx; }

        // mouse
        bool hovered = false;
        if (allowMouse && appear > 0.6f) {
            ImGui::SetCursorScreenPos(mn);
            ImGui::PushID(8000 + i);
            bool clicked = ImGui::InvisibleButton("##tile", ImVec2(size, size));
            hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (clicked) {
                app.zone = 1;
                if (isSel) {
                    ActivateSelected(app);
                } else {
                    app.heroDir = (i > app.selected) ? 1 : -1;
                    app.selected = i;
                    Audio::Play(Sfx::Move);
                }
            }
        }

        // shadow + glow
        dl->AddRectFilled(ImVec2(mn.x, mn.y + P(12)), ImVec2(mx.x, mx.y + P(16)),
                          IM_COL32(0, 0, 0, (int)(75 * appear * (0.5f + 0.5f * sel))), round + P(6));
        ImVec4 accent = isAdd ? kBlueHover : GameAccent(app.library.games[lib]);
        if (sel > 0.02f) {
            for (int k = 1; k <= 7; ++k) {
                float g = P(5.0f) * k;
                dl->AddRectFilled(ImVec2(mn.x - g, mn.y - g), ImVec2(mx.x + g, mx.y + g),
                                  Col(accent, 0.032f * sel * appear), round + g);
            }
        }

        if (!isAdd) {
            DrawGameArt(dl, app.library.games[lib], mn, mx, round, appear);

            if (lib == app.flashLib && app.flashT > 0.0f) {
                float f = Clamp01(app.flashT / 1.2f);
                dl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, (int)(150 * f * f)), round);
                dl->AddRect(ImVec2(mn.x - P(6), mn.y - P(6)), ImVec2(mx.x + P(6), mx.y + P(6)),
                            IM_COL32(255, 255, 255, (int)(220 * f)), round + P(6), 0, 3.0f);
            }

            // diagonal shine sweep on the selected tile
            if (sel > 0.6f && app.settings.fullAnimations) {
                float u = std::fmod(t * 0.45f, 2.4f);
                if (u < 1.6f) {
                    float cx = mn.x - size * 0.4f + u * size * 1.5f;
                    float bw = size * 0.22f, skew = size * 0.35f;
                    float fade = std::sin(u / 1.6f * 3.14159f) * 0.20f * sel;
                    dl->PushClipRect(ImVec2(mn.x + P(2), mn.y + P(2)), ImVec2(mx.x - P(2), mx.y - P(2)), true);
                    dl->AddQuadFilled(ImVec2(cx, mn.y), ImVec2(cx + bw, mn.y), ImVec2(cx + bw - skew, mx.y),
                                      ImVec2(cx - skew, mx.y), IM_COL32(255, 255, 255, (int)(255 * fade)));
                    dl->PopClipRect();
                }
            }
        } else {
            // "+ Add Game" tile
            dl->AddRectFilled(mn, mx, IM_COL32(16, 26, 50, (int)(225 * appear)), round);
            dl->AddRect(mn, mx, Col(kBlueHover, 0.55f * appear), round, 0, 1.6f);
            ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f - P(10));
            float arm = size * 0.15f * (1.0f + 0.18f * sel + 0.06f * std::sin(t * 3.0f) * sel);
            float th = P(3.6f);
            dl->AddLine(ImVec2(c.x - arm, c.y), ImVec2(c.x + arm, c.y), Col(kCyan, appear), th);
            dl->AddLine(ImVec2(c.x, c.y - arm), ImVec2(c.x, c.y + arm), Col(kCyan, appear), th);
            TextCenter(dl, fReg, P(15), ImVec2(c.x, c.y + arm + P(24)), Col(kText, appear), "Add Game");
        }

        // favorite marker: a small gold star in the tile's top-right corner
        if (!isAdd && lib >= 0 && app.library.games[lib].favorite) {
            ImVec2 sc(mx.x - P(15), mn.y + P(15));
            float r1 = P(8), r2 = P(3.4f);
            ImVec2 pts[10];
            for (int k = 0; k < 10; ++k) {
                float ang = -1.5708f + k * 0.6283f;
                float rr = (k % 2 == 0) ? r1 : r2;
                pts[k] = ImVec2(sc.x + std::cos(ang) * rr, sc.y + std::sin(ang) * rr);
            }
            dl->AddConvexPolyFilled(pts, 10, IM_COL32(255, 196, 64, (int)(255 * appear)));
        }

        // focus ring
        if (isSel) {
            float pulse = 0.70f + 0.30f * std::sin(t * 4.5f);
            ImU32 ring = (app.zone == 1) ? IM_COL32(255, 255, 255, (int)(245 * pulse * appear)) : Col(kCyan, 0.6f * appear);
            dl->AddRect(ImVec2(mn.x - P(4), mn.y - P(4)), ImVec2(mx.x + P(4), mx.y + P(4)), ring, round + P(4), 0, P(3.0f));
            dl->AddRect(ImVec2(mn.x - P(9), mn.y - P(9)), ImVec2(mx.x + P(9), mx.y + P(9)),
                        Col(kBlueHover, 0.30f * pulse * appear), round + P(9), 0, P(4.0f));
        } else if (hovered) {
            dl->AddRect(ImVec2(mn.x - P(2), mn.y - P(2)), ImVec2(mx.x + P(2), mx.y + P(2)),
                        IM_COL32(200, 225, 255, 150), round + P(2), 0, 1.8f);
        }
    }
}

} // namespace ui
