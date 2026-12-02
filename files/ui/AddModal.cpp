#include "UIInternal.h"
#include "../HubData.h"
#include "../IconCache.h"
#include "../Downloader.h"
#include <cstring>
#include <cstdio>
#include <cctype>

// ---------------------------------------------------------------------------
// Add Game hub. Four tabs on the left, content on the right:
//   Local     - games found on this PC (Desktop shortcuts + the whole Steam
//               library) with one-click add, plus the classic manual
//               browse / type-a-path form.
//   Official  - store cards (Steam, Epic, GOG, Xbox, EA, Ubisoft).
//   Unofficial- website cards from unofficial.json (editable).
//   PCS       - popular-game cards from pcs.json (editable) + an
//               "Add New Game" form that writes back to pcs.json.
// Opening any link first asks: built-in browser (recommended, ad blocking)
// or Chrome. Works with controller, keyboard and mouse.
// ---------------------------------------------------------------------------

namespace ui {
namespace {

struct StoreInfo { const char* name; const char* tagline; const char* url; ImU32 color; const char* icon; };
const StoreInfo kStores[] = {
    { "Steam",        "The biggest PC game store",   "https://store.steampowered.com", IM_COL32(42, 71, 94, 255), "https://www.google.com/s2/favicons?domain=store.steampowered.com&sz=128" },
    { "Epic Games",   "Free games every week",       "https://store.epicgames.com",    IM_COL32(38, 38, 42, 255), "https://www.google.com/s2/favicons?domain=store.epicgames.com&sz=128" },
    { "GOG",          "DRM-free games",              "https://www.gog.com",            IM_COL32(134, 50, 138, 255), "https://www.google.com/s2/favicons?domain=www.gog.com&sz=128" },
    { "Xbox",         "Game Pass & the Xbox store",  "https://www.xbox.com/games",     IM_COL32(16, 124, 16, 255), "https://www.google.com/s2/favicons?domain=www.xbox.com&sz=128" },
    { "EA",           "FC, Battlefield, The Sims",   "https://www.ea.com/games",       IM_COL32(220, 40, 45, 255), "https://www.google.com/s2/favicons?domain=www.ea.com&sz=128" },
    { "Ubisoft",      "Assassin's Creed, Far Cry",   "https://store.ubisoft.com",      IM_COL32(0, 90, 200, 255), "https://www.google.com/s2/favicons?domain=store.ubisoft.com&sz=128" },
};
const int kStoreCount = (int)(sizeof(kStores) / sizeof(kStores[0]));

const char* kTabNames[4] = { "Local", "Official", "Unofficial", "PCS" };
const char* kTabSubs[4]  = { "On this PC", "Game stores", "Websites - JSON", "Popular games" };

std::string HostOf(const std::string& url) {
    size_t p = url.find("://");
    std::string h = (p == std::string::npos) ? url : url.substr(p + 3);
    h = h.substr(0, h.find('/'));
    if (h.rfind("www.", 0) == 0) h = h.substr(4);
    return h;
}

ImU32 CardColor(const LinkCard& c) {
    if (c.color.size() == 7 && c.color[0] == '#') {
        unsigned v = 0;
        if (std::sscanf(c.color.c_str() + 1, "%x", &v) == 1)
            return IM_COL32((v >> 16) & 255, (v >> 8) & 255, v & 255, 255);
    }
    static const ImU32 palette[] = {
        IM_COL32(66, 133, 244, 255), IM_COL32(219, 68, 55, 255), IM_COL32(15, 157, 88, 255),
        IM_COL32(244, 160, 0, 255),  IM_COL32(171, 71, 188, 255), IM_COL32(0, 172, 193, 255),
        IM_COL32(124, 179, 66, 255), IM_COL32(255, 112, 67, 255),
    };
    unsigned h = 2166136261u;
    for (char ch : c.name) { h ^= (unsigned char)ch; h *= 16777619u; }
    return palette[h % 8];
}

bool InLibrary(AppState& app, const std::string& path) {
    for (const GameEntry& g : app.library.games) if (g.exePath == path) return true;
    return false;
}

int ContentCount(AppState& app) {
    switch (app.addTab) {
        case 0:  return (int)app.localGames.size() + 2;      // games + Browse + Add
        case 1:  return kStoreCount;
        case 2:  return (int)app.unofficialCards.size();
        default: return (int)app.pcsCards.size() + 1;        // games + "add new"
    }
}

void AskOpen(AppState& app, const std::string& url, const std::string& label) {
    app.linkAskUrl = url;
    app.linkAskLabel = label;
    app.linkAskCursor = 0;              // built-in (recommended) preselected
    app.linkAskOpen = true;
    Audio::Play(Sfx::Open);
}

void ChooseLink(AppState& app) {
    std::string url = app.linkAskUrl, label = app.linkAskLabel;
    int choice = app.linkAskCursor;
    app.linkAskOpen = false;
    app.addOpen = false;
    if (choice == 0) OpenLinkInBrowser(app, url, label);
    else if (choice == 1) OpenLinkExternal(app, url, label);
    else {
        // Download it: aria2 when it is there (queued while the engine
        // starts), the built-in fallback when aria2c.exe is missing.
        int r = Downloader::DownloadSmart(url);
        if (r >= 0) {
            PushToast(app, r == 0 ? "Download started - " + label
                         : r == 1 ? "Queued - engine is starting - " + label
                                  : "Downloading - " + label, 1);
            Audio::Play(Sfx::Success);
            OpenDownloads(app);
        } else {
            PushToast(app, "Could not start that download", 2);
            Audio::Play(Sfx::Error);
        }
    }
}

void DoBrowse(AppState& app) {
    Audio::Play(Sfx::Select);
    BrowseExe(app.hwnd, app.newPath, sizeof(app.newPath), app.newName, sizeof(app.newName));
    if (app.newPath[0]) app.addCursor = (int)app.localGames.size() + 1;   // jump to "Add"
}

void DoManualAdd(AppState& app) {
    if (AddGame(app, app.newName, app.newPath, true)) {
        app.addOpen = false;
    } else if (app.input.PadCount() > 0 && app.settings.rumbleFeedback) {
        app.input.Rumble(0.8f, 160);
    }
}

void ActivateContent(AppState& app) {
    int cur = app.addCursor;
    if (app.addTab == 0) {
        int n = (int)app.localGames.size();
        if (cur < n) {
            const DetectedGame& g = app.localGames[cur];
            if (!InLibrary(app, g.path)) {
                if (AddGame(app, g.name, g.path, true)) Audio::Play(Sfx::Success);
            } else Audio::Play(Sfx::Move);
        } else if (cur == n) DoBrowse(app);
        else DoManualAdd(app);
    } else if (app.addTab == 1) {
        if (cur >= 0 && cur < kStoreCount) AskOpen(app, kStores[cur].url, kStores[cur].name);
    } else if (app.addTab == 2) {
        if (cur >= 0 && cur < (int)app.unofficialCards.size())
            AskOpen(app, app.unofficialCards[cur].url, app.unofficialCards[cur].name);
    } else {
        if (cur >= 0 && cur < (int)app.pcsCards.size()) {
            const LinkCard& c = app.pcsCards[cur];
            if (c.links.size() > 1) {
                app.pcsPickCard = cur;
                app.pcsPickCursor = 0;
                app.pcsPickOpen = true;
                Audio::Play(Sfx::Open);
            } else {
                // PCS links open in the built-in browser (with ad blocking).
                std::string url = c.links.empty() ? c.url : c.links[0].second;
                std::string name = c.name;
                app.addOpen = false;
                OpenLinkInBrowser(app, url, name);
            }
        }
        else {   // the "+ Add New Game" card
            app.pcsFormOpen = true;
            app.pcsName[0] = '\0';
            app.pcsUrl[0] = '\0';
            app.pcsIcon[0] = '\0';
            Audio::Play(Sfx::Open);
        }
    }
}

bool SavePcsForm(AppState& app) {
    std::string name = app.pcsName;
    std::string url = app.pcsUrl;
    if (name.empty() || url.empty()) { Audio::Play(Sfx::Error); return false; }
    if (url.find("://") == std::string::npos) url = "https://" + url;
    LinkCard c;
    c.name = name;
    c.url = url;
    c.note = HostOf(url);
    c.icon = app.pcsIcon;
    if (!c.icon.empty() && c.icon.find("://") == std::string::npos) c.icon = "https://" + c.icon;
    app.pcsCards.push_back(c);
    SaveCards("pcs.json", app.pcsCards);
    app.pcsFormOpen = false;
    app.addCursor = (int)app.pcsCards.size() - 1;
    PushToast(app, "Added \"" + name + "\" to PCS", 1);
    Audio::Play(Sfx::Success);
    return true;
}

// Focus ring + hover bookkeeping for one hub item. Returns true on click.
bool HubItem(AppState& app, ImDrawList* dl, int id, ImVec2 mn, ImVec2 mx, bool focused, float t, float round) {
    ImGui::SetCursorScreenPos(mn);
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##hub", ImVec2(mx.x - mn.x, mx.y - mn.y));
    bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    if (hov && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f)) {
        app.addZone = 1;
        app.addCursor = id - 1000;
    }
    if (focused) {
        float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
        dl->AddRect(ImVec2(mn.x - P(3), mn.y - P(3)), ImVec2(mx.x + P(3), mx.y + P(3)), Col(kCyan, pulse), round + P(3), 0, P(2.2f));
    }
    return clicked;
}

void DrawTabIcon(ImDrawList* dl, int tab, ImVec2 c, ImU32 col) {
    float s = P(11);
    if (tab == 0) {            // monitor
        dl->AddRect(ImVec2(c.x - s, c.y - s * 0.75f), ImVec2(c.x + s, c.y + s * 0.45f), col, P(3), 0, P(2));
        dl->AddLine(ImVec2(c.x, c.y + s * 0.45f), ImVec2(c.x, c.y + s * 0.8f), col, P(2));
        dl->AddLine(ImVec2(c.x - s * 0.5f, c.y + s * 0.85f), ImVec2(c.x + s * 0.5f, c.y + s * 0.85f), col, P(2));
    } else if (tab == 1) {     // star
        ImVec2 pts[10];
        for (int i = 0; i < 10; ++i) {
            float ang = -1.5708f + i * 0.62832f;
            float r = (i % 2 == 0) ? s : s * 0.45f;
            pts[i] = ImVec2(c.x + std::cos(ang) * r, c.y + std::sin(ang) * r);
        }
        dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, P(1.8f));
    } else if (tab == 2) {     // globe
        dl->AddCircle(c, s * 0.85f, col, 24, P(1.8f));
        dl->AddLine(ImVec2(c.x - s * 0.85f, c.y), ImVec2(c.x + s * 0.85f, c.y), col, P(1.4f));
        dl->AddEllipse(ImVec2(c.x, c.y), ImVec2(s * 0.38f, s * 0.85f), col, 0.0f, 24, P(1.4f));
    } else {                   // PCS chip
        TextCenter(dl, fBold, P(13), c, col, "PCS");
    }
}

} // namespace

