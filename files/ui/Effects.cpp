#include "UIInternal.h"

// Ripples, particle sparks and toast notifications.

void PushToast(AppState& app, const std::string& msg, int kind) {
    Toast t;
    t.text = msg;
    t.kind = kind;
    t.life = (kind == 2) ? 4.2f : 3.2f;
    t.slotY = 0.0f;
    app.toasts.push_back(t);
    if (app.toasts.size() > 5) app.toasts.erase(app.toasts.begin());
}

namespace ui {

void SpawnRipple(AppState& app, ImVec2 pos, const ImVec4& col, float maxR) {
    Ripple r;
    r.pos = pos;
    r.age = 0.0f;
    r.maxR = maxR;
    r.col = ImGui::ColorConvertFloat4ToU32(col);
    app.ripples.push_back(r);
    if (app.ripples.size() > 12) app.ripples.erase(app.ripples.begin());
}

void SpawnSparks(AppState& app, ImVec2 pos, const ImVec4& col, int count, float speed) {
    if (!app.settings.fullAnimations) count /= 3;
    for (int i = 0; i < count; ++i) {
        float ang = (float)i / std::max(count, 1) * 6.2831853f + (float)((i * 7) % 13) * 0.21f;
        float spd = (80.0f + (float)((i * 29) % 100) * 3.2f) * speed;
        Spark s;
        s.pos = pos;
        s.vel = ImVec2(std::cos(ang) * spd, std::sin(ang) * spd - 40.0f);
        s.age = 0.0f;
        s.life = 0.6f + (float)((i * 13) % 50) / 100.0f;
        ImVec4 c = Mix(col, ImVec4(1, 1, 1, 1), (float)((i * 17) % 10) / 20.0f);
        s.col = ImGui::ColorConvertFloat4ToU32(c);
        s.size = 1.5f + (float)((i * 11) % 4);
        app.sparks.push_back(s);
    }
    if (app.sparks.size() > 300) app.sparks.erase(app.sparks.begin(), app.sparks.begin() + (app.sparks.size() - 300));
}

void UpdateEffects(AppState& app, float dt) {
    for (Ripple& r : app.ripples) r.age += dt;
    app.ripples.erase(std::remove_if(app.ripples.begin(), app.ripples.end(),
                      [](const Ripple& r) { return r.age > 0.8f; }), app.ripples.end());

    for (Spark& s : app.sparks) {
        s.age += dt;
        s.pos.x += s.vel.x * dt;
        s.pos.y += s.vel.y * dt;
        s.vel.x *= std::exp(-1.8f * dt);
        s.vel.y = s.vel.y * std::exp(-1.8f * dt) + 140.0f * dt;     // light gravity
    }
    app.sparks.erase(std::remove_if(app.sparks.begin(), app.sparks.end(),
                     [](const Spark& s) { return s.age > s.life; }), app.sparks.end());

    for (Toast& t : app.toasts) t.age += dt;
    app.toasts.erase(std::remove_if(app.toasts.begin(), app.toasts.end(),
                     [](const Toast& t) { return t.age >= t.life; }), app.toasts.end());

    app.flashT = std::max(0.0f, app.flashT - dt);
    app.padChipFlash = std::max(0.0f, app.padChipFlash - dt);
    app.sortChipT = std::max(0.0f, app.sortChipT - dt);
    if (app.removeArmed > 0.0f) app.removeArmed = std::max(0.0f, app.removeArmed - dt);
}

void DrawRippleSparks(AppState& app, ImDrawList* dl) {
    for (const Ripple& r : app.ripples) {
        float u = r.age / 0.8f;
        float rad = r.maxR * EaseOutCubic(u);
        dl->AddCircle(r.pos, rad, ColA(r.col, (1.0f - u) * 0.8f), 48, P(3.0f) * (1.0f - u) + 1.0f);
        dl->AddCircleFilled(r.pos, rad * 0.9f, ColA(r.col, (1.0f - u) * 0.12f), 48);
    }
    for (const Spark& s : app.sparks) {
        float u = s.age / s.life;
        dl->AddCircleFilled(s.pos, P(s.size) * (1.0f - u * 0.6f), ColA(s.col, 1.0f - u), 10);
    }
}

void DrawToasts(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws) {
    const float h = P(46), gap = P(10);
    const float baseY = wp.y + ws.y - P(52) - P(18) - h;
    int total = (int)app.toasts.size();

    for (int idx = 0; idx < total; ++idx) {
        Toast& t = app.toasts[idx];
        int slot = total - 1 - idx;                       // newest at the bottom
        float targetY = slot * (h + gap);
        t.slotY = (t.age < 0.05f) ? targetY : Damp(t.slotY, targetY, 1.0f / 60.0f, 14.0f);

        float textW = TextW(fReg, P(17), t.text.c_str());
        float w = textW + P(78);
        float inE = EaseOutBack(t.age / 0.42f);
        float outT = Clamp01((t.age - (t.life - 0.35f)) / 0.35f);
        float xOff = (1.0f - inE) * (w + P(40)) + EaseInOut(outT) * (w + P(40));
        float alpha = 1.0f - outT;

        ImVec2 mn(wp.x + ws.x - w - P(26) + xOff, baseY - t.slotY);
        ImVec2 mx(mn.x + w, mn.y + h);
        ImVec4 accent = t.kind == 2 ? kRed : (t.kind == 1 ? kGreen : kCyan);

        dl->AddRectFilled(ImVec2(mn.x, mn.y + P(5)), ImVec2(mx.x, mx.y + P(7)), IM_COL32(0, 0, 0, (int)(90 * alpha)), P(14));
        dl->AddRectFilled(mn, mx, IM_COL32(14, 21, 38, (int)(242 * alpha)), P(14));
        dl->AddRect(mn, mx, Col(accent, 0.75f * alpha), P(14), 0, 1.4f);

        // icon bubble
        ImVec2 ic(mn.x + P(26), mn.y + h * 0.5f);
        dl->AddCircleFilled(ic, P(13), Col(accent, 0.20f * alpha), 24);
        dl->AddCircle(ic, P(13), Col(accent, alpha), 24, 1.6f);
        float s = P(5.5f);
        if (t.kind == 1) {
            ImVec2 pts[3] = { ImVec2(ic.x - s, ic.y), ImVec2(ic.x - s * 0.25f, ic.y + s * 0.75f), ImVec2(ic.x + s, ic.y - s * 0.7f) };
            dl->AddPolyline(pts, 3, Col(accent, alpha), 0, 2.2f);
        } else if (t.kind == 2) {
            dl->AddLine(ImVec2(ic.x - s * 0.8f, ic.y - s * 0.8f), ImVec2(ic.x + s * 0.8f, ic.y + s * 0.8f), Col(accent, alpha), 2.2f);
            dl->AddLine(ImVec2(ic.x + s * 0.8f, ic.y - s * 0.8f), ImVec2(ic.x - s * 0.8f, ic.y + s * 0.8f), Col(accent, alpha), 2.2f);
        } else {
            dl->AddCircleFilled(ImVec2(ic.x, ic.y - s * 0.8f), P(1.6f), Col(accent, alpha), 10);
            dl->AddLine(ImVec2(ic.x, ic.y - s * 0.15f), ImVec2(ic.x, ic.y + s * 0.9f), Col(accent, alpha), 2.2f);
        }

        Text(dl, fReg, P(17), ImVec2(mn.x + P(50), mn.y + (h - P(17)) * 0.5f), IM_COL32(235, 242, 255, (int)(255 * alpha)), t.text.c_str());

        // life bar
        float life = 1.0f - Clamp01(t.age / t.life);
        dl->AddRectFilled(ImVec2(mn.x + P(14), mx.y - P(4)), ImVec2(mn.x + P(14) + (w - P(28)) * life, mx.y - P(2.5f)),
                          Col(accent, 0.7f * alpha), P(2));
    }
}

} // namespace ui
