#include "UIInternal.h"
#include "../Browser.h"
#include <cctype>
#include <cstring>

// ---------------------------------------------------------------------------
// On-screen keyboard: controller-friendly text entry for the places that
// need typing - library search, the browser address bar, the Downloads URL
// field and the PCS "Add New Game" form. It edits a scratch buffer
// (app.oskBuf); Done writes the text back to the target, Cancel discards.
// ---------------------------------------------------------------------------

namespace ui {
namespace {

struct Key {
    int kind = 0;   // 0 char, 1 shift, 2 space, 3 backspace, 4 done, 5 cancel
    char ch = 0;
    const char* label = "";
    int span = 1;
};

const std::vector<std::vector<Key>>& Rows() {
    static std::vector<std::vector<Key>> rows;
    if (rows.empty()) {
        auto charRow = [](const char* chars) {
            std::vector<Key> r;
            for (const char* p = chars; *p; ++p) { Key k; k.ch = *p; r.push_back(k); }
            return r;
        };
        rows.push_back(charRow("1234567890"));
        rows.push_back(charRow("qwertyuiop"));
        rows.push_back(charRow("asdfghjkl"));
        std::vector<Key> r3 = charRow("zxcvbnm");
        for (const char* p = ".@-_"; *p; ++p) { Key k; k.ch = *p; r3.push_back(k); }
        rows.push_back(r3);
        std::vector<Key> r4;
        r4.push_back(Key{ 1, 0, "Shift", 2 });
        r4.push_back(Key{ 2, ' ', "Space", 4 });
        r4.push_back(Key{ 3, 0, "Delete", 2 });
        r4.push_back(Key{ 4, 0, "Done", 2 });
        r4.push_back(Key{ 5, 0, "Cancel", 2 });
        rows.push_back(r4);
    }
    return rows;
}

const char* TargetTitle(int target) {
    switch (target) {
        case 0: return "Search games";
        case 1: return "Address or search";
        case 2: return "Download link";
        case 3: return "Game name";
        case 4: return "Game link";
        case 5: return "Icon image URL";
        default: return "Type";
    }
}

std::string UrlEncode(const std::string& s) {
    std::string out;
    const char* hex = "0123456789ABCDEF";
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else if (c == ' ') out += '+';
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

void ApplyOsk(AppState& app) {
    std::string v = app.oskBuf;
    switch (app.oskTarget) {
        case 0:
            std::snprintf(app.libQuery, sizeof(app.libQuery), "%s", v.c_str());
            RebuildOrder(app, -1);
            break;
        case 1: {
            std::string u = v;
            size_t b = u.find_first_not_of(" \t");
            size_t e = u.find_last_not_of(" \t");
            u = (b == std::string::npos) ? "" : u.substr(b, e - b + 1);
            if (!u.empty()) {
                if (u.find("://") == std::string::npos) {
                    if (u.find('.') != std::string::npos && u.find(' ') == std::string::npos)
                        u = "https://" + u;
                    else
                        u = "https://www.google.com/search?q=" + UrlEncode(u);
                }
                Browser::Navigate(u);
            }
            break;
        }
        case 2: std::snprintf(app.dlUrl, sizeof(app.dlUrl), "%s", v.c_str()); break;
        case 3: std::snprintf(app.pcsName, sizeof(app.pcsName), "%s", v.c_str()); break;
        case 4: std::snprintf(app.pcsUrl, sizeof(app.pcsUrl), "%s", v.c_str()); break;
        case 5: std::snprintf(app.pcsIcon, sizeof(app.pcsIcon), "%s", v.c_str()); break;
    }
}

void ActivateKey(AppState& app, const Key& k) {
    size_t len = std::strlen(app.oskBuf);
    switch (k.kind) {
        case 0: {
            if (len + 1 < sizeof(app.oskBuf)) {
                char c = k.ch;
                if (app.oskShift && c >= 'a' && c <= 'z') c = (char)std::toupper((unsigned char)c);
                app.oskBuf[len] = c;
                app.oskBuf[len + 1] = '\0';
                Audio::Play(Sfx::Move);
            }
            break;
        }
        case 1: app.oskShift = !app.oskShift; Audio::Play(Sfx::Toggle); break;
        case 2:
            if (len + 1 < sizeof(app.oskBuf)) { app.oskBuf[len] = ' '; app.oskBuf[len + 1] = '\0'; Audio::Play(Sfx::Move); }
            break;
        case 3:
            if (len > 0) { app.oskBuf[len - 1] = '\0'; Audio::Play(Sfx::Back); }
            break;
        case 4: ApplyOsk(app); app.oskOpen = false; Audio::Play(Sfx::Success); break;
        case 5: app.oskOpen = false; Audio::Play(Sfx::Close); break;
    }
}

} // namespace

void OpenOsk(AppState& app, int target) {
    app.oskTarget = target;
    const char* src = "";
    switch (target) {
        case 0: src = app.libQuery; break;
        case 1: {
            static std::string cur;
            cur = Browser::CurrentUrl();
            src = cur.c_str();
            break;
        }
        case 2: src = app.dlUrl; break;
        case 3: src = app.pcsName; break;
        case 4: src = app.pcsUrl; break;
        case 5: src = app.pcsIcon; break;
    }
    std::snprintf(app.oskBuf, sizeof(app.oskBuf), "%s", src);
    app.oskRow = 1;
    app.oskCol = 0;
    app.oskShift = false;
    app.oskOpen = true;
    Audio::Play(Sfx::Open);
}

void HandleOskNav(AppState& app, const NavSignals& nav) {
    const auto& rows = Rows();
    int rowLen = (int)rows[app.oskRow].size();
    if (nav.left)  { app.oskCol = (app.oskCol + rowLen - 1) % rowLen; Audio::Play(Sfx::Move); }
    if (nav.right) { app.oskCol = (app.oskCol + 1) % rowLen; Audio::Play(Sfx::Move); }
    if (nav.up)   { app.oskRow = std::max(0, app.oskRow - 1); Audio::Play(Sfx::Move); }
    if (nav.down) { app.oskRow = std::min((int)rows.size() - 1, app.oskRow + 1); Audio::Play(Sfx::Move); }
    app.oskCol = std::min(app.oskCol, (int)rows[app.oskRow].size() - 1);
    if (nav.confirm) ActivateKey(app, rows[app.oskRow][app.oskCol]);
    else if (nav.back) { app.oskOpen = false; Audio::Play(Sfx::Close); }
}

void DrawOsk(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float t) {
    const auto& rows = Rows();
    // dim + click blocker
    dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(3, 5, 10, 190));
    ImGui::SetCursorScreenPos(wp);
    ImGui::InvisibleButton("##oskblock", ws);