void OpenAdd(AppState& app) {
    if (app.addOpen) return;
    app.padMenuOpen = false;
    app.addOpen = true;
    app.addTab = 0;
    app.addZone = 1;
    app.addCursor = 0;
    app.addTop = 0;
    app.linkAskOpen = false;
    app.pcsFormOpen = false;
    app.newName[0] = '\0';
    app.newPath[0] = '\0';
    app.localGames = ScanLocalGames();
    app.unofficialCards = LoadCards("unofficial.json");
    app.pcsCards = LoadCards("pcs.json");
    Audio::Play(Sfx::Open);
}

void CloseAdd(AppState& app) {
    if (!app.addOpen) return;
    app.addOpen = false;
    app.linkAskOpen = false;
    app.pcsFormOpen = false;
    app.pcsPickOpen = false;
    Audio::Play(Sfx::Close);
}

void HandleAddNav(AppState& app, const NavSignals& nav) {
    if (app.pcsPickOpen) {
        if (app.pcsPickCard < 0 || app.pcsPickCard >= (int)app.pcsCards.size()) { app.pcsPickOpen = false; return; }
        const LinkCard& c = app.pcsCards[app.pcsPickCard];
        int n = (int)c.links.size();
        if (nav.back) { app.pcsPickOpen = false; Audio::Play(Sfx::Close); return; }
        if (nav.down && n > 0) { app.pcsPickCursor = (app.pcsPickCursor + 1) % n; Audio::Play(Sfx::Move); }
        if (nav.up && n > 0)   { app.pcsPickCursor = (app.pcsPickCursor + n - 1) % n; Audio::Play(Sfx::Move); }
        if (nav.confirm && n > 0) {
            std::string url = c.links[app.pcsPickCursor].second;
            std::string label = c.name + " (" + c.links[app.pcsPickCursor].first + ")";
            app.pcsPickOpen = false;
            app.addOpen = false;
            OpenLinkInBrowser(app, url, label);
        }
        return;
    }
    if (app.linkAskOpen) {
        if (nav.back) { app.linkAskOpen = false; Audio::Play(Sfx::Close); return; }
        if (nav.down) { app.linkAskCursor = (app.linkAskCursor + 1) % 3; Audio::Play(Sfx::Move); }
        if (nav.up)   { app.linkAskCursor = (app.linkAskCursor + 2) % 3; Audio::Play(Sfx::Move); }
        if (nav.confirm) ChooseLink(app);
        return;
    }
    if (app.pcsFormOpen) {
        if (nav.back) { app.pcsFormOpen = false; Audio::Play(Sfx::Close); return; }
        if (nav.confirm) SavePcsForm(app);
        return;
    }
    if (nav.back) { CloseAdd(app); return; }

    if (app.addZone == 0) {
        if (nav.up)   { app.addTab = std::max(0, app.addTab - 1); app.addCursor = 0; app.addTop = 0; Audio::Play(Sfx::Move); }
        if (nav.down) { app.addTab = std::min(3, app.addTab + 1); app.addCursor = 0; app.addTop = 0; Audio::Play(Sfx::Move); }
        if (nav.right || nav.confirm) { app.addZone = 1; Audio::Play(Sfx::Select); }
        return;
    }
    // content zone
    int cols = (app.addTab == 1) ? 3 : (app.addTab == 3) ? 2 : 1;
    int count = ContentCount(app);
    if (nav.left) {
        if (cols > 1 && app.addCursor % cols != 0) { app.addCursor--; Audio::Play(Sfx::Move); }
        else { app.addZone = 0; Audio::Play(Sfx::Move); }
    }
    if (nav.right && cols > 1 && count > 0) { app.addCursor = std::min(count - 1, app.addCursor + 1); Audio::Play(Sfx::Move); }
    if (nav.up && count > 0)   { app.addCursor = std::max(0, app.addCursor - cols); Audio::Play(Sfx::Move); }
    if (nav.down && count > 0) { app.addCursor = std::min(count - 1, app.addCursor + cols); Audio::Play(Sfx::Move); }
    if (nav.confirm && count > 0) ActivateContent(app);
}

