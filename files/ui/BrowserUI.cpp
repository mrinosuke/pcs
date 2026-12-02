#include "UIInternal.h"
#include "../Browser.h"
#include "../Downloader.h"
#include <cctype>
#include <algorithm>
#include <fstream>
#include <cstdio>

// The embedded-browser layer: a slim in-app bar on top (Back / Home / Reload /
// Close + controller hints) and FULL controller control of the web page below:
//
//   Left stick    move the mouse cursor (the real system cursor, so hover,
//                 clicks and the YouTube player all behave exactly like a mouse)
//   A / Cross     click at the cursor
//   Right stick   scroll the page
//   D-pad         scroll (up/down) and nudge the cursor (left/right)
//   B / Circle    back (page history)
//   X / Square    play / pause            (YouTube "k" shortcut)
//   Y / Triangle  search box              (YouTube "/" shortcut)
//   L1 / R1       -10 s / +10 s           (YouTube "j" / "l" shortcuts)
//   Start         close the browser, back to the home screen
//
// Keyboard input is NOT intercepted (except F1/M = close and F11 fullscreen):
// when the page has focus, typing, Enter and Esc belong to YouTube itself.

namespace ui {
namespace {

constexpr float kStripH = 46.0f;   // main bar row, in design px (scaled by P())
constexpr float kTabsH = 36.0f;    // tab strip row under the main bar

void MouseClickAt(HWND hwnd, float cx, float cy) {
    POINT pt = { (LONG)cx, (LONG)cy };
    ::ClientToScreen(hwnd, &pt);
    ::SetCursorPos(pt.x, pt.y);
    INPUT in[2] = {};
    in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    ::SendInput(2, in, sizeof(INPUT));
}

void MouseWheelAt(HWND hwnd, float cx, float cy, int delta) {
    POINT pt = { (LONG)cx, (LONG)cy };
    ::ClientToScreen(hwnd, &pt);
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)delta;
    in.mi.dx = pt.x;
    in.mi.dy = pt.y;
    ::SendInput(1, &in, sizeof(INPUT));
}

std::string UrlEncodeQuery(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else if (c == ' ') out += '+';
        else { char b[4]; std::snprintf(b, sizeof(b), "%%%02X", c); out += b; }
    }
    return out;
}

float Dead(float v, float dz = 0.16f) {
    float a = std::fabs(v);
    return a < dz ? 0.0f : (v > 0 ? 1.0f : -1.0f) * (a - dz) / (1.0f - dz);
}

bool BarButton(ImDrawList* dl, float x, float y, float h, const char* label, bool allowMouse, int id, float alpha) {
    float w = TextW(fBold, P(14), label) + P(26);
    ImVec2 mn(x, y), mx(x + w, y + h);
    bool clicked = false, hov = false;
    if (allowMouse) {
        ImGui::SetCursorScreenPos(mn);
        ImGui::PushID(id);
        clicked = ImGui::InvisibleButton("##bb", ImVec2(w, h));
        hov = ImGui::IsItemHovered();
        ImGui::PopID();
    }
    dl->AddRectFilled(mn, mx, IM_COL32(255, 255, 255, (int)((hov ? 34 : 16) * alpha)), h * 0.5f);
    dl->AddRect(mn, mx, IM_COL32(160, 190, 240, (int)(60 * alpha)), h * 0.5f, 0, 1.0f);
    TextCenter(dl, fBold, P(14), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f), IM_COL32(235, 242, 255, (int)(255 * alpha)), label);
    return clicked;
}

} // namespace

void OpenLinkInBrowser(AppState& app, const std::string& url, const std::string& label) {
    app.browserFallbackUrl = url;
    if (Browser::ChromeBackend()) {
        if (Browser::OpenChrome(url)) {
            PushToast(app, "Opened in Chrome - " + label, 1);
            Audio::Play(Sfx::Open);
            return;
        }
        PushToast(app, "Chrome not found - using the built-in browser", 2);
    }
    if (Browser::LoaderPresent() && Browser::Open(app.hwnd, url, ConfigDir() + "\\WebView2")) {
        app.browserOpen = true;
        app.browserCursorX = -1.0f;
        app.browserCursorY = -1.0f;
        Audio::Play(Sfx::Open);
        PushToast(app, "Opening " + label + " inside PC Station", 1);
    } else {
        OpenLinkExternal(app, url, label);
    }
}

