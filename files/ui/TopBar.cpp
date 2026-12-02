#include "UIInternal.h"
#include "../Downloader.h"

// Top bar: navigation pills (Games / Add Game / Settings) with a
// gliding highlight, the clock, and the controller chip on the right.
// The chip is CLICKABLE: with more than one controller connected it opens a
// selector dropdown - click (or navigate to the chip and press Confirm, then
// Up/Down + Confirm) to choose which controller PC Station treats as primary.

namespace ui {
namespace {

void DrawPadIcon(ImDrawList* dl, ImVec2 c, float s, ImU32 col) {
    // simple gamepad silhouette: body + two grips + d-pad + buttons
    dl->AddRectFilled(ImVec2(c.x - s, c.y - s * 0.45f), ImVec2(c.x + s, c.y + s * 0.35f), col, s * 0.35f);
    dl->AddRectFilled(ImVec2(c.x - s * 0.95f, c.y), ImVec2(c.x - s * 0.45f, c.y + s * 0.8f), col, s * 0.25f);
    dl->AddRectFilled(ImVec2(c.x + s * 0.45f, c.y), ImVec2(c.x + s * 0.95f, c.y + s * 0.8f), col, s * 0.25f);
    ImU32 hole = IM_COL32(8, 12, 24, 255);
    dl->AddRectFilled(ImVec2(c.x - s * 0.62f, c.y - s * 0.12f), ImVec2(c.x - s * 0.32f, c.y + s * 0.02f), hole);
    dl->AddRectFilled(ImVec2(c.x - s * 0.55f, c.y - s * 0.24f), ImVec2(c.x - s * 0.39f, c.y + s * 0.14f), hole);
    dl->AddCircleFilled(ImVec2(c.x + s * 0.5f, c.y - s * 0.12f), s * 0.1f, hole, 8);
    dl->AddCircleFilled(ImVec2(c.x + s * 0.7f, c.y - s * 0.02f), s * 0.1f, hole, 8);
}

ImVec4 FamilyColor(PadFamily f) {
    switch (f) {
        case PadFamily::Xbox:        return ImVec4(0.30f, 0.85f, 0.35f, 1.0f);
        case PadFamily::PlayStation: return ImVec4(0.35f, 0.55f, 1.00f, 1.0f);
        case PadFamily::Switch:      return ImVec4(1.00f, 0.35f, 0.35f, 1.0f);
        default:                     return kMuted;
    }
}

const char* FamilyName(PadFamily f) {
    switch (f) {
        case PadFamily::Xbox:        return "Xbox";
        case PadFamily::PlayStation: return "PlayStation";
        case PadFamily::Switch:      return "Switch";
        case PadFamily::None:        return "";
        default:                     return "Controller";
    }
}

} // namespace

void DrawTopBar(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse) {
    const float ia = EaseOutCubic(app.introT * 2.5f);
    if (ia <= 0.0f) return;

    const float padX = P(40);
    const float h = P(38);
    const float y0 = wp.y + P(24) - (1.0f - ia) * P(24);
    const char* labels[3] = { "Games", "Add Game", "Settings" };
    const float fs = P(17);

    float w[3], x[3];
    float cx = wp.x + padX;
    for (int i = 0; i < 3; ++i) {
        w[i] = TextW(fBold, fs, labels[i]) + P(42);
        x[i] = cx;
        cx += w[i] + P(8);
    }

    // gliding highlight (the controller chip, topBtn 3, has its own ring below)
    int hi = (app.zone == 0 && app.topBtn < 3) ? app.topBtn : 0;
    if (app.pillW <= 0.0f) { app.pillX = x[hi]; app.pillW = w[hi]; }
    app.pillX = Damp(app.pillX, x[hi], dt, 16.0f);
    app.pillW = Damp(app.pillW, w[hi], dt, 16.0f);
    ImVec2 pmin(app.pillX, y0), pmax(app.pillX + app.pillW, y0 + h);
    dl->AddRectFilled(pmin, pmax, IM_COL32(255, 255, 255, (int)((app.zone == 0 ? 40 : 22) * ia)), h * 0.5f);
    if (app.zone == 0 && app.topBtn < 3) {
        float pulse = 0.65f + 0.35f * std::sin(t * 5.0f);
        dl->AddRect(pmin, pmax, Col(kCyan, pulse * ia), h * 0.5f, 0, 2.0f);
    }

    for (int i = 0; i < 3; ++i) {
        ImVec2 mn(x[i], y0), mx(x[i] + w[i], y0 + h);
        bool hovered = false;
        if (allowMouse) {
            ImGui::SetCursorScreenPos(mn);
            ImGui::PushID(100 + i);
            bool clicked = ImGui::InvisibleButton("##top", ImVec2(w[i], h));
            hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (clicked) {
                app.padMenuOpen = false;
                app.zone = 0; app.topBtn = i;
                if (i == 0) { app.zone = 1; Audio::Play(Sfx::Tab); }
                else if (i == 1) OpenAdd(app);
                else OpenSettings(app);
            }
        }
        bool focused = (app.zone == 0 && app.topBtn == i);
        app.topBtnAnim[i] = Damp(app.topBtnAnim[i], (hovered || focused || i == hi) ? 1.0f : 0.0f, dt, 14.0f);
        float k = app.topBtnAnim[i];
        if (hovered && i != hi)
            dl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, (int)(16 * ia)), h * 0.5f);
        ImVec4 tc = Mix(kMuted, kText, k);
        TextCenter(dl, i == 0 ? fBold : fReg, fs, ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f - P(1)), Col(tc, ia), labels[i]);
    }

    // ---- center: library search + favorites-only filter ----
    if (!app.addOpen && !app.dlOpen) {
        const float sw = P(230), sh = P(34);
        const float sx = wp.x + ws.x * 0.5f - sw * 0.5f - P(66);
        const float sy = y0 + (h - sh) * 0.5f;
        dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), IM_COL32(16, 24, 44, 200), sh * 0.5f);
        dl->AddRect(ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), Col(kCyan, 0.35f), sh * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(sx + P(14), sy + P(3)));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.92f, 0.95f, 1.0f, 1.0f));
        ImGui::SetNextItemWidth(sw - P(58));
        if (ImGui::InputTextWithHint("##libsearch", "Search games...", app.libQuery, sizeof(app.libQuery)))
            RebuildOrder(app, -1);
        ImGui::PopStyleColor(4);
        ImGui::SetCursorScreenPos(ImVec2(sx + sw - P(35), sy + P(4)));
        bool kbClick = ImGui::InvisibleButton("##oskbtn", ImVec2(P(27), P(26)));
        {
            ImVec2 kbc(sx + sw - P(21.5f), sy + sh * 0.5f);
            dl->AddRect(ImVec2(kbc.x - P(10), kbc.y - P(7)), ImVec2(kbc.x + P(10), kbc.y + P(7)), Col(kText, 0.85f), P(3), 0, 1.4f);
            for (int r2 = 0; r2 < 2; ++r2)
                for (int c2 = 0; c2 < 4; ++c2)
                    dl->AddCircleFilled(ImVec2(kbc.x - P(6) + c2 * P(4), kbc.y - P(3) + r2 * P(6)), P(1.1f), Col(kText, 0.85f), 6);
        }
        if (kbClick) OpenOsk(app, 0);

        const float fw = P(118);
        const float fx = sx + sw + P(10);
        ImVec2 fmn(fx, sy), fmx(fx + fw, sy + sh);
        ImGui::SetCursorScreenPos(fmn);
        bool fclicked = ImGui::InvisibleButton("##favchip", ImVec2(fw, sh));
        bool fhov = ImGui::IsItemHovered();
        dl->AddRectFilled(fmn, fmx, app.libFavOnly ? IM_COL32(120, 92, 20, 235)
                                                   : (fhov ? IM_COL32(40, 56, 92, 230) : IM_COL32(16, 24, 44, 200)), sh * 0.5f);
        ImVec2 sc(fx + P(17), sy + sh * 0.5f);
        ImVec2 star[10];
        for (int i = 0; i < 10; ++i) {
            float ang = -1.5707963f + i * 0.6283185f;
            float rad = (i % 2 == 0) ? P(8) : P(3.4f);
            star[i] = ImVec2(sc.x + std::cos(ang) * rad, sc.y + std::sin(ang) * rad);
        }
        dl->AddConvexPolyFilled(star, 10, IM_COL32(255, 200, 60, 255));
        Text(dl, fBold, P(12.5f), ImVec2(fx + P(31), sy + (sh - P(12.5f)) * 0.5f),
             app.libFavOnly ? IM_COL32(255, 214, 90, 255) : Col(kText, 0.9f), "Favorites");
        if (fclicked) {
            app.libFavOnly = !app.libFavOnly;
            RebuildOrder(app, SelectedLib(app));
            Audio::Play(Sfx::Tab);
        }
    }

    // ---- right side: date + clock ----
    std::time_t nowTm = std::time(nullptr);
    std::tm* lt = std::localtime(&nowTm);
    char clock[16] = "--:--";
    char date[32] = "";
    if (lt) {
        std::snprintf(clock, sizeof(clock), "%02d:%02d", lt->tm_hour, lt->tm_min);
        std::strftime(date, sizeof(date), "%a %d %b", lt);
    }
    float clockSize = P(24);
    float clockW = TextW(fBold, clockSize, clock);
    float rx = wp.x + ws.x - padX;
    Text(dl, fBold, clockSize, ImVec2(rx - clockW, y0 + (h - clockSize) * 0.5f), Col(kText, ia), clock);
    float dateW = TextW(fReg, P(12.5f), date);
    Text(dl, fReg, P(12.5f), ImVec2(rx - clockW - P(14) - dateW, y0 + (h - P(12.5f)) * 0.5f), Col(kMuted, ia * 0.9f), date);

    // ---- controller chip (clickable -> selector dropdown) ----
    int padCount = app.input.PadCount();
    bool have = padCount > 0;
    if (!have && app.padMenuOpen) app.padMenuOpen = false;
    std::string name = have ? app.input.PadName() : "No controller";
    float nameSize = P(15);
    std::string shown = FitText(fReg, nameSize, name, P(190));
    float badgeW = (padCount > 1) ? P(30) : P(14);
    float chipW = P(44) + TextW(fReg, nameSize, shown.c_str()) + badgeW + P(16);
    float chipH = P(34);
    ImVec2 cmin(rx - clockW - P(14) - dateW - P(22) - chipW, y0 + (h - chipH) * 0.5f);
    ImVec2 cmax(cmin.x + chipW, cmin.y + chipH);
    app.padChipMin = cmin;
    app.padChipMax = cmax;

    // ---- downloads button (left of the controller chip) ----
    {
        const char* dlabel = "Downloads";
        float dW = P(26) + TextW(fReg, P(15), dlabel) + P(16);
        float dH = P(34);
        ImVec2 dmn(cmin.x - P(14) - dW, y0 + (h - dH) * 0.5f);
        ImVec2 dmx(dmn.x + dW, dmn.y + dH);
        bool dClicked = false, dHov = false;
        if (allowMouse) {
            ImGui::SetCursorScreenPos(dmn);
            ImGui::PushID(141);
            dClicked = ImGui::InvisibleButton("##dlbtn", ImVec2(dW, dH));
            dHov = ImGui::IsItemHovered();
            ImGui::PopID();
        }
        dl->AddRectFilled(dmn, dmx, IM_COL32(255, 255, 255, (int)((dHov ? 26 : 13) * ia)), dH * 0.5f);
        dl->AddRect(dmn, dmx, IM_COL32(160, 190, 240, (int)(46 * ia)), dH * 0.5f, 0, 1.0f);
        // down-arrow glyph
        ImVec2 ac(dmn.x + P(17), (dmn.y + dmx.y) * 0.5f);
        dl->AddLine(ImVec2(ac.x, ac.y - P(6)), ImVec2(ac.x, ac.y + P(4)), Col(kCyan, ia), P(2.2f));
        dl->AddTriangleFilled(ImVec2(ac.x - P(4.5f), ac.y + P(3)), ImVec2(ac.x + P(4.5f), ac.y + P(3)), ImVec2(ac.x, ac.y + P(8)), Col(kCyan, ia));
        dl->AddLine(ImVec2(ac.x - P(6), ac.y + P(9.5f)), ImVec2(ac.x + P(6), ac.y + P(9.5f)), Col(kCyan, ia), P(2));
        Text(dl, fReg, P(15), ImVec2(dmn.x + P(28), dmn.y + (dH - P(15)) * 0.5f), Col(kText, ia), dlabel);
        int act = Downloader::ActiveCount();
        if (act > 0) {
            char nb[8];
            std::snprintf(nb, sizeof(nb), "%d", act);
            ImVec2 bc(dmx.x - P(3), dmn.y + P(3));
            dl->AddCircleFilled(bc, P(9), Col(kRed), 18);
            TextCenter(dl, fBold, P(11), bc, IM_COL32(255, 255, 255, 255), nb);
        }
        if (dClicked) OpenDownloads(app);
    }

    bool chipHovered = false, chipClicked = false;
    if (allowMouse) {
        ImGui::SetCursorScreenPos(cmin);
        ImGui::PushID(140);
        chipClicked = ImGui::InvisibleButton("##padchip", ImVec2(chipW, chipH));
        chipHovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (chipClicked) {
            if (!have) {
                PushToast(app, "No controller connected - plug one in or connect via Bluetooth", 0);
                Audio::Play(Sfx::Error);
            } else if (app.padMenuOpen) {
                app.padMenuOpen = false;
                Audio::Play(Sfx::Close);
            } else {
                app.zone = 0; app.topBtn = 3;
                app.padMenuCursor = app.input.SelectedPad();
                app.padMenuOpen = true;
                Audio::Play(Sfx::Open);
            }
        }
    }

    float flash = Clamp01(app.padChipFlash / 1.2f);
    bool chipFocus = (app.zone == 0 && app.topBtn == 3);
    dl->AddRectFilled(cmin, cmax, IM_COL32(255, 255, 255, (int)((14 + 30 * flash + (chipHovered ? 12 : 0)) * ia)), chipH * 0.5f);
    dl->AddRect(cmin, cmax, Col(have ? kGreen : kMuted, (have ? 0.6f : 0.25f) * ia + flash * 0.4f), chipH * 0.5f, 0, 1.3f);
    if (chipFocus || app.padMenuOpen) {
        float pulse = 0.65f + 0.35f * std::sin(t * 5.0f);
        dl->AddRect(ImVec2(cmin.x - P(3), cmin.y - P(3)), ImVec2(cmax.x + P(3), cmax.y + P(3)),
                    Col(kCyan, pulse * ia), chipH * 0.5f, 0, 1.8f);
    }
    ImVec4 icol = have ? kGreen : kMuted;
    DrawPadIcon(dl, ImVec2(cmin.x + P(24), (cmin.y + cmax.y) * 0.5f), P(10), Col(icol, ia));
    Text(dl, fReg, nameSize, ImVec2(cmin.x + P(44), cmin.y + (chipH - nameSize) * 0.5f),
         Col(have ? kText : kMuted, ia), shown.c_str());

    // count badge + dropdown caret (only meaningful with 2+ pads, caret always shown as a hint)
    float bx = cmax.x - P(24);
    if (padCount > 1) {
        char nb[8];
        std::snprintf(nb, sizeof(nb), "%d", padCount);
        dl->AddCircleFilled(ImVec2(bx - P(8), (cmin.y + cmax.y) * 0.5f), P(9), Col(kBlue, ia), 16);
        TextCenter(dl, fBold, P(11), ImVec2(bx - P(8), (cmin.y + cmax.y) * 0.5f - P(1)), IM_COL32(255, 255, 255, (int)(255 * ia)), nb);
    }
    {
        ImVec2 cc(bx + P(6), (cmin.y + cmax.y) * 0.5f);
        float s = P(4.5f);
        if (app.padMenuOpen)
            dl->AddTriangleFilled(ImVec2(cc.x - s, cc.y + s * 0.6f), ImVec2(cc.x + s, cc.y + s * 0.6f), ImVec2(cc.x, cc.y - s * 0.8f), Col(kText, ia));
        else
            dl->AddTriangleFilled(ImVec2(cc.x - s, cc.y - s * 0.6f), ImVec2(cc.x + s, cc.y - s * 0.6f), ImVec2(cc.x, cc.y + s * 0.8f), Col(kText, ia));
    }

    // ---- controller selector dropdown ----
    app.padMenuT = Damp(app.padMenuT, app.padMenuOpen ? 1.0f : 0.0f, dt, 16.0f);
    if (app.padMenuT > 0.02f && have) {
        std::vector<PadInfo> pads = app.input.Pads();
        float e = EaseOutCubic(app.padMenuT);
        float panelW = std::max(chipW, P(320));
        float headH = P(34), rowH = P(42);
        float panelH = headH + rowH * (float)pads.size() + P(10);
        ImVec2 pmn(cmax.x - panelW, cmax.y + P(10) - (1.0f - e) * P(10));
        ImVec2 pmx(cmax.x, pmn.y + panelH * e);
        dl->AddRectFilled(ImVec2(pmn.x, pmn.y + P(6)), ImVec2(pmx.x, pmx.y + P(8)), IM_COL32(0, 0, 0, (int)(90 * e * ia)), P(14));
        dl->AddRectFilled(pmn, pmx, IM_COL32(10, 16, 30, (int)(245 * e * ia)), P(14));
        dl->AddRect(pmn, pmx, Col(kCyan, 0.45f * e * ia), P(14), 0, 1.4f);
        dl->PushClipRect(pmn, pmx, true);

        Text(dl, fBold, P(12.5f), ImVec2(pmn.x + P(16), pmn.y + P(10)), Col(kMuted, e * ia),
             pads.size() > 1 ? "CONTROLLERS - CLICK ONE TO USE IT" : "CONTROLLER");
        float ry = pmn.y + headH;
        int sel = app.input.SelectedPad();
        for (size_t i = 0; i < pads.size(); ++i) {
            ImVec2 rmn(pmn.x + P(8), ry), rmx(pmx.x - P(8), ry + rowH - P(4));
            bool hov = false, clicked = false;
            if (allowMouse && app.padMenuOpen) {
                ImGui::SetCursorScreenPos(rmn);
                ImGui::PushID(300 + (int)i);
                clicked = ImGui::InvisibleButton("##padrow", ImVec2(rmx.x - rmn.x, rmx.y - rmn.y));
                hov = ImGui::IsItemHovered();
                ImGui::PopID();
                if (hov) app.padMenuCursor = (int)i;
                if (clicked) {
                    app.input.SelectPad((int)i);
                    app.input.PlaySelectFeedback();
                    PushToast(app, "Controller: " + pads[i].name, 1);
                    Audio::Play(Sfx::Select);
                    app.padMenuOpen = false;
                }
            }
            bool cursor = ((int)i == app.padMenuCursor);
            bool isSel = ((int)i == sel);
            if (isSel) dl->AddRectFilled(rmn, rmx, IM_COL32(0, 132, 255, (int)(46 * e * ia)), P(10));
            else if (cursor || hov) dl->AddRectFilled(rmn, rmx, IM_COL32(255, 255, 255, (int)(18 * e * ia)), P(10));
            if (cursor && app.padMenuOpen)
                dl->AddRect(rmn, rmx, Col(kCyan, 0.5f * e * ia), P(10), 0, 1.2f);

            ImVec2 dc(rmn.x + P(16), (rmn.y + rmx.y) * 0.5f);
            dl->AddCircleFilled(dc, P(5), Col(FamilyColor(pads[i].family), e * ia), 14);
            std::string nm = FitText(fReg, P(14.5f), pads[i].name, panelW - P(150));
            Text(dl, isSel ? fBold : fReg, P(14.5f), ImVec2(rmn.x + P(30), (rmn.y + rmx.y) * 0.5f - P(7.5f)),
                 Col(isSel ? kText : kMuted, e * ia), nm.c_str());
            std::string tag = pads[i].xinput ? std::string(FamilyName(pads[i].family)) + " - XInput"
                                             : std::string(FamilyName(pads[i].family));
            if (isSel) tag += " - SELECTED";
            else if (pads[i].active) tag += " - in use";
            float tw = TextW(fReg, P(11.5f), tag.c_str());
            Text(dl, fReg, P(11.5f), ImVec2(rmx.x - tw - P(10), (rmn.y + rmx.y) * 0.5f - P(6)),
                 Col(isSel ? kCyan : kMuted, e * ia * 0.95f), tag.c_str());
            ry += rowH;
        }
        dl->PopClipRect();
    }
}

} // namespace ui