namespace {

void ClipText(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 col, const std::string& s, float maxX) {
    dl->PushClipRect(pos, ImVec2(maxX, pos.y + size * 1.5f), true);
    Text(dl, f, size, pos, col, s.c_str());
    dl->PopClipRect();
}

std::string FitPath(ImDrawList* dl, const std::string& path, float maxW) {
    if (TextW(fReg, P(12), path.c_str()) <= maxW) return path;
    std::string s = path;
    while (s.size() > 8 && TextW(fReg, P(12), ("..." + s).c_str()) > maxW) s.erase(s.begin());
    return "..." + s;
}

void DrawLocal(AppState& app, ImDrawList* dl, ImVec2 c0, float cw, float ch, float t) {
    int n = (int)app.localGames.size();
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "Found on this PC - %d game%s", n, n == 1 ? "" : "s");
    Text(dl, fBold, P(16), c0, IM_COL32(255, 255, 255, 255), hdr);
    Text(dl, fReg, P(12), ImVec2(c0.x, c0.y + P(22)), Col(kMuted), "Desktop shortcuts + your Steam library. Select a game to add it.");

    const float manualH = P(132);
    float listY = c0.y + P(48);
    float listH = ch - P(48) - manualH;
    const float rowH = P(54);
    int visible = std::max(1, (int)(listH / rowH));
    if (app.addCursor < n) {
        if (app.addCursor < app.addTop) app.addTop = app.addCursor;
        if (app.addCursor >= app.addTop + visible) app.addTop = app.addCursor - visible + 1;
    } else app.addTop = std::max(0, n - visible);
    app.addTop = std::clamp(app.addTop, 0, std::max(0, n - 1));

    if (n == 0) {
        Text(dl, fReg, P(14), ImVec2(c0.x, listY + P(10)), Col(kMuted),
             "Nothing found - no Desktop shortcuts and no Steam games detected. Use Browse below.");
    }
    for (int i = app.addTop; i < std::min(n, app.addTop + visible); ++i) {
        const DetectedGame& g = app.localGames[i];
        float y = listY + (i - app.addTop) * rowH;
        ImVec2 mn(c0.x, y), mx(c0.x + cw, y + rowH - P(6));
        bool focused = app.addZone == 1 && app.addCursor == i;
        dl->AddRectFilled(mn, mx, focused ? IM_COL32(34, 50, 84, 255) : IM_COL32(22, 32, 56, 200), P(12));
        bool clicked = HubItem(app, dl, 1000 + i, mn, mx, focused, t, P(12));
        GameEntry ge; ge.name = g.name; ge.exePath = g.path;
        DrawGameArt(dl, ge, ImVec2(mn.x + P(7), mn.y + P(5)), ImVec2(mn.x + P(45), mn.y + P(43)), P(8), 1.0f);
        ClipText(dl, fBold, P(14.5f), ImVec2(mn.x + P(56), mn.y + P(6)), IM_COL32(245, 248, 255, 255), g.name, mx.x - P(120));
        std::string sub = g.source + "  -  " + (g.path.rfind("steam://", 0) == 0 ? std::string("launches via Steam") : g.path);
        ClipText(dl, fReg, P(11.5f), ImVec2(mn.x + P(56), mn.y + P(27)), Col(kMuted), sub, mx.x - P(120));
        if (InLibrary(app, g.path)) {
            const char* s = "Added";
            Text(dl, fBold, P(13), ImVec2(mx.x - P(16) - TextW(fBold, P(13), s), mn.y + P(15)), Col(kGreen), s);
        } else {
            const char* s = "+ Add";
            float w = TextW(fBold, P(13), s) + P(18);
            dl->AddRectFilled(ImVec2(mx.x - P(12) - w, mn.y + P(10)), ImVec2(mx.x - P(12), mn.y + P(34)),
                              focused ? IM_COL32(240, 245, 255, 255) : IM_COL32(48, 68, 110, 255), P(8));
            TextCenter(dl, fBold, P(13), ImVec2(mx.x - P(12) - w * 0.5f, mn.y + P(22)),
                       focused ? IM_COL32(8, 14, 30, 255) : IM_COL32(235, 242, 255, 255), s);
        }
        if (clicked) { app.addCursor = i; ActivateContent(app); }
    }