void CloseBrowser(AppState& app) {
    Browser::Close();
    app.browserOpen = false;
    ::SetFocus(app.hwnd);
    Audio::Play(Sfx::Close);
}

void HandleBrowserNav(AppState& app, const NavSignals& nav, float dt) {
    // Runtime missing etc. -> fall back to the Chrome window so YouTube still opens.
    if (Browser::Failed()) {
        Browser::ClearFailed();
        Browser::Close();
        app.browserOpen = false;
        PushToast(app, "In-app browser unavailable - opening in Chrome instead", 0);
        if (!app.browserFallbackUrl.empty() &&
            app.browserFallbackUrl.find("youtube.com") == std::string::npos)
            OpenLinkExternal(app, app.browserFallbackUrl, "page");
        else
            OpenYouTube(app, false);
        return;
    }

    // Last tab closed inside the browser -> leave browser mode.
    if (!Browser::IsOpen()) { app.browserOpen = false; return; }

    // Files a page started downloading were handed to the Downloads panel.
    {
        std::string dlName;
        int dlKind = 0;
        while (Browser::ConsumeDownloadEvent(dlName, dlKind)) {
            switch (dlKind) {
                case 0: PushToast(app, "Downloading " + dlName + " - progress in Downloads", 1); break;
                case 1: PushToast(app, "Download queued: " + dlName + " - engine starting", 1); break;
                case 2: PushToast(app, "Browser is downloading " + dlName, 1); break;
                case 3: PushToast(app, "Download saved: " + dlName, 1); break;
                default: PushToast(app, "Download failed: " + dlName, 2); break;
            }
        }
    }

    ImGuiIO& io = ImGui::GetIO();
    const float strip = P(kStripH + kTabsH);
    const float maxX = std::max(io.DisplaySize.x - 4.0f, 4.0f);
    const float maxY = std::max(io.DisplaySize.y - 4.0f, strip + 4.0f);
    if (app.browserCursorX < 0.0f) { app.browserCursorX = io.DisplaySize.x * 0.5f; app.browserCursorY = io.DisplaySize.y * 0.5f; }

    // ---- close: Start (pad) or Settings key (F1 / M) ----
    if (app.input.PadPressed(PB_SETTINGS) || nav.settings) { CloseBrowser(app); return; }

    // ---- page buttons (gamepad only; keyboard belongs to the page) ----
    if (app.input.PadPressed(PB_BACK)) {
        if (app.bmOpen) { app.bmOpen = false; Audio::Play(Sfx::Close); }
        else if (app.histOpen) { app.histOpen = false; Audio::Play(Sfx::Close); }
        else Browser::GoBack();
    }
    if (app.input.PadPressed(PB_ADD)) Browser::SendChar('k');        // play / pause
    if (app.input.PadPressed(PB_OPTIONS)) Browser::SendChar('/');    // search
    // L1/R1: switch tabs when there are several and we're not on YouTube;
    // on YouTube they keep their -10s/+10s seek job.
    bool multiTab = Browser::TabCount() > 1;
    bool onYt = Browser::CurrentUrl().find("youtube.com") != std::string::npos;
    if (app.input.PadPressed(PB_L1)) {
        if (multiTab && !onYt) { Browser::SwitchTab((Browser::ActiveTab() + Browser::TabCount() - 1) % Browser::TabCount()); Audio::Play(Sfx::Move); }
        else Browser::SendChar('j');
    }
    if (app.input.PadPressed(PB_R1)) {
        if (multiTab && !onYt) { Browser::SwitchTab((Browser::ActiveTab() + 1) % Browser::TabCount()); Audio::Play(Sfx::Move); }
        else Browser::SendChar('l');
    }
    if (app.input.PadPressed(PB_CONFIRM)) {
        MouseClickAt(app.hwnd, app.browserCursorX, app.browserCursorY);
        Audio::Play(Sfx::Select, 0.7f);
    }

    // ---- sticks: left = cursor, right = scroll ----
    StickState st = app.input.Sticks();
    float mx = Dead(st.lx), my = Dead(st.ly);
    if (mx != 0.0f || my != 0.0f) {
        float speed = P(1150.0f) * (app.settings.stickSens / 100.0f);
        app.browserCursorX = std::clamp(app.browserCursorX + mx * speed * dt, 2.0f, maxX);
        app.browserCursorY = std::clamp(app.browserCursorY + my * speed * dt, strip + 2.0f, maxY);
        POINT pt = { (LONG)app.browserCursorX, (LONG)app.browserCursorY };
        ::ClientToScreen(app.hwnd, &pt);
        ::SetCursorPos(pt.x, pt.y);
    }
    float sy = Dead(st.ry);
    if (sy != 0.0f) {
        app.browserWheelAcc += -sy * dt * 1400.0f * (app.settings.scrollSens / 100.0f);
        int step = (int)app.browserWheelAcc;
        if (step != 0) {
            MouseWheelAt(app.hwnd, app.browserCursorX, app.browserCursorY, step);
            app.browserWheelAcc -= step;
        }
    }

    // ---- d-pad: scroll + cursor nudge ----
    if (nav.up)    MouseWheelAt(app.hwnd, app.browserCursorX, app.browserCursorY, (int)(260 * app.settings.scrollSens / 100.0f));
    if (nav.down)  MouseWheelAt(app.hwnd, app.browserCursorX, app.browserCursorY, -(int)(260 * app.settings.scrollSens / 100.0f));
    if (nav.left)  app.browserCursorX = std::clamp(app.browserCursorX - P(70), 2.0f, maxX);
    if (nav.right) app.browserCursorX = std::clamp(app.browserCursorX + P(70), 2.0f, maxX);
    if ((nav.left || nav.right) && app.input.LastSource() == InputSource::Gamepad) {
        POINT pt = { (LONG)app.browserCursorX, (LONG)app.browserCursorY };
        ::ClientToScreen(app.hwnd, &pt);
        ::SetCursorPos(pt.x, pt.y);
    }

    // Keep the web view sized to the area under the bar, every frame (cheap:
    // Browser::SetBounds only touches COM when the rect actually changed).
    Browser::SetBounds(0, (int)strip, (int)io.DisplaySize.x, (int)io.DisplaySize.y - (int)strip);
}

