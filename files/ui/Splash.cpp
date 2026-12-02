#include "UIInternal.h"

// Boot splash: glow burst, expanding rings, PC Station logo pop, letter-by-letter wordmark.
// app.bootT runs 0 -> ~3.0 s; the splash fades out between 2.4 s and 3.0 s.

namespace ui {

static void SpacedText(ImDrawList* dl, ImFont* f, float size, const char* s, float cx, float y,
                       float spacing, float baseAlpha, float t0, float bootT, ImU32 rgb, float rise) {
    int n = (int)std::strlen(s);
    float total = 0.0f;
    for (int i = 0; i < n; ++i) {
        char buf[2] = { s[i], 0 };
        total += TextW(f, size, buf) + (i + 1 < n ? spacing : 0.0f);
    }
    float x = cx - total * 0.5f;
    for (int i = 0; i < n; ++i) {
        char buf[2] = { s[i], 0 };
        float u = EaseOutCubic((bootT - t0 - 0.07f * i) / 0.45f);
        dl->AddText(f, size, ImVec2(x, y + (1.0f - u) * rise), ColA(rgb, u * baseAlpha), buf);
        x += TextW(f, size, buf) + spacing;
    }
}

void DrawSplash(AppState& app, ImDrawList* fg, ImVec2 wp, ImVec2 ws) {
    const float bt = app.bootT;
    float a = 1.0f - EaseInOut((bt - 2.4f) / 0.6f);
    if (a <= 0.0f) return;

    ImVec2 c(wp.x + ws.x * 0.5f, wp.y + ws.y * 0.5f);
    fg->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(5, 8, 16, (int)(255 * a)));

    // glow burst
    float g = EaseOutCubic(bt / 1.5f);
    for (int k = 0; k < 10; ++k) {
        float r = P(70) + P(330) * g * (1.0f - (float)k / 10.0f);
        fg->AddCircleFilled(c, r, Col(kBlue, 0.045f * a), 48);
    }

    // expanding rings
    for (int k = 0; k < 3; ++k) {
        float u = Clamp01((bt - 0.30f - 0.25f * k) / 1.15f);
        if (u <= 0.0f || u >= 1.0f) continue;
        float r = P(48) + P(280) * EaseOutCubic(u);
        fg->AddCircle(c, r, Col(kCyan, (1.0f - u) * 0.45f * a), 64, P(2.0f));
    }

    // orbiting sparkles
    for (int i = 0; i < 14; ++i) {
        float ang = bt * 0.9f + i * (6.2831853f / 14.0f);
        float rad = P(96) + P(10) * std::sin(bt * 2.0f + i);
        float tw = 0.5f + 0.5f * std::sin(bt * 5.0f + i * 1.7f);
        float vis = Clamp01((bt - 0.5f) / 0.6f) * (1.0f - Clamp01((bt - 2.0f) / 0.5f));
        fg->AddCircleFilled(ImVec2(c.x + std::cos(ang) * rad, c.y - P(40) + std::sin(ang) * rad * 0.55f),
                            P(1.8f), IM_COL32(190, 230, 255, (int)(210 * tw * vis * a)), 10);
    }

    // logo - the wide PC Station artwork, drawn at its true aspect ratio
    float pop = Lerp(0.70f, 1.0f, EaseOutBack(bt / 0.9f));
    float la = Clamp01(bt / 0.5f) * a;
    ImVec2 lc(c.x, c.y - P(52));
    if (app.logoTex) {
        float lw = P(340) * pop;
        float lh = lw / LogoAspect();
        // soft blue halo behind the artwork
        for (int k = 1; k <= 6; ++k)
            fg->AddRectFilled(ImVec2(lc.x - lw * 0.5f - P(6) * k, lc.y - lh * 0.5f - P(6) * k),
                              ImVec2(lc.x + lw * 0.5f + P(6) * k, lc.y + lh * 0.5f + P(6) * k),
                              Col(kBlue, 0.05f * la), P(24) + P(6) * k);
        fg->AddImage((ImTextureID)app.logoTex, ImVec2(lc.x - lw * 0.5f, lc.y - lh * 0.5f),
                     ImVec2(lc.x + lw * 0.5f, lc.y + lh * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                     IM_COL32(255, 255, 255, (int)(255 * la)));
    } else {
        float logoSize = P(124) * pop;
        fg->AddCircleFilled(lc, logoSize * 0.45f, Col(kBlue, la), 48);
        TextCenter(fg, fBold, logoSize * 0.34f, lc, IM_COL32(255, 255, 255, (int)(255 * la)), "PCS");
    }

    // wordmark + subtitle + line + loading bar
    SpacedText(fg, fBold, P(38), "PC STATION", c.x, c.y + P(58), P(9), a, 0.90f, bt, IM_COL32(240, 247, 255, 255), P(16));
    float lineW = P(230) * EaseOutCubic((bt - 1.3f) / 0.7f);
    fg->AddRectFilled(ImVec2(c.x - lineW * 0.5f, c.y + P(112)), ImVec2(c.x + lineW * 0.5f, c.y + P(113.5f)),
                      Col(kCyan, 0.7f * a), P(1));
    SpacedText(fg, fReg, P(15), "PLAY - WORK - CREATE", c.x, c.y + P(124), P(6), a, 1.45f, bt, IM_COL32(150, 175, 215, 255), P(8));
    {
        float bw = P(230), bh = P(4);
        float fill = Clamp01(bt / 2.55f);
        ImVec2 bmn(c.x - bw * 0.5f, c.y + P(158)), bmx(c.x + bw * 0.5f, c.y + P(158) + bh);
        fg->AddRectFilled(bmn, bmx, IM_COL32(255, 255, 255, (int)(26 * a)), bh * 0.5f);
        if (fill > 0.0f)
            fg->AddRectFilled(bmn, ImVec2(bmn.x + bw * fill, bmx.y), Col(kCyan, 0.9f * a), bh * 0.5f);
    }
}

} // namespace ui