    // ---- manual add (classic form) ----
    float my = c0.y + ch - manualH + P(10);
    dl->AddLine(ImVec2(c0.x, my - P(8)), ImVec2(c0.x + cw, my - P(8)), Col(kMuted, 0.25f), 1.0f);
    Text(dl, fBold, P(14), ImVec2(c0.x, my), IM_COL32(255, 255, 255, 255), "Or add manually");
    GameEntry preview;
    preview.name = app.newName[0] ? app.newName : "?";
    preview.exePath = app.newPath;
    DrawGameArt(dl, preview, ImVec2(c0.x, my + P(26)), ImVec2(c0.x + P(58), my + P(84)), P(10), 1.0f);
    ImGui::SetCursorScreenPos(ImVec2(c0.x + P(72), my + P(24)));
    ImGui::SetNextItemWidth(cw - P(72));
    ImGui::InputTextWithHint("##hubname", "Game title", app.newName, sizeof(app.newName));
    ImGui::SetCursorScreenPos(ImVec2(c0.x + P(72), my + P(60)));
    ImGui::SetNextItemWidth(cw - P(72));
    ImGui::InputTextWithHint("##hubpath", "Path to the game (C:\\Games\\...\\game.exe)", app.newPath, sizeof(app.newPath));

    // Browse / Add buttons (content items n and n+1)
    struct B { const char* label; int idx; float w; bool primary; };
    B btns[2] = { { "Browse...", n, P(140), false }, { "Add to Library", n + 1, P(180), true } };
    float bx = c0.x + cw - (btns[0].w + btns[1].w + P(12));
    float by = c0.y + ch - P(38);
    for (const B& b : btns) {
        ImVec2 mn(bx, by), mx(bx + b.w, by + P(34));
        bool focused = app.addZone == 1 && app.addCursor == b.idx;
        dl->AddRectFilled(mn, mx, b.primary ? (focused ? IM_COL32(255, 255, 255, 255) : IM_COL32(228, 236, 250, 255))
                                            : (focused ? IM_COL32(52, 74, 118, 255) : IM_COL32(32, 46, 78, 230)), P(9));
        bool clicked = HubItem(app, dl, 1000 + b.idx, mn, mx, focused, t, P(9));
        TextCenter(dl, fBold, P(14), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f),
                   b.primary ? IM_COL32(8, 14, 30, 255) : IM_COL32(235, 242, 255, 255), b.label);
        if (clicked) { app.addCursor = b.idx; ActivateContent(app); }
        bx += b.w + P(12);
    }
}

void DrawStoreIcon(ImDrawList* dl, int idx, ImVec2 c) {
    const ImU32 W = IM_COL32(255, 255, 255, 255);
    switch (idx) {
        case 0:   // Steam: ring + piston arm + joint
            dl->AddCircle(c, P(13), W, 28, P(2.2f));
            dl->AddCircleFilled(ImVec2(c.x - P(5), c.y + P(5.5f)), P(4.6f), W, 16);
            dl->AddLine(ImVec2(c.x - P(5), c.y + P(5.5f)), ImVec2(c.x + P(6.5f), c.y - P(6.5f)), W, P(3.6f));
            dl->AddCircle(ImVec2(c.x + P(7.5f), c.y - P(7.5f)), P(4.2f), W, 16, P(2));
            break;
        case 1:   // Epic Games
            TextCenter(dl, fBold, P(13), c, W, "EPIC");
            break;
        case 2:   // GOG
            TextCenter(dl, fBold, P(14), c, W, "GOG");
            break;
        case 3:   // Xbox: ring + X
            dl->AddCircle(c, P(12.5f), W, 28, P(2.2f));
            dl->AddLine(ImVec2(c.x - P(6.5f), c.y - P(6.5f)), ImVec2(c.x + P(6.5f), c.y + P(6.5f)), W, P(2.6f));
            dl->AddLine(ImVec2(c.x + P(6.5f), c.y - P(6.5f)), ImVec2(c.x - P(6.5f), c.y + P(6.5f)), W, P(2.6f));
            break;
        case 4:   // EA
            TextCenter(dl, fBold, P(17), c, W, "EA");
            break;
        default:  // Ubisoft: concentric rings
            dl->AddCircle(c, P(12), W, 28, P(2));
            dl->AddCircle(c, P(7), W, 24, P(2));
            dl->AddCircleFilled(c, P(2.4f), W, 12);
            break;
    }
}

void DrawImageCover(ImDrawList* dl, ID3D11ShaderResourceView* tex, float imgAspect,
                    ImVec2 mn, ImVec2 mx, float rounding);

void DrawOfficial(AppState& app, ImDrawList* dl, ImVec2 c0, float cw, float, float t) {
    Text(dl, fBold, P(16), c0, IM_COL32(255, 255, 255, 255), "Official stores");
    Text(dl, fReg, P(12), ImVec2(c0.x, c0.y + P(22)), Col(kMuted), "Open a store, sign in and install - games you install appear under Local next time.");
    const int cols = 3;
    float gap = P(14);
    float cardW = (cw - gap * (cols - 1)) / cols;
    float cardH = P(118);
    float y0 = c0.y + P(50);
    for (int i = 0; i < kStoreCount; ++i) {
        const StoreInfo& s = kStores[i];
        float x = c0.x + (i % cols) * (cardW + gap);
        float y = y0 + (i / cols) * (cardH + gap);
        ImVec2 mn(x, y), mx(x + cardW, y + cardH);
        bool focused = app.addZone == 1 && app.addCursor == i;
        unsigned r = s.color & 255, g = (s.color >> 8) & 255, b = (s.color >> 16) & 255;
        dl->AddRectFilled(mn, mx, IM_COL32(r, g, b, focused ? 92 : 56), P(14));
        dl->AddRectFilled(mn, ImVec2(mx.x, mn.y + P(5)), s.color, P(2));
        bool clicked = HubItem(app, dl, 1000 + i, mn, mx, focused, t, P(14));
        // brand icon tile: the store's real logo once it has downloaded,
        // the drawn brand mark until then.
        ImVec2 tm(x + P(16), y + P(16)), tx(tm.x + P(46), tm.y + P(46));
        dl->AddRectFilled(tm, tx, s.color, P(11));
        float iconAspect = 1.0f;
        ID3D11ShaderResourceView* logo = s.icon ? IconCache::Get(s.icon, &iconAspect) : nullptr;
        if (logo) DrawImageCover(dl, logo, iconAspect, tm, tx, P(11));
        else DrawStoreIcon(dl, i, ImVec2((tm.x + tx.x) * 0.5f, (tm.y + tx.y) * 0.5f));
        Text(dl, fBold, P(19), ImVec2(x + P(74), y + P(27)), IM_COL32(255, 255, 255, 255), s.name);
        ClipText(dl, fReg, P(12), ImVec2(x + P(16), y + P(74)), Col(kMuted), s.tagline, mx.x - P(10));
        Text(dl, fBold, P(12.5f), ImVec2(x + P(16), y + cardH - P(28)), IM_COL32(210, 225, 250, 255), "Open store  >");
        if (clicked) { app.addCursor = i; ActivateContent(app); }
    }
}