std::string HomepageUrl(const AppState& app) {
    switch (std::clamp(app.settings.browserHome, 0, 2)) {
        case 1:  return "https://www.youtube.com";
        case 2:  return "https://duckduckgo.com";
        default: return "https://www.google.com";
    }
}

bool IsBookmarked(const AppState& app, const std::string& url) {
    for (const LinkCard& b : app.bookmarks) if (b.url == url) return true;
    return false;
}

void ToggleBookmark(AppState& app) {
    std::string url = Browser::CurrentUrl();
    if (url.empty() || url == "about:blank") return;
    for (size_t i = 0; i < app.bookmarks.size(); ++i) {
        if (app.bookmarks[i].url == url) {
            app.bookmarks.erase(app.bookmarks.begin() + (long)i);
            SaveCards("bookmarks.json", app.bookmarks);
            PushToast(app, "Bookmark removed", 0);
            Audio::Play(Sfx::Close);
            return;
        }
    }
    std::string name = Browser::TabTitle(Browser::ActiveTab());
    if (name.empty()) {
        size_t p = url.find("://");
        name = (p == std::string::npos) ? url : url.substr(p + 3);
        name = name.substr(0, name.find('/'));
    }
    LinkCard c;
    c.name = name;
    c.url = url;
    app.bookmarks.push_back(c);
    SaveCards("bookmarks.json", app.bookmarks);
    PushToast(app, "Bookmarked: " + name, 1);
    Audio::Play(Sfx::Select);
}