    const float cellW = P(54), cellH = P(50), gap = P(7), pad = P(22);
    float maxRowW = 0;
    for (const auto& r : rows) {
        float w = 0;
        for (const Key& k : r) w += k.span * cellW + (k.span - 1) * gap;
        w += (float)(r.size() - 1) * gap;
        maxRowW = std::max(maxRowW, w);
    }
    const float pw = maxRowW + pad * 2;
    const float ph = pad + P(30) + P(52) + 5 * cellH + 4 * gap + pad;
    ImVec2 pmn(wp.x + (ws.x - pw) * 0.5f, wp.y + (ws.y - ph) * 0.5f);
    ImVec2 pmx(pmn.x + pw, pmn.y + ph);
    dl->AddRectFilled(pmn, pmx, IM_COL32(10, 15, 28, 254), P(16));
    dl->AddRect(pmn, pmx, Col(kCyan, 0.55f), P(16), 0, 1.5f);

    Text(dl, fBold, P(16), ImVec2(pmn.x + pad, pmn.y + P(14)), IM_COL32(245, 248, 255, 255), TargetTitle(app.oskTarget));
    Text(dl, fReg, P(11.5f), ImVec2(pmx.x - pad - TextW(fReg, P(11.5f), "Done applies - Cancel discards"), pmn.y + P(17)),
         Col(kMuted), "Done applies - Cancel discards");

    // preview line (shows the tail when the text is long)
    ImVec2 vmn(pmn.x + pad, pmn.y + P(48)), vmx(pmx.x - pad, vmn.y + P(40));
    dl->AddRectFilled(vmn, vmx, IM_COL32(5, 8, 16, 255), P(9));
    std::string shown = app.oskBuf;
    while (!shown.empty() && TextW(fReg, P(16), shown.c_str()) > (vmx.x - vmn.x) - P(30)) shown.erase(shown.begin());
    Text(dl, fReg, P(16), ImVec2(vmn.x + P(12), vmn.y + P(11)), IM_COL32(235, 242, 255, 255), shown.c_str());
    if ((int)(t * 2.0f) % 2 == 0) {
        float cx = vmn.x + P(12) + TextW(fReg, P(16), shown.c_str()) + P(2);
        dl->AddRectFilled(ImVec2(cx, vmn.y + P(9)), ImVec2(cx + P(9), vmn.y + P(29)), Col(kCyan), P(2));
    }

    float y = vmn.y + P(52);
    for (int ri = 0; ri < (int)rows.size(); ++ri) {
        const auto& r = rows[ri];
        float rw = 0;
        for (const Key& k : r) rw += k.span * cellW + (k.span - 1) * gap;
        rw += (float)(r.size() - 1) * gap;
        float x = pmn.x + (pw - rw) * 0.5f;
        for (int ci = 0; ci < (int)r.size(); ++ci) {
            const Key& k = r[ci];
            float kw = k.span * cellW + (k.span - 1) * gap;
            ImVec2 kmn(x, y), kmx(x + kw, y + cellH);
            bool focused = (app.oskRow == ri && app.oskCol == ci);
            ImGui::SetCursorScreenPos(kmn);
            ImGui::PushID(900 + ri * 32 + ci);
            bool clicked = ImGui::InvisibleButton("##osk", ImVec2(kw, cellH));
            bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            ImU32 fill = IM_COL32(255, 255, 255, 10);
            if (k.kind == 4) fill = IM_COL32(30, 90, 50, 200);
            else if (k.kind == 5) fill = IM_COL32(90, 34, 40, 200);
            else if (k.kind == 1 && app.oskShift) fill = IM_COL32(70, 90, 30, 220);
            if (focused) fill = Col(kCyan, 0.38f);
            else if (hov) fill = IM_COL32(255, 255, 255, 26);
            dl->AddRectFilled(kmn, kmx, fill, P(10));
            if (focused) dl->AddRect(kmn, kmx, Col(kCyan), P(10), 0, 2.0f);
            char label[4] = { 0, 0, 0, 0 };
            const char* text = k.label;
            if (k.kind == 0) {
                label[0] = (app.oskShift && k.ch >= 'a' && k.ch <= 'z')
                               ? (char)std::toupper((unsigned char)k.ch) : k.ch;
                text = label;
            }
            TextCenter(dl, fBold, k.kind == 0 ? P(17) : P(13.5f),
                       ImVec2((kmn.x + kmx.x) * 0.5f, (kmn.y + kmx.y) * 0.5f),
                       IM_COL32(240, 245, 255, 255), text);
            if (clicked) {
                app.oskRow = ri;
                app.oskCol = ci;
                ActivateKey(app, k);
            }
            x += kw + gap;
        }
        y += cellH + gap;
    }
}

} // namespace ui