// Draws `tex` filling the rect (center-cropped to the rect's aspect).
void DrawImageCover(ImDrawList* dl, ID3D11ShaderResourceView* tex, float imgAspect,
                    ImVec2 mn, ImVec2 mx, float rounding) {
    float ra = (mx.x - mn.x) / std::max(mx.y - mn.y, 1.0f);
    ImVec2 uv0(0, 0), uv1(1, 1);
    if (imgAspect > ra) { float f = ra / imgAspect; uv0.x = (1.0f - f) * 0.5f; uv1.x = 1.0f - uv0.x; }
    else if (imgAspect > 0) { float f = imgAspect / ra; uv0.y = (1.0f - f) * 0.5f; uv1.y = 1.0f - uv0.y; }
    dl->AddImageRounded((ImTextureID)tex, mn, mx, uv0, uv1, IM_COL32(255, 255, 255, 255), rounding);
}

void DrawUnofficial(AppState& app, ImDrawList* dl, ImVec2 c0, float cw, float ch, float t) {
    Text(dl, fBold, P(16), c0, IM_COL32(255, 255, 255, 255), "Unofficial websites");
    Text(dl, fReg, P(12), ImVec2(c0.x, c0.y + P(22)), Col(kMuted), "Your own cards from unofficial.json - select one to open it.");
    int n = (int)app.unofficialCards.size();
    float listY = c0.y + P(48);
    const float rowH = P(54);
    int visible = std::max(1, (int)((ch - P(48) - P(34)) / rowH));
    if (n > 0) {
        if (app.addCursor < app.addTop) app.addTop = app.addCursor;
        if (app.addCursor >= app.addTop + visible) app.addTop = app.addCursor - visible + 1;
        app.addTop = std::clamp(app.addTop, 0, std::max(0, n - 1));
    }
    if (n == 0)
        Text(dl, fReg, P(14), ImVec2(c0.x, listY + P(10)), Col(kMuted), "No cards yet - add entries to unofficial.json (see the path below).");
    for (int i = app.addTop; i < std::min(n, app.addTop + visible); ++i) {
        const LinkCard& c = app.unofficialCards[i];
        float y = listY + (i - app.addTop) * rowH;
        ImVec2 mn(c0.x, y), mx(c0.x + cw, y + rowH - P(6));
        bool focused = app.addZone == 1 && app.addCursor == i;
        dl->AddRectFilled(mn, mx, focused ? IM_COL32(34, 50, 84, 255) : IM_COL32(22, 32, 56, 200), P(12));
        bool clicked = HubItem(app, dl, 1000 + i, mn, mx, focused, t, P(12));
        std::string mono;
        for (size_t k = 0; k < c.name.size() && mono.size() < 2; ++k)
            if ((k == 0 || c.name[k - 1] == ' ' || c.name[k - 1] == '.') && std::isalpha((unsigned char)c.name[k]))
                mono += (char)std::toupper((unsigned char)c.name[k]);
        if (mono.empty()) mono = "?";
        ImVec2 tm(mn.x + P(8), (mn.y + mx.y) * 0.5f - P(18)), tx(tm.x + P(36), tm.y + P(36));
        float iasp = 1.0f;
        ID3D11ShaderResourceView* itex = IconCache::Get(c.icon, &iasp);
        if (itex) {
            DrawImageCover(dl, itex, iasp, tm, tx, P(9));
        } else {
            dl->AddRectFilled(tm, tx, CardColor(c), P(9));
            TextCenter(dl, fBold, P(14), ImVec2((tm.x + tx.x) * 0.5f, (tm.y + tx.y) * 0.5f), IM_COL32(255, 255, 255, 255), mono.c_str());
        }
        ClipText(dl, fBold, P(14.5f), ImVec2(mn.x + P(54), mn.y + P(6)), IM_COL32(245, 248, 255, 255), c.name, mx.x - P(170));
        ClipText(dl, fReg, P(11.5f), ImVec2(mn.x + P(54), mn.y + P(27)), Col(kMuted), c.note, mx.x - P(170));
        std::string host = HostOf(c.url);
        Text(dl, fReg, P(12), ImVec2(mx.x - P(14) - TextW(fReg, P(12), host.c_str()), mn.y + P(16)), Col(kCyan, 0.85f), host.c_str());
        if (clicked) { app.addCursor = i; ActivateContent(app); }
    }
    std::string foot = "Edit cards in:  " + CardsFilePath("unofficial.json");
    Text(dl, fReg, P(11.5f), ImVec2(c0.x, c0.y + ch - P(18)), Col(kMuted, 0.75f), FitPath(dl, foot, cw).c_str());
}