void DrawBrowserBar(AppState& app, ImDrawList* dl, ImVec2 wp, ImVec2 ws, float dt, float t, bool allowMouse) {
    if (Browser::ConsumeOpenDownloadsRequest()) OpenDownloads(app);
    Browser::SetVisible(!(app.dlOpen || app.addOpen || app.setOpen || app.oskOpen));
    (void)dt; (void)t;
    if (!app.browserOpen) return;
    if (!app.bookmarksLoaded) { app.bookmarks = LoadCards("bookmarks.json"); app.bookmarksLoaded = true; }
    if (!app.histLoaded) { app.history = LoadCards("history.json"); app.histLoaded = true; }
    // Record visits into history (deduped, most recent first, capped) and
    // persist the open tabs so the next browser open restores the session.
    {
        static std::string lastHistUrl;
        std::string cur = Browser::CurrentUrl();
        if (!cur.empty() && cur != lastHistUrl && cur.rfind("http", 0) == 0) {
            lastHistUrl = cur;
            std::string title = Browser::TabTitle(Browser::ActiveTab());
            LinkCard hc;
            hc.name = title.empty() ? cur : title;
            hc.url = cur;
            app.history.erase(std::remove_if(app.history.begin(), app.history.end(),
                                             [&](const LinkCard& c) { return c.url == cur; }),
                              app.history.end());
            app.history.insert(app.history.begin(), hc);
            if (app.history.size() > 60) app.history.resize(60);
            SaveCards("history.json", app.history);
        }
        static float saveAcc = 0.0f;
        static std::string lastSaved;
        saveAcc += ImGui::GetIO().DeltaTime;
        if (saveAcc > 2.0f) {
            saveAcc = 0.0f;
            if (Browser::TabCount() > 0) {
                std::string ser = "A" + std::to_string(Browser::ActiveTab()) + "\n";
                for (int i = 0; i < Browser::TabCount(); ++i) {
                    std::string u = Browser::TabUrl(i);
                    if (!u.empty()) ser += u + "\n";
                }
                if (ser != lastSaved) {
                    lastSaved = ser;
                    std::ofstream f(ConfigDir() + "\\tabs.txt", std::ios::trunc);
                    if (f) f << ser;
                }
            }
        }
    }
    const float strip = P(kStripH);
    ImVec2 mn(wp.x, wp.y), mx(wp.x + ws.x, wp.y + strip);
    dl->AddRectFilled(mn, mx, IM_COL32(7, 10, 20, 248));
    dl->AddLine(ImVec2(mn.x, mx.y), ImVec2(mx.x, mx.y), Col(kRed, 0.55f), 1.5f);

    const float cy = wp.y + strip * 0.5f;
    const float bh = P(30);
    float x = wp.x + P(14);

    // Site mark + title (YouTube gets its play mark; other sites show the host)
    std::string curUrl = Browser::CurrentUrl();
    bool isYt = curUrl.find("youtube.com") != std::string::npos;
    std::string title = "Browser";
    if (isYt) title = "YouTube";
    else if (!curUrl.empty()) {
        size_t p = curUrl.find("://");
        std::string h = (p == std::string::npos) ? curUrl : curUrl.substr(p + 3);
        h = h.substr(0, h.find('/'));
        if (h.rfind("www.", 0) == 0) h = h.substr(4);
        if (!h.empty()) title = h;
    }
    if (isYt) {
        dl->AddCircleFilled(ImVec2(x + P(7), cy), P(7), Col(kRed), 20);
        float s = P(4.2f);
        ImVec2 c(x + P(7), cy);
        dl->AddTriangleFilled(ImVec2(c.x - s * 0.5f, c.y - s), ImVec2(c.x - s * 0.5f, c.y + s), ImVec2(c.x + s * 0.9f, c.y),
                              IM_COL32(255, 255, 255, 255));
    } else {
        dl->AddCircleFilled(ImVec2(x + P(7), cy), P(7), Col(kCyan), 20);
        dl->AddCircleFilled(ImVec2(x + P(7), cy), P(2.6f), IM_COL32(255, 255, 255, 255), 12);
    }
    x += P(22);
    Text(dl, fBold, P(17), ImVec2(x, cy - P(8.5f)), IM_COL32(255, 255, 255, 255), title.c_str());
    x += TextW(fBold, P(17), title.c_str()) + P(12);
    static char statusBuf[72];
    std::snprintf(statusBuf, sizeof(statusBuf), "%s",
                  !Browser::IsReady() ? "loading..."
                  : (Browser::AdBlockEnabled() ? "inside PC Station - Brave AdBlock ON"
                                                : "inside PC Station"));
    const char* status = statusBuf;
    Text(dl, fReg, P(13), ImVec2(x, cy - P(6.5f)), Col(kMuted, 0.9f), status);
    x += TextW(fReg, P(13), status) + P(18);

    if (BarButton(dl, x, cy - bh * 0.5f, bh, "<  Back", allowMouse, 701, 1.0f)) Browser::GoBack();
    x += TextW(fBold, P(14), "<  Back") + P(26) + P(8);
    if (BarButton(dl, x, cy - bh * 0.5f, bh, "Home", allowMouse, 702, 1.0f)) Browser::GoHome();
    x += TextW(fBold, P(14), "Home") + P(26) + P(8);
    if (BarButton(dl, x, cy - bh * 0.5f, bh, "Reload", allowMouse, 703, 1.0f)) Browser::Reload();
    x += TextW(fBold, P(14), "Reload") + P(26) + P(8);
    if (BarButton(dl, x, cy - bh * 0.5f, bh, "Fwd  >", allowMouse, 706, 1.0f)) Browser::GoForward();
    x += TextW(fBold, P(14), "Fwd  >") + P(26) + P(12);

    // right-cluster geometry (buttons drawn after the address bar)
    {
        static double s_lastPoll = 0.0;
        double now = ImGui::GetTime();
        if (now - s_lastPoll > 2.0) { Downloader::PollLight(); s_lastPoll = now; }
    }
    int dlCount = Downloader::ActiveCount();
    static char dlLabel[32];
    if (dlCount > 0) std::snprintf(dlLabel, sizeof(dlLabel), "Downloads (%d)", dlCount);
    else std::snprintf(dlLabel, sizeof(dlLabel), "Downloads");
    float dlW = TextW(fBold, P(14), dlLabel) + P(26);
    const char* hints = "Stick Mouse - A Click - B Back - Start Close";
    float hw = TextW(fReg, P(12.5f), hints);
    float closeW = TextW(fBold, P(14), "X  Close") + P(26);
    float closeX = wp.x + ws.x - P(14) - closeW;
    float dlX = closeX - P(10) - dlW;

    // ---- address bar: current URL; click it, type a URL or a search,
    // Enter navigates - like a real browser ----
    {
        float addrX = x;
        float addrW = std::max(P(90), (dlX - P(16) - hw) - P(10) - addrX);
        static char addrBuf[1024] = {};
        static bool addrEditing = false;
        if (!addrEditing) {
            std::string cur = Browser::CurrentUrl();
            std::snprintf(addrBuf, sizeof(addrBuf), "%s", cur.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(addrX, cy - P(15)));
        ImGui::PushItemWidth(addrW);
        ImGui::PushID(730);
        bool enter = ImGui::InputText("##addr", addrBuf, sizeof(addrBuf),
                                      ImGuiInputTextFlags_EnterReturnsTrue |
                                      (allowMouse ? 0 : ImGuiInputTextFlags_ReadOnly));
        addrEditing = ImGui::IsItemActive();
        ImGui::PopID();
        ImGui::PopItemWidth();
        if (enter) {
            std::string u = addrBuf;
            size_t b = u.find_first_not_of(" \t");
            size_t e2 = u.find_last_not_of(" \t");
            u = (b == std::string::npos) ? std::string() : u.substr(b, e2 - b + 1);
            if (!u.empty()) {
                if (u.rfind("http://", 0) != 0 && u.rfind("https://", 0) != 0 && u.rfind("about:", 0) != 0) {
                    if (u.find('.') != std::string::npos && u.find(' ') == std::string::npos) u = "https://" + u;
                    else u = "https://www.google.com/search?q=" + UrlEncodeQuery(u);
                }
                Browser::Navigate(u);
                Browser::Focus();
                addrEditing = false;
            }
        }
    }

    // right side: hints + Downloads + close
    Text(dl, fReg, P(12.5f), ImVec2(dlX - P(16) - hw, cy - P(6.5f)), Col(kMuted, 0.85f), hints);
    if (BarButton(dl, dlX, cy - bh * 0.5f, bh, dlLabel, allowMouse, 705, 1.0f)) { app.dlOpen = true; Audio::Play(Sfx::Open); }
    if (BarButton(dl, closeX, cy - bh * 0.5f, bh, "X  Close", allowMouse, 704, 1.0f)) CloseBrowser(app);

    // ---- tab strip: every tab lives here; links that open new windows
    // arrive as new tabs instead of escaping to another browser ----
    {
        float ty = wp.y + strip;
        float th = P(kTabsH);
        dl->AddRectFilled(ImVec2(wp.x, ty), ImVec2(wp.x + ws.x, ty + th), IM_COL32(5, 8, 16, 248));
        dl->AddLine(ImVec2(wp.x, ty + th), ImVec2(wp.x + ws.x, ty + th), Col(kCyan, 0.4f), 1.5f);
        int n = Browser::TabCount();
        int act = Browser::ActiveTab();
        float plusW = P(38);
        float avail = std::max(ws.x - P(20) - plusW - P(480), P(140));
        float tabW = n > 0 ? std::min(P(230), avail / (float)n) : P(230);
        float tx = wp.x + P(10);
        for (int i = 0; i < n; ++i) {
            ImVec2 tmn(tx, ty + P(4)), tmx(tx + tabW - P(6), ty + th - P(4));
            bool isAct = (i == act);
            dl->AddRectFilled(tmn, tmx, isAct ? IM_COL32(34, 48, 80, 255) : IM_COL32(255, 255, 255, 14), P(8));
            if (isAct) dl->AddRectFilled(ImVec2(tmn.x, tmn.y), ImVec2(tmx.x, tmn.y + P(2.5f)), Col(kCyan, 0.9f), P(1));
            std::string tt = Browser::TabTitle(i);
            if (tt.empty()) {
                std::string u = Browser::TabUrl(i);
                size_t p = u.find("://");
                std::string h = (p == std::string::npos) ? u : u.substr(p + 3);
                h = h.substr(0, h.find('/'));
                if (h.rfind("www.", 0) == 0) h = h.substr(4);
                tt = h.empty() ? "New Tab" : h;
            }
            bool yt = Browser::TabUrl(i).find("youtube.com") != std::string::npos;
            dl->AddCircleFilled(ImVec2(tmn.x + P(11), (tmn.y + tmx.y) * 0.5f), P(4.5f), yt ? Col(kRed) : Col(kCyan), 12);
            std::string disp = tt;
            float maxW = (tmx.x - P(26)) - (tmn.x + P(21));
            while (!disp.empty() && TextW(fReg, P(12.5f), disp.c_str()) > maxW) disp.pop_back();
            if (disp.size() < tt.size() && disp.size() > 2) disp.replace(disp.size() - 2, 2, "..");
            Text(dl, isAct ? fBold : fReg, P(12.5f), ImVec2(tmn.x + P(21), (tmn.y + tmx.y) * 0.5f - P(6)),
                 isAct ? IM_COL32(255, 255, 255, 255) : Col(kMuted), disp.c_str());
            TextCenter(dl, fBold, P(12), ImVec2(tmx.x - P(11), (tmn.y + tmx.y) * 0.5f), Col(kMuted), "x");
            if (allowMouse) {
                ImGui::SetCursorScreenPos(tmn);
                ImGui::PushID(720 + i * 2);
                bool bodyClick = ImGui::InvisibleButton("##tab", ImVec2(tmx.x - tmn.x - P(22), tmx.y - tmn.y));
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(tmx.x - P(22), tmn.y));
                ImGui::PushID(721 + i * 2);
                bool xClick = ImGui::InvisibleButton("##tabx", ImVec2(P(22), tmx.y - tmn.y));
                ImGui::PopID();
                if (xClick) {
                    Browser::CloseTab(i);
                    Audio::Play(Sfx::Close);
                    if (!Browser::IsOpen()) { app.browserOpen = false; ::SetFocus(app.hwnd); }
                    return;
                }
                if (bodyClick && !isAct) { Browser::SwitchTab(i); Audio::Play(Sfx::Move); }
            }
            tx += tabW;
        }
        // "+" new tab
        ImVec2 pmn(tx + P(2), ty + P(4)), pmx(tx + P(2) + P(30), ty + th - P(4));
        dl->AddRectFilled(pmn, pmx, IM_COL32(255, 255, 255, 14), P(8));
        TextCenter(dl, fBold, P(16), ImVec2((pmn.x + pmx.x) * 0.5f, (pmn.y + pmx.y) * 0.5f), IM_COL32(235, 242, 255, 255), "+");
        if (allowMouse) {
            ImGui::SetCursorScreenPos(pmn);
            ImGui::PushID(799);
            bool plusClick = ImGui::InvisibleButton("##newtab", ImVec2(pmx.x - pmn.x, pmx.y - pmn.y));
            ImGui::PopID();
            if (plusClick) { Browser::NewTab(HomepageUrl(app)); Audio::Play(Sfx::Open); }
        }
        // right cluster: page zoom + bookmarks
        float rx = wp.x + ws.x - P(14);
        float byy = ty + (th - P(26)) * 0.5f;
        auto clusterBtn = [&](const char* label, int id) -> bool {
            float w = TextW(fBold, P(14), label) + P(26);
            rx -= w;
            bool clicked = BarButton(dl, rx, byy, P(26), label, allowMouse, id, 1.0f);
            rx -= P(8);
            return clicked;
        };
        if (clusterBtn("Bookmarks", 740)) { app.bmOpen = !app.bmOpen; if (app.bmOpen) app.histOpen = false; Audio::Play(Sfx::Open); }
        if (clusterBtn("History", 745)) { app.histOpen = !app.histOpen; if (app.histOpen) app.bmOpen = false; Audio::Play(Sfx::Open); }
        if (clusterBtn("Keyboard", 746)) OpenOsk(app, 1);
        if (clusterBtn(IsBookmarked(app, Browser::CurrentUrl()) ? "Saved" : "Save Page", 741)) ToggleBookmark(app);
        if (clusterBtn("Zoom +", 743)) Browser::ZoomStep(+1);
        char zpct[16];
        std::snprintf(zpct, sizeof(zpct), "%d%%", Browser::ZoomPercent());
        if (clusterBtn(zpct, 742)) Browser::ZoomReset();
        if (clusterBtn("Zoom -", 744)) Browser::ZoomStep(-1);
    }

    // ---- bookmarks panel ----
    if (app.bmOpen) {
        float pw2 = P(460);
        float px = wp.x + ws.x - P(14) - pw2;
        float py = wp.y + strip + P(kTabsH) + P(6);
        int rows = std::min((int)app.bookmarks.size(), 8);
        float ph = P(14) + (rows > 0 ? (float)rows * P(46) : P(36));
        ImVec2 pmn(px, py), pmx(px + pw2, py + ph);
        dl->AddRectFilled(pmn, pmx, IM_COL32(10, 15, 28, 252), P(14));
        dl->AddRect(pmn, pmx, Col(kCyan, 0.5f), P(14), 0, 1.5f);
        if (app.bookmarks.empty()) {
            Text(dl, fReg, P(13), ImVec2(px + P(16), py + P(13)), Col(kMuted), "No bookmarks yet - Save Page adds the current page.");
        }
        int navIdx = -1, delIdx = -1;
        for (int i = 0; i < rows; ++i) {
            const LinkCard& b = app.bookmarks[i];
            ImVec2 rmn(px + P(8), py + P(7) + i * P(46)), rmx(px + pw2 - P(8), rmn.y + P(40));
            dl->AddRectFilled(rmn, rmx, IM_COL32(255, 255, 255, 10), P(9));
            std::string nm = b.name;
            while (!nm.empty() && TextW(fBold, P(13.5f), nm.c_str()) > pw2 - P(70)) nm.pop_back();
            Text(dl, fBold, P(13.5f), ImVec2(rmn.x + P(10), rmn.y + P(3)), IM_COL32(245, 248, 255, 255), nm.c_str());
            std::string host = b.url;
            size_t hp = host.find("://");
            if (hp != std::string::npos) host = host.substr(hp + 3);
            host = host.substr(0, host.find('/'));
            Text(dl, fReg, P(11.5f), ImVec2(rmn.x + P(10), rmn.y + P(22)), Col(kMuted), host.c_str());
            TextCenter(dl, fBold, P(13), ImVec2(rmx.x - P(13), (rmn.y + rmx.y) * 0.5f), Col(kMuted), "x");
            if (allowMouse) {
                ImGui::SetCursorScreenPos(rmn);
                ImGui::PushID(750 + i * 2);
                bool body = ImGui::InvisibleButton("##bm", ImVec2(rmx.x - rmn.x - P(26), rmx.y - rmn.y));
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(rmx.x - P(26), rmn.y));
                ImGui::PushID(751 + i * 2);
                bool xc = ImGui::InvisibleButton("##bmx", ImVec2(P(26), rmx.y - rmn.y));
                ImGui::PopID();
                if (xc) delIdx = i;
                else if (body) navIdx = i;
            }
        }
        if (delIdx >= 0) {
            app.bookmarks.erase(app.bookmarks.begin() + delIdx);
            SaveCards("bookmarks.json", app.bookmarks);
            PushToast(app, "Bookmark removed", 0);
            Audio::Play(Sfx::Close);
        } else if (navIdx >= 0) {
            Browser::Navigate(app.bookmarks[navIdx].url);
            app.bmOpen = false;
            Audio::Play(Sfx::Select);
        }
    }

    // ---- history panel ----
    if (app.histOpen) {
        float pw2 = P(460);
        float px = wp.x + ws.x - P(14) - pw2;
        float py = wp.y + strip + P(kTabsH) + P(6);
        int rows = std::min((int)app.history.size(), 8);
        float ph = P(44) + (rows > 0 ? (float)rows * P(46) : P(36));
        ImVec2 pmn(px, py), pmx(px + pw2, py + ph);
        dl->AddRectFilled(pmn, pmx, IM_COL32(10, 15, 28, 252), P(14));
        dl->AddRect(pmn, pmx, Col(kCyan, 0.5f), P(14), 0, 1.5f);
        Text(dl, fBold, P(14), ImVec2(px + P(16), py + P(9)), IM_COL32(245, 248, 255, 255), "History");
        bool clearHist = false;
        if (!app.history.empty() && allowMouse) {
            ImVec2 cmn(px + pw2 - P(86), py + P(6)), cmx(px + pw2 - P(12), py + P(30));
            ImGui::SetCursorScreenPos(cmn);
            ImGui::PushID(765);
            clearHist = ImGui::InvisibleButton("##histclear", ImVec2(cmx.x - cmn.x, cmx.y - cmn.y));
            ImGui::PopID();
            TextCenter(dl, fBold, P(12), ImVec2((cmn.x + cmx.x) * 0.5f, (cmn.y + cmx.y) * 0.5f), Col(kRed, 0.9f), "Clear all");
        }
        if (clearHist) {
            app.history.clear();
            SaveCards("history.json", app.history);
            PushToast(app, "History cleared", 0);
            Audio::Play(Sfx::Remove);
        }
        if (app.history.empty()) {
            Text(dl, fReg, P(13), ImVec2(px + P(16), py + P(47)), Col(kMuted), "No history yet - pages you visit show up here.");
        }
        int navIdx = -1, delIdx = -1;
        for (int i = 0; i < rows; ++i) {
            const LinkCard& b = app.history[i];
            ImVec2 rmn(px + P(8), py + P(38) + i * P(46)), rmx(px + pw2 - P(8), rmn.y + P(40));
            dl->AddRectFilled(rmn, rmx, IM_COL32(255, 255, 255, 10), P(9));
            std::string nm = b.name;
            while (!nm.empty() && TextW(fBold, P(13.5f), nm.c_str()) > pw2 - P(70)) nm.pop_back();
            Text(dl, fBold, P(13.5f), ImVec2(rmn.x + P(10), rmn.y + P(3)), IM_COL32(245, 248, 255, 255), nm.c_str());
            std::string host = b.url;
            size_t hp = host.find("://");
            if (hp != std::string::npos) host = host.substr(hp + 3);
            host = host.substr(0, host.find('/'));
            Text(dl, fReg, P(11.5f), ImVec2(rmn.x + P(10), rmn.y + P(22)), Col(kMuted), host.c_str());
            TextCenter(dl, fBold, P(13), ImVec2(rmx.x - P(13), (rmn.y + rmx.y) * 0.5f), Col(kMuted), "x");
            if (allowMouse) {
                ImGui::SetCursorScreenPos(rmn);
                ImGui::PushID(760 + i * 2);
                bool body = ImGui::InvisibleButton("##hi", ImVec2(rmx.x - rmn.x - P(26), rmx.y - rmn.y));
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(rmx.x - P(26), rmn.y));
                ImGui::PushID(761 + i * 2);
                bool xc = ImGui::InvisibleButton("##hix", ImVec2(P(26), rmx.y - rmn.y));
                ImGui::PopID();
                if (xc) delIdx = i;
                else if (body) navIdx = i;
            }
        }
        if (delIdx >= 0) {
            app.history.erase(app.history.begin() + delIdx);
            SaveCards("history.json", app.history);
            Audio::Play(Sfx::Close);
        } else if (navIdx >= 0) {
            Browser::Navigate(app.history[navIdx].url);
            app.histOpen = false;
            Audio::Play(Sfx::Select);
        }
    }

    // loading note in the middle of the (still uncovered) window
    if (!Browser::IsReady() && !Browser::Failed()) {
        ImVec2 c(wp.x + ws.x * 0.5f, wp.y + ws.y * 0.5f);
        TextCenter(dl, fBold, P(26), c, IM_COL32(255, 255, 255, 255), "Opening page...");
        TextCenter(dl, fReg, P(15), ImVec2(c.x, c.y + P(30)), Col(kMuted), "The page loads inside PC Station - no other window opens.");
    }
}

} // namespace ui