void DrawPcsForm(AppState& app, ImDrawList* dl, ImVec2 c0, float cw) {
    Text(dl, fBold, P(17), c0, IM_COL32(255, 255, 255, 255), "Add a game to PCS");
    Text(dl, fReg, P(12.5f), ImVec2(c0.x, c0.y + P(24)), Col(kMuted),
         "Give it a name and a link (store page works best). It is saved into pcs.json and shows up as a card.");
    Text(dl, fBold, P(13), ImVec2(c0.x, c0.y + P(64)), Col(kMuted), "GAME NAME");
    ImGui::SetCursorScreenPos(ImVec2(c0.x, c0.y + P(84)));
    ImGui::SetNextItemWidth(cw);
    ImGui::InputTextWithHint("##pcsname", "e.g. Grand Theft Auto VI", app.pcsName, sizeof(app.pcsName));
    Text(dl, fBold, P(13), ImVec2(c0.x, c0.y + P(128)), Col(kMuted), "LINK");
    ImGui::SetCursorScreenPos(ImVec2(c0.x, c0.y + P(148)));
    ImGui::SetNextItemWidth(cw);
    ImGui::InputTextWithHint("##pcsurl", "https://store.steampowered.com/app/...", app.pcsUrl, sizeof(app.pcsUrl));
    Text(dl, fBold, P(13), ImVec2(c0.x, c0.y + P(192)), Col(kMuted), "ICON IMAGE URL (OPTIONAL)");
    ImGui::SetCursorScreenPos(ImVec2(c0.x, c0.y + P(212)));
    ImGui::SetNextItemWidth(cw);
    ImGui::InputTextWithHint("##pcsicon", "https://.../header.jpg", app.pcsIcon, sizeof(app.pcsIcon));

    struct B { const char* label; bool primary; int id; };
    B btns[2] = { { "Save to PCS", true, 2101 }, { "Cancel", false, 2102 } };
    float bw[2] = { P(170), P(120) };
    float bx = c0.x;
    float by = c0.y + P(260);
    for (int i = 0; i < 2; ++i) {
        ImVec2 mn(bx, by), mx(bx + bw[i], by + P(40));
        ImGui::SetCursorScreenPos(mn);
        ImGui::PushID(btns[i].id);
        bool clicked = ImGui::InvisibleButton("##pf", ImVec2(bw[i], P(40)));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(mn, mx, btns[i].primary ? IM_COL32(235, 242, 255, 255)
                                                  : (hov ? IM_COL32(52, 74, 118, 255) : IM_COL32(32, 46, 78, 230)), P(10));
        TextCenter(dl, fBold, P(14.5f), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f),
                   btns[i].primary ? IM_COL32(8, 14, 30, 255) : IM_COL32(235, 242, 255, 255), btns[i].label);
        if (clicked) {
            if (btns[i].primary) SavePcsForm(app);
            else { app.pcsFormOpen = false; Audio::Play(Sfx::Close); }
        }
        bx += bw[i] + P(12);
    }
    {
        const char* tb[3] = { "Type name", "Type link", "Type icon" };
        float tbw = (cw - P(16)) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            ImVec2 bmn(c0.x + i * (tbw + P(8)), by + P(50)), bmx(bmn.x + tbw, by + P(80));
            ImGui::SetCursorScreenPos(bmn);
            ImGui::PushID(2201 + i);
            bool bc = ImGui::InvisibleButton("##type", ImVec2(tbw, P(30)));
            ImGui::PopID();
            bool bhov = ImGui::IsItemHovered();
            dl->AddRectFilled(bmn, bmx, bhov ? IM_COL32(52, 74, 118, 255) : IM_COL32(32, 46, 78, 230), P(9));
            TextCenter(dl, fBold, P(12.5f), ImVec2((bmn.x + bmx.x) * 0.5f, (bmn.y + bmx.y) * 0.5f), IM_COL32(235, 242, 255, 255), tb[i]);
            if (bc) OpenOsk(app, 3 + i);
        }
    }
    Text(dl, fReg, P(12), ImVec2(c0.x, by + P(92)), Col(kMuted), "Controller: Confirm = save, Back = cancel.");
}

void DrawPcs(AppState& app, ImDrawList* dl, ImVec2 c0, float cw, float ch, float t) {
    if (app.pcsFormOpen) { DrawPcsForm(app, dl, c0, cw); return; }
    Text(dl, fBold, P(16), c0, IM_COL32(255, 255, 255, 255), "PCS - popular games");
    Text(dl, fReg, P(12), ImVec2(c0.x, c0.y + P(22)), Col(kMuted), "PC Station picks. Select a game - multi-source games ask where to open (built-in browser).");
    int total = (int)app.pcsCards.size() + 1;
    const int cols = 2;
    float gap = P(12);
    float cardW = (cw - gap) / cols;
    float cardH = P(62);
    int visRows = std::max(1, (int)((ch - P(50) - P(26)) / (cardH + gap)));
    int curRow = app.addCursor / cols;
    int topRow = app.addTop / cols;
    if (curRow < topRow) topRow = curRow;
    if (curRow >= topRow + visRows) topRow = curRow - visRows + 1;
    app.addTop = topRow * cols;
    float y0 = c0.y + P(50);
    for (int i = app.addTop; i < std::min(total, app.addTop + visRows * cols); ++i) {
        int vis = i - app.addTop;
        float x = c0.x + (vis % cols) * (cardW + gap);
        float y = y0 + (vis / cols) * (cardH + gap);
        ImVec2 mn(x, y), mx(x + cardW, y + cardH);
        bool focused = app.addZone == 1 && app.addCursor == i;
        bool isAdd = (i == (int)app.pcsCards.size());
        if (isAdd) {
            dl->AddRect(mn, mx, Col(kMuted, focused ? 0.95f : 0.5f), P(12), 0, P(1.6f));
            bool clicked = HubItem(app, dl, 1000 + i, mn, mx, focused, t, P(12));
            TextCenter(dl, fBold, P(15), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f - P(8)), IM_COL32(235, 242, 255, 255), "+  Add New Game");
            TextCenter(dl, fReg, P(11.5f), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f + P(13)), Col(kMuted), "name + link, saved to pcs.json");
            if (clicked) { app.addCursor = i; ActivateContent(app); }
        } else {
            const LinkCard& c = app.pcsCards[i];
            dl->AddRectFilled(mn, mx, focused ? IM_COL32(34, 50, 84, 255) : IM_COL32(22, 32, 56, 200), P(12));
            bool clicked = HubItem(app, dl, 1000 + i, mn, mx, focused, t, P(12));
            GameEntry ge; ge.name = c.name; ge.exePath = c.url;
            float iasp = 1.0f;
            ID3D11ShaderResourceView* itex = IconCache::Get(c.icon, &iasp);
            if (itex) DrawImageCover(dl, itex, iasp, ImVec2(mn.x + P(7), mn.y + P(7)), ImVec2(mn.x + P(55), mn.y + P(55)), P(9));
            else DrawGameArt(dl, ge, ImVec2(mn.x + P(7), mn.y + P(7)), ImVec2(mn.x + P(55), mn.y + P(55)), P(9), 1.0f);
            ClipText(dl, fBold, P(14), ImVec2(mn.x + P(66), mn.y + P(10)), IM_COL32(245, 248, 255, 255), c.name, mx.x - P(8));
            std::string sub = c.note.empty() ? HostOf(c.url) : c.note;
            if (c.links.size() > 1) {
                sub = "Open on: ";
                for (size_t k = 0; k < c.links.size(); ++k) { if (k) sub += "  -  "; sub += c.links[k].first; }
            }
            ClipText(dl, fReg, P(11.5f), ImVec2(mn.x + P(66), mn.y + P(33)), Col(kMuted), sub, mx.x - P(8));
            if (clicked) { app.addCursor = i; ActivateContent(app); }
        }
    }
    std::string foot = "PCS list lives in:  " + CardsFilePath("pcs.json");
    Text(dl, fReg, P(11.5f), ImVec2(c0.x, c0.y + ch - P(18)), Col(kMuted, 0.75f), FitPath(dl, foot, cw).c_str());
}

void DrawPcsPick(AppState& app, ImDrawList* dl, ImVec2 wpos, ImVec2 wsz, float t, float e) {
    if (app.pcsPickCard < 0 || app.pcsPickCard >= (int)app.pcsCards.size()) return;
    const LinkCard& c = app.pcsCards[app.pcsPickCard];
    dl->AddRectFilled(wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y), IM_COL32(2, 4, 10, (int)(165 * e)), P(22));
    float w = std::min(P(560), wsz.x - P(80));
    float h = P(128) + (float)c.links.size() * P(68);
    ImVec2 mn(wpos.x + (wsz.x - w) * 0.5f, wpos.y + (wsz.y - h) * 0.5f);
    ImVec2 mx(mn.x + w, mn.y + h);
    dl->AddRectFilled(mn, mx, IM_COL32(10, 15, 28, 255), P(18));
    dl->AddRect(mn, mx, Col(kCyan, 0.6f), P(18), 0, 1.5f);
    ClipText(dl, fBold, P(19), ImVec2(mn.x + P(24), mn.y + P(20)), IM_COL32(255, 255, 255, 255), c.name, mx.x - P(20));
    Text(dl, fReg, P(12.5f), ImVec2(mn.x + P(24), mn.y + P(50)), Col(kMuted), "Pick a source - it opens in the built-in browser (Brave AdBlock ON).");
    float oy = mn.y + P(84);
    for (size_t i = 0; i < c.links.size(); ++i) {
        ImVec2 omn(mn.x + P(20), oy), omx(mx.x - P(20), oy + P(58));
        bool sel = app.pcsPickCursor == (int)i;
        dl->AddRectFilled(omn, omx, sel ? IM_COL32(36, 54, 92, 255) : IM_COL32(22, 32, 56, 220), P(12));
        ImGui::SetCursorScreenPos(omn);
        ImGui::PushID(2400 + (int)i);
        bool clicked = ImGui::InvisibleButton("##pick", ImVec2(omx.x - omn.x, omx.y - omn.y));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hov && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f)) app.pcsPickCursor = (int)i;
        if (sel) {
            float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
            dl->AddRect(ImVec2(omn.x - P(3), omn.y - P(3)), ImVec2(omx.x + P(3), omx.y + P(3)), Col(kCyan, pulse), P(15), 0, P(2.2f));
        }
        // the source's logo (site favicon) next to its name; a letter
        // tile stands in until the logo has downloaded.
        ImVec2 imn(omn.x + P(12), omn.y + P(12)), imx(imn.x + P(34), imn.y + P(34));
        dl->AddRectFilled(imn, imx, IM_COL32(255, 255, 255, 22), P(8));
        std::string fav = "https://www.google.com/s2/favicons?domain=" + HostOf(c.links[i].second) + "&sz=128";
        float fAsp = 1.0f;
        ID3D11ShaderResourceView* ftex = IconCache::Get(fav, &fAsp);
        if (ftex) DrawImageCover(dl, ftex, fAsp, imn, imx, P(8));
        else {
            std::string initial = c.links[i].first.empty() ? "?" : c.links[i].first.substr(0, 1);
            TextCenter(dl, fBold, P(16), ImVec2((imn.x + imx.x) * 0.5f, (imn.y + imx.y) * 0.5f), IM_COL32(255, 255, 255, 220), initial.c_str());
        }
        Text(dl, fBold, P(16), ImVec2(omn.x + P(58), omn.y + P(10)), IM_COL32(255, 255, 255, 255), c.links[i].first.c_str());
        Text(dl, fReg, P(12), ImVec2(omn.x + P(58), omn.y + P(35)), Col(kMuted), HostOf(c.links[i].second).c_str());
        if (clicked) {
            std::string url = c.links[i].second;
            std::string label = c.name + " (" + c.links[i].first + ")";
            app.pcsPickOpen = false;
            app.addOpen = false;
            OpenLinkInBrowser(app, url, label);
            return;
        }
        oy += P(58) + P(10);
    }
    TextCenter(dl, fReg, P(11.5f), ImVec2((mn.x + mx.x) * 0.5f, mx.y - P(22)), Col(kMuted, 0.8f), "Confirm to open - Back to cancel");
}

void DrawLinkAsk(AppState& app, ImDrawList* dl, ImVec2 wpos, ImVec2 wsz, float t, float e) {
    dl->AddRectFilled(wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y), IM_COL32(2, 4, 10, (int)(165 * e)), P(22));
    float w = std::min(P(560), wsz.x - P(80));
    float h = P(336);
    ImVec2 mn(wpos.x + (wsz.x - w) * 0.5f, wpos.y + (wsz.y - h) * 0.5f);
    ImVec2 mx(mn.x + w, mn.y + h);
    dl->AddRectFilled(mn, mx, IM_COL32(10, 15, 28, 255), P(18));
    dl->AddRect(mn, mx, Col(kCyan, 0.6f), P(18), 0, 1.5f);
    std::string title = "Open " + app.linkAskLabel + "?";
    ClipText(dl, fBold, P(19), ImVec2(mn.x + P(24), mn.y + P(20)), IM_COL32(255, 255, 255, 255), title, mx.x - P(20));
    Text(dl, fReg, P(12.5f), ImVec2(mn.x + P(24), mn.y + P(50)), Col(kMuted), HostOf(app.linkAskUrl).c_str());

    struct Opt { const char* title; const char* sub; const char* chip; bool rec; };
    Opt opts[3] = {
        { "Built-in Browser", "Inside PC Station - with Brave AdBlock", "RECOMMENDED", true },
        { "Chrome",           "Separate Chrome window - no ad blocking", "", false },
        { "Download",         "Save the file with the built-in downloader (aria2)", "", false },
    };
    float oy = mn.y + P(84);
    for (int i = 0; i < 3; ++i) {
        ImVec2 omn(mn.x + P(20), oy), omx(mx.x - P(20), oy + P(58));
        bool sel = app.linkAskCursor == i;
        dl->AddRectFilled(omn, omx, sel ? IM_COL32(36, 54, 92, 255) : IM_COL32(22, 32, 56, 220), P(12));
        ImGui::SetCursorScreenPos(omn);
        ImGui::PushID(2200 + i);
        bool clicked = ImGui::InvisibleButton("##ask", ImVec2(omx.x - omn.x, omx.y - omn.y));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hov && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f)) app.linkAskCursor = i;
        if (sel) {
            float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
            dl->AddRect(ImVec2(omn.x - P(3), omn.y - P(3)), ImVec2(omx.x + P(3), omx.y + P(3)), Col(kCyan, pulse), P(15), 0, P(2.2f));
        }
        Text(dl, fBold, P(15.5f), ImVec2(omn.x + P(16), omn.y + P(9)), IM_COL32(255, 255, 255, 255), opts[i].title);
        Text(dl, fReg, P(12), ImVec2(omn.x + P(16), omn.y + P(33)), Col(kMuted), opts[i].sub);
        if (opts[i].rec) {
            float cw2 = TextW(fBold, P(10.5f), opts[i].chip) + P(14);
            dl->AddRectFilled(ImVec2(omx.x - P(14) - cw2, omn.y + P(17)), ImVec2(omx.x - P(14), omn.y + P(41)), Col(kGreen), P(6));
            TextCenter(dl, fBold, P(10.5f), ImVec2(omx.x - P(14) - cw2 * 0.5f, omn.y + P(29)), IM_COL32(255, 255, 255, 255), opts[i].chip);
        }
        if (clicked) { app.linkAskCursor = i; ChooseLink(app); return; }
        oy += P(58) + P(10);
    }
    TextCenter(dl, fReg, P(11.5f), ImVec2((mn.x + mx.x) * 0.5f, mx.y - P(22)), Col(kMuted, 0.8f), "Confirm to open - Back to cancel");
}

} // namespace

void DrawAddModal(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t) {
    app.addT = Damp(app.addT, app.addOpen ? 1.0f : 0.0f, dt, 14.0f);
    if (app.addT < 0.01f && !app.addOpen) { app.addT = 0.0f; return; }
    float e = EaseOutCubic(app.addT);

    float w = std::min(P(1040), ws.x - P(48));
    float h = std::min(P(628), ws.y - P(48));
    float scale = Lerp(0.94f, 1.0f, e);
    ImVec2 size(w * scale, h * scale);
    ImVec2 pos(wp.x + (ws.x - size.x) * 0.5f, wp.y + (ws.y - size.y) * 0.5f + (1.0f - e) * P(16));

    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##AddDim", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::GetWindowDrawList()->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(2, 4, 10, (int)(175 * e)));
    ImGui::InvisibleButton("##blockdim", ws);
    ImGui::End();
    ImGui::PopStyleVar();

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(P(26), P(22)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, P(22));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.045f, 0.065f, 0.115f, 0.98f));
    ImGui::Begin("##AddGame", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wpos = ImGui::GetWindowPos();
    ImVec2 wsz = ImGui::GetWindowSize();
    dl->AddRect(wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y), Col(kBlueHover, 0.55f * e), P(22), 0, 1.5f);
    dl->AddRectFilled(ImVec2(wpos.x + P(26), wpos.y), ImVec2(wpos.x + P(26) + P(70) * e, wpos.y + P(4)), Col(kCyan, e), P(2));

    Text(dl, fBold, P(26), ImVec2(wpos.x + P(26), wpos.y + P(18)), IM_COL32(255, 255, 255, 255), "Add Game");
    Text(dl, fReg, P(13.5f), ImVec2(wpos.x + P(26), wpos.y + P(52)), Col(kMuted),
         "Local games, official stores, your websites and PCS picks - all in one place.");

    // ---- tab column ----
    float tabX = wpos.x + P(26);
    float tabW = P(196);
    float tabY = wpos.y + P(96);
    float tabH = P(62);
    for (int i = 0; i < 4; ++i) {
        float y = tabY + i * (tabH + P(10));
        ImVec2 mn(tabX, y), mx(tabX + tabW, y + tabH);
        bool sel = app.addTab == i;
        ImGui::SetCursorScreenPos(mn);
        ImGui::PushID(500 + i);
        bool clicked = ImGui::InvisibleButton("##tab", ImVec2(tabW, tabH));
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        dl->AddRectFilled(mn, mx, sel ? IM_COL32(38, 56, 92, 255) : (hov ? IM_COL32(28, 42, 72, 220) : IM_COL32(20, 29, 50, 170)), P(13));
        if (sel) dl->AddRectFilled(ImVec2(mn.x, mn.y + P(12)), ImVec2(mn.x + P(4), mx.y - P(12)), Col(kCyan), P(2));
        if (app.addZone == 0 && sel) {
            float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
            dl->AddRect(ImVec2(mn.x - P(3), mn.y - P(3)), ImVec2(mx.x + P(3), mx.y + P(3)), Col(kCyan, pulse), P(16), 0, P(2.2f));
        }
        DrawTabIcon(dl, i, ImVec2(tabX + P(28), (mn.y + mx.y) * 0.5f), sel ? IM_COL32(255, 255, 255, 255) : Col(kMuted));
        Text(dl, fBold, P(16), ImVec2(tabX + P(52), mn.y + P(12)), sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(205, 216, 235, 255), kTabNames[i]);
        Text(dl, fReg, P(11.5f), ImVec2(tabX + P(52), mn.y + P(36)), Col(kMuted), kTabSubs[i]);
        if (clicked) {
            app.addTab = i;
            app.addCursor = 0;
            app.addTop = 0;
            app.addZone = 1;
            app.pcsFormOpen = false;
            Audio::Play(Sfx::Select);
        }
    }
    Text(dl, fReg, P(11.5f), ImVec2(tabX, wpos.y + wsz.y - P(38)), Col(kMuted, 0.75f), "Left / Right: tabs <-> content");
    Text(dl, fReg, P(11.5f), ImVec2(tabX, wpos.y + wsz.y - P(20)), Col(kMuted, 0.75f), "Back: close");

    // ---- content ----
    ImVec2 c0(tabX + tabW + P(24), tabY);
    float cw = (wpos.x + wsz.x - P(26)) - c0.x;
    float ch = (wpos.y + wsz.y - P(22)) - c0.y;
    dl->AddLine(ImVec2(c0.x - P(12), c0.y), ImVec2(c0.x - P(12), c0.y + ch), Col(kMuted, 0.18f), 1.0f);
    if (app.addTab == 0) DrawLocal(app, dl, c0, cw, ch, t);
    else if (app.addTab == 1) DrawOfficial(app, dl, c0, cw, ch, t);
    else if (app.addTab == 2) DrawUnofficial(app, dl, c0, cw, ch, t);
    else DrawPcs(app, dl, c0, cw, ch, t);

    if (app.linkAskOpen) DrawLinkAsk(app, dl, wpos, wsz, t, e);
    if (app.pcsPickOpen) DrawPcsPick(app, dl, wpos, wsz, t, e);

    app.wantsTextInput = ImGui::GetIO().WantTextInput;
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

} // namespace ui
