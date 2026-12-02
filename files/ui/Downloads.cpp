#include "UIInternal.h"
#include "../Downloader.h"
#include <cstring>
#include <cstdio>

// ---------------------------------------------------------------------------
// Downloads panel. Front-end for the aria2 engine (Downloader.cpp): add a
// link (type it, or Paste & Add), watch progress with a live speed graph,
// MB/s and time-remaining readouts, pause / resume / remove, open finished
// files. Controller: Up/Down pick a row, Confirm = pause/resume/open,
// Y = remove, Back = close.
// ---------------------------------------------------------------------------

namespace ui {
namespace {

std::string FmtBytes(int64_t b) {
    char buf[48];
    if (b >= (int64_t)1024 * 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.2f GB", b / 1073741824.0);
    else if (b >= 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.1f MB", b / 1048576.0);
    else if (b >= 1024) std::snprintf(buf, sizeof(buf), "%.0f KB", b / 1024.0);
    else std::snprintf(buf, sizeof(buf), "%lld B", (long long)b);
    return buf;
}

std::string FmtSpeed(int64_t bps) {
    char buf[48];
    if (bps >= 1024 * 1024) std::snprintf(buf, sizeof(buf), "%.2f MB/s", bps / 1048576.0);
    else if (bps >= 1024) std::snprintf(buf, sizeof(buf), "%.0f KB/s", bps / 1024.0);
    else std::snprintf(buf, sizeof(buf), "%lld B/s", (long long)bps);
    return buf;
}

std::string FmtEta(const DlItem& it) {
    if (it.speed <= 0 || it.total <= 0 || it.done >= it.total) return "--";
    int64_t secs = (it.total - it.done) / it.speed;
    char buf[48];
    if (secs >= 3600) std::snprintf(buf, sizeof(buf), "%lldh %02lldm left", (long long)(secs / 3600), (long long)((secs % 3600) / 60));
    else if (secs >= 60) std::snprintf(buf, sizeof(buf), "%lldm %02llds left", (long long)(secs / 60), (long long)(secs % 60));
    else std::snprintf(buf, sizeof(buf), "%llds left", (long long)secs);
    return buf;
}

std::string StatusLine(const DlItem& it) {
    if (it.status == "active")
        return FmtBytes(it.done) + " of " + (it.total > 0 ? FmtBytes(it.total) : std::string("?")) +
               "  -  " + FmtSpeed(it.speed) + "  -  " + FmtEta(it);
    if (it.status == "paused") return "Paused  -  " + FmtBytes(it.done) + " of " + FmtBytes(it.total);
    if (it.status == "waiting") return "Queued  -  " + (it.total > 0 ? FmtBytes(it.total) : std::string("waiting to start"));
    if (it.status == "complete") return "Complete  -  " + FmtBytes(it.total > 0 ? it.total : it.done);
    if (it.status == "error") return "Error" + (it.error.empty() ? std::string() : "  -  " + it.error);
    return it.status;
}

void OpenFile(const DlItem& it) {
    if (!it.path.empty())
        ::ShellExecuteA(nullptr, "open", it.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenItemFolder(const DlItem& it) {
    std::string dir = it.dir;
    if (dir.empty() && !it.path.empty()) {
        size_t slash = it.path.find_last_of("\\/");
        if (slash != std::string::npos) dir = it.path.substr(0, slash);
    }
    if (!dir.empty()) ::ShellExecuteA(nullptr, "open", "explorer.exe", ("\"" + dir + "\"").c_str(), nullptr, SW_SHOWNORMAL);
}

void AddFromClipboard(AppState& app) {
    std::string text;
    if (::OpenClipboard(app.hwnd)) {
        HANDLE h = ::GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* w = (const wchar_t*)::GlobalLock(h);
            if (w) {
                int n = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
                if (n > 1) { text.resize((size_t)n - 1); ::WideCharToMultiByte(CP_UTF8, 0, w, -1, text.data(), n, nullptr, nullptr); }
                ::GlobalUnlock(h);
            }
        }
        ::CloseClipboard();
    }
    // trim whitespace/newlines
    size_t a = text.find_first_not_of(" \t\r\n");
    size_t b = text.find_last_not_of(" \t\r\n");
    text = (a == std::string::npos) ? "" : text.substr(a, b - a + 1);
    if (text.find("://") == std::string::npos) {
        PushToast(app, "Clipboard does not contain a link", 2);
        Audio::Play(Sfx::Error);
        return;
    }
    int r = Downloader::DownloadSmart(text);
    if (r == 0) {
        PushToast(app, "Download started", 1);
        Audio::Play(Sfx::Success);
        Downloader::Poll();
    } else if (r == 1) {
        PushToast(app, "Queued - download starts when the engine is ready", 1);
        Audio::Play(Sfx::Select);
    } else if (r == 2) {
        PushToast(app, "Downloading (built-in) - you will be told when it is saved", 1);
        Audio::Play(Sfx::Select);
    } else {
        PushToast(app, "Could not add that link", 2);
        Audio::Play(Sfx::Error);
    }
}

void AddTypedUrl(AppState& app) {
    std::string url = app.dlUrl;
    if (url.empty()) return;
    if (url.find("://") == std::string::npos) url = "https://" + url;
    int r = Downloader::DownloadSmart(url);
    if (r == 0) {
        app.dlUrl[0] = '\0';
        PushToast(app, "Download started", 1);
        Audio::Play(Sfx::Success);
        Downloader::Poll();
    } else if (r == 1) {
        PushToast(app, "Queued - download starts when the engine is ready", 1);
        Audio::Play(Sfx::Select);
    } else if (r == 2) {
        app.dlUrl[0] = '\0';
        PushToast(app, "Downloading (built-in) - you will be told when it is saved", 1);
        Audio::Play(Sfx::Select);
    } else {
        PushToast(app, "Could not add that link", 2);
        Audio::Play(Sfx::Error);
    }
}

void ItemPrimary(AppState& app, const DlItem& it) {
    if (it.status == "active") { Downloader::Pause(it.gid); Audio::Play(Sfx::Select); }
    else if (it.status == "paused" || it.status == "waiting") { Downloader::Resume(it.gid); Audio::Play(Sfx::Select); }
    else if (it.status == "complete") { OpenFile(it); Audio::Play(Sfx::Success); }
    else if (it.status == "error") { Downloader::Remove(it.gid); Audio::Play(Sfx::Close); }
    Downloader::Poll();
}

bool SmallBtn(ImDrawList* dl, int id, ImVec2 mn, ImVec2 mx, const char* label, bool primary) {
    ImGui::SetCursorScreenPos(mn);
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##dlb", ImVec2(mx.x - mn.x, mx.y - mn.y));
    bool hov = ImGui::IsItemHovered();
    ImGui::PopID();
    dl->AddRectFilled(mn, mx, primary ? IM_COL32(235, 242, 255, 255)
                                     : (hov ? IM_COL32(56, 78, 122, 255) : IM_COL32(36, 52, 86, 240)), P(8));
    TextCenter(dl, fBold, P(12.5f), ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f),
               primary ? IM_COL32(8, 14, 30, 255) : IM_COL32(235, 242, 255, 255), label);
    return clicked;
}

} // namespace

void OpenDownloads(AppState& app) {
    if (app.dlOpen) return;
    app.padMenuOpen = false;
    app.dlOpen = true;
    app.dlCursor = 0;
    Downloader::Poll();
    Audio::Play(Sfx::Open);
}

void CloseDownloads(AppState& app) {
    if (!app.dlOpen) return;
    app.dlOpen = false;
    Audio::Play(Sfx::Close);
}

void HandleDownloadsNav(AppState& app, const NavSignals& nav) {
    if (nav.back) { CloseDownloads(app); return; }
    int rows = 1 + (int)Downloader::Items().size();   // clipboard row + items
    if (nav.up)   { app.dlCursor = std::max(0, app.dlCursor - 1); Audio::Play(Sfx::Move); }
    if (nav.down) { app.dlCursor = std::min(rows - 1, app.dlCursor + 1); Audio::Play(Sfx::Move); }
    if (nav.confirm) {
        if (app.dlCursor == 0) AddFromClipboard(app);
        else {
            const std::vector<DlItem>& items = Downloader::Items();
            int idx = app.dlCursor - 1;
            if (idx >= 0 && idx < (int)items.size()) ItemPrimary(app, items[idx]);
        }
    }
    if ((nav.options || nav.remove) && app.dlCursor >= 1) {
        const std::vector<DlItem>& items = Downloader::Items();
        int idx = app.dlCursor - 1;
        if (idx >= 0 && idx < (int)items.size()) {
            Downloader::Remove(items[idx].gid);
            Audio::Play(Sfx::Close);
            Downloader::Poll();
        }
    }
}

void DrawDownloadsPanel(AppState& app, ImVec2 wp, ImVec2 ws, float dt, float t) {
    app.dlT = Damp(app.dlT, app.dlOpen ? 1.0f : 0.0f, dt, 14.0f);
    if (app.dlT < 0.01f && !app.dlOpen) { app.dlT = 0.0f; return; }
    float e = EaseOutCubic(app.dlT);

    app.dlPollAcc += dt;
    if (app.dlOpen && app.dlPollAcc > 0.5f) { app.dlPollAcc = 0.0f; Downloader::Poll(); }
    if (app.dlOpen) {
        std::string ev;
        int evKind = 0;
        while (Downloader::ConsumeFallbackEvent(ev, evKind)) PushToast(app, ev, evKind);
    }

    float w = std::min(P(1040), ws.x - P(48));
    float h = std::min(P(628), ws.y - P(48));
    float scale = Lerp(0.94f, 1.0f, e);
    ImVec2 size(w * scale, h * scale);
    ImVec2 pos(wp.x + (ws.x - size.x) * 0.5f, wp.y + (ws.y - size.y) * 0.5f + (1.0f - e) * P(16));

    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##DlDim", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::GetWindowDrawList()->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(2, 4, 10, (int)(175 * e)));
    ImGui::InvisibleButton("##blockdim2", ws);
    ImGui::End();
    ImGui::PopStyleVar();

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(P(26), P(22)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, P(22));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.045f, 0.065f, 0.115f, 0.98f));
    ImGui::Begin("##Downloads", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wpos = ImGui::GetWindowPos();
    ImVec2 wsz = ImGui::GetWindowSize();
    dl->AddRect(wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y), Col(kBlueHover, 0.55f * e), P(22), 0, 1.5f);
    dl->AddRectFilled(ImVec2(wpos.x + P(26), wpos.y), ImVec2(wpos.x + P(26) + P(70) * e, wpos.y + P(4)), Col(kCyan, e), P(2));

    Text(dl, fBold, P(26), ImVec2(wpos.x + P(26), wpos.y + P(18)), IM_COL32(255, 255, 255, 255), "Downloads");
    // engine status
    std::string estat;
    ImU32 dotCol;
    estat = "Built-in engine - segmented downloads, pause/resume";
    dotCol = Col(kGreen);
    float ew = TextW(fReg, P(12.5f), estat.c_str());
    dl->AddCircleFilled(ImVec2(wpos.x + wsz.x - P(26) - ew - P(14), wpos.y + P(32)), P(4.5f), dotCol, 12);
    Text(dl, fReg, P(12.5f), ImVec2(wpos.x + wsz.x - P(26) - ew, wpos.y + P(26)), Col(kMuted), estat.c_str());

    float cx = wpos.x + P(26);
    float cw = wsz.x - P(52);

    // ---- stats + speed graph ----
    float statsY = wpos.y + P(64);
    std::string spd = FmtSpeed(Downloader::TotalSpeed());
    Text(dl, fBold, P(30), ImVec2(cx, statsY), IM_COL32(255, 255, 255, 255), spd.c_str());
    int active = 0, queued = 0, doneN = 0;
    for (const DlItem& it : Downloader::Items()) {
        if (it.status == "active") ++active;
        else if (it.status == "waiting" || it.status == "paused") ++queued;
        else if (it.status == "complete") ++doneN;
    }
    int pending = Downloader::PendingCount();
    double freeGB = Downloader::FreeSpaceGB();
    char sub[160];
    if (pending > 0)
        std::snprintf(sub, sizeof(sub), "%d downloading  -  %d queued/paused  -  %d finished  -  %d waiting for engine", active, queued, doneN, pending);
    else
        std::snprintf(sub, sizeof(sub), "%d downloading  -  %d queued/paused  -  %d finished", active, queued, doneN);
    if (freeGB >= 0.0) {
        char tail[48];
        std::snprintf(tail, sizeof(tail), "  -  %.1f GB free", freeGB);
        std::strncat(sub, tail, sizeof(sub) - std::strlen(sub) - 1);
    }
    long long sessBytes = Downloader::SessionBytes();
    if (sessBytes > 0) {
        char tail[64];
        std::snprintf(tail, sizeof(tail), "  -  %s downloaded", FmtBytes(sessBytes).c_str());
        std::strncat(sub, tail, sizeof(sub) - std::strlen(sub) - 1);
    }
    Text(dl, fReg, P(13), ImVec2(cx, statsY + P(38)), Col(kMuted), sub);
    {
        float bx = cx + TextW(fReg, P(13), sub) + P(18);
        float bw1 = TextW(fBold, P(12), "Folder") + P(22);
        if (SmallBtn(dl, 3103, ImVec2(bx, statsY + P(30)), ImVec2(bx + bw1, statsY + P(56)), "Folder", false))
            ::ShellExecuteA(app.hwnd, "open", Downloader::DownloadDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        float bw2 = TextW(fBold, P(12), "Clear done") + P(22);
        if (SmallBtn(dl, 3104, ImVec2(bx + bw1 + P(8), statsY + P(30)), ImVec2(bx + bw1 + P(8) + bw2, statsY + P(56)), "Clear done", false)) {
            Downloader::ClearFinished();
            Audio::Play(Sfx::Remove);
        }
        if (Downloader::EngineReady()) {
            float ax = bx + bw1 + P(8) + bw2 + P(8);
            float bw3 = TextW(fBold, P(12), "Pause all") + P(22);
            if (SmallBtn(dl, 3105, ImVec2(ax, statsY + P(30)), ImVec2(ax + bw3, statsY + P(56)), "Pause all", false)) {
                Downloader::PauseAll();
                Audio::Play(Sfx::Back);
            }
            float bw4 = TextW(fBold, P(12), "Resume all") + P(22);
            if (SmallBtn(dl, 3106, ImVec2(ax + bw3 + P(8), statsY + P(30)), ImVec2(ax + bw3 + P(8) + bw4, statsY + P(56)), "Resume all", false)) {
                Downloader::ResumeAll();
                Audio::Play(Sfx::Success);
            }
        }
    }

    // graph (top-right)
    float gw = P(330), gh = P(74);
    ImVec2 gmn(wpos.x + wsz.x - P(26) - gw, statsY - P(2)), gmx(gmn.x + gw, gmn.y + gh);
    dl->AddRectFilled(gmn, gmx, IM_COL32(10, 16, 30, 255), P(10));
    dl->AddRect(gmn, gmx, Col(kMuted, 0.3f), P(10), 0, 1.0f);
    for (int i = 1; i <= 3; ++i) {
        float gy = gmn.y + gh * i / 4.0f;
        dl->AddLine(ImVec2(gmn.x + P(6), gy), ImVec2(gmx.x - P(6), gy), Col(kMuted, 0.14f), 1.0f);
    }
    const std::vector<float>& hist = Downloader::SpeedHistory();
    if (hist.size() >= 2) {
        float mx = 0.1f;
        for (float v : hist) mx = std::max(mx, v);
        dl->PushClipRect(gmn, gmx, true);
        dl->PathClear();
        for (size_t i = 0; i < hist.size(); ++i) {
            float fx = gmn.x + P(6) + (gmx.x - gmn.x - P(12)) * (float)i / (float)(std::min(hist.size(), (size_t)120) - 1);
            float fy = gmx.y - P(6) - (gh - P(14)) * (hist[i] / mx);
            if (i == 0) dl->PathLineTo(ImVec2(fx, gmx.y - P(4)));
            dl->PathLineTo(ImVec2(fx, fy));
            if (i + 1 == hist.size()) dl->PathLineTo(ImVec2(fx, gmx.y - P(4)));
        }
        dl->PathFillConvex(IM_COL32(56, 189, 248, 46));
        for (size_t i = 0; i + 1 < hist.size(); ++i) {
            float fx0 = gmn.x + P(6) + (gmx.x - gmn.x - P(12)) * (float)i / (float)(std::min(hist.size(), (size_t)120) - 1);
            float fy0 = gmx.y - P(6) - (gh - P(14)) * (hist[i] / mx);
            float fx1 = gmn.x + P(6) + (gmx.x - gmn.x - P(12)) * (float)(i + 1) / (float)(std::min(hist.size(), (size_t)120) - 1);
            float fy1 = gmx.y - P(6) - (gh - P(14)) * (hist[i + 1] / mx);
            dl->AddLine(ImVec2(fx0, fy0), ImVec2(fx1, fy1), Col(kCyan), P(1.8f));
        }
        dl->PopClipRect();
        char cap[48];
        std::snprintf(cap, sizeof(cap), "PEAK %.2f MB/s", mx);
        Text(dl, fReg, P(10.5f), ImVec2(gmn.x + P(10), gmn.y + P(6)), Col(kMuted, 0.9f), cap);
    } else {
        TextCenter(dl, fReg, P(12), ImVec2((gmn.x + gmx.x) * 0.5f, (gmn.y + gmx.y) * 0.5f), Col(kMuted), "speed graph - waiting for a download");
    }

    // ---- add row ----
    float addY = statsY + P(84);
    float btnH = P(36);
    float pasteW = P(132), dlBtnW = P(122), kbW = P(104);
    ImGui::SetCursorScreenPos(ImVec2(cx, addY));
    ImGui::SetNextItemWidth(cw - pasteW - dlBtnW - kbW - P(30));
    bool enter = ImGui::InputTextWithHint("##dlurl", "Paste a download link (https://...)", app.dlUrl, sizeof(app.dlUrl),
                                          ImGuiInputTextFlags_EnterReturnsTrue);
    if (enter) AddTypedUrl(app);
    if (SmallBtn(dl, 3107, ImVec2(cx + cw - pasteW - dlBtnW - kbW - P(20), addY), ImVec2(cx + cw - pasteW - dlBtnW - P(20), addY + btnH), "Keyboard", false))
        OpenOsk(app, 2);
    if (SmallBtn(dl, 3101, ImVec2(cx + cw - pasteW - dlBtnW - P(10), addY), ImVec2(cx + cw - pasteW - P(10), addY + btnH), "Download", true))
        AddTypedUrl(app);
    bool pasteSel = app.dlCursor == 0;
    if (pasteSel) {
        float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
        dl->AddRect(ImVec2(cx + cw - pasteW - P(3), addY - P(3)), ImVec2(cx + cw + P(3), addY + btnH + P(3)), Col(kCyan, pulse), P(11), 0, P(2.2f));
    }
    if (SmallBtn(dl, 3102, ImVec2(cx + cw - pasteW, addY), ImVec2(cx + cw, addY + btnH), "Paste & Add", false))
        AddFromClipboard(app);

    // ---- list ----
    float listY = addY + btnH + P(14);
    float listH = (wpos.y + wsz.y - P(46)) - listY;
    const float rowH = P(62);
    int visible = std::max(1, (int)(listH / rowH));
    const std::vector<DlItem>& items = Downloader::Items();
    int n = (int)items.size();
    static int s_top = 0;
    int curItem = app.dlCursor - 1;
    if (curItem >= 0) {
        if (curItem < s_top) s_top = curItem;
        if (curItem >= s_top + visible) s_top = curItem - visible + 1;
    }
    s_top = std::clamp(s_top, 0, std::max(0, n - 1));
    if (n == 0) {
        TextCenter(dl, fReg, P(14.5f), ImVec2(cx + cw * 0.5f, listY + P(50)), Col(kMuted),
                   "No downloads yet - paste a link above and hit Download.");
        TextCenter(dl, fReg, P(12.5f), ImVec2(cx + cw * 0.5f, listY + P(76)), Col(kMuted, 0.8f),
                   "Tip: in Add Game, opening a link now also offers \"Download\" - files land here.");
    }
    for (int i = s_top; i < std::min(n, s_top + visible); ++i) {
        const DlItem& it = items[i];
        float y = listY + (i - s_top) * rowH;
        ImVec2 mn(cx, y), mx(cx + cw, y + rowH - P(8));
        bool focused = app.dlCursor == i + 1;
        float frac = it.total > 0 ? std::clamp((float)it.done / (float)it.total, 0.0f, 1.0f) : 0.0f;
        dl->AddRectFilled(mn, mx, IM_COL32(20, 29, 50, 220), P(12));
        if (frac > 0.0f) {
            ImU32 fc = it.status == "complete" ? IM_COL32(34, 120, 70, 110) : IM_COL32(38, 92, 160, 120);
            dl->PushClipRect(mn, mx, true);
            dl->AddRectFilled(mn, ImVec2(mn.x + (mx.x - mn.x) * frac, mx.y), fc, P(12));
            dl->PopClipRect();
        }
        ImGui::SetCursorScreenPos(mn);
        ImGui::PushID(3200 + i);
        bool rowClicked = ImGui::InvisibleButton("##dlrow", ImVec2(mx.x - mn.x, mx.y - mn.y));
        bool rowHov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (rowHov && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f)) app.dlCursor = i + 1;
        if (rowClicked) { app.dlCursor = i + 1; ItemPrimary(app, it); }
        if (focused) {
            float pulse = 0.6f + 0.4f * std::sin(t * 5.0f);
            dl->AddRect(ImVec2(mn.x - P(3), mn.y - P(3)), ImVec2(mx.x + P(3), mx.y + P(3)), Col(kCyan, pulse), P(15), 0, P(2.2f));
        }
        // name + status
        float btnArea = P(238);
        dl->PushClipRect(mn, ImVec2(mx.x - btnArea, mx.y), true);
        Text(dl, fBold, P(14.5f), ImVec2(mn.x + P(14), mn.y + P(7)), IM_COL32(245, 248, 255, 255), it.name.c_str());
        Text(dl, fReg, P(12), ImVec2(mn.x + P(14), mn.y + P(30)), Col(kMuted), StatusLine(it).c_str());
        dl->PopClipRect();
        if (it.total > 0 && (it.status == "active" || it.status == "paused")) {
            char pct[16];
            std::snprintf(pct, sizeof(pct), "%d%%", (int)(frac * 100.0f));
            Text(dl, fBold, P(15), ImVec2(mx.x - btnArea - P(8) - TextW(fBold, P(15), pct), mn.y + P(9)), IM_COL32(255, 255, 255, 255), pct);
        }
        // action buttons
        float bx = mx.x - P(12);
        auto btn = [&](const char* label, bool primary, int k) {
            float bw = TextW(fBold, P(12.5f), label) + P(20);
            bx -= bw;
            bool c = SmallBtn(dl, 3300 + i * 4 + k, ImVec2(bx, mn.y + P(11)), ImVec2(bx + bw, mn.y + P(37)), label, primary);
            bx -= P(8);
            return c;
        };
        if (btn("X", false, 3)) { Downloader::Remove(it.gid); Downloader::Poll(); }
        if (it.status == "complete") {
            if (btn("Folder", false, 2)) OpenItemFolder(it);
            if (btn("Open", true, 1)) OpenFile(it);
        } else if (it.status == "active") {
            if (btn("Pause", true, 1)) { Downloader::Pause(it.gid); Downloader::Poll(); }
        } else if (it.status == "paused" || it.status == "waiting") {
            if (btn("Resume", true, 1)) { Downloader::Resume(it.gid); Downloader::Poll(); }
        }
    }

    // ---- footer ----
    std::string foot = "Files go to:  " + (Downloader::DownloadDir().empty() ? std::string("(engine not started)") : Downloader::DownloadDir()) +
                       "      -      Confirm: pause/resume/open  -  Y: remove  -  Back: close";
    Text(dl, fReg, P(11.5f), ImVec2(cx, wpos.y + wsz.y - P(34)), Col(kMuted, 0.8f), foot.c_str());

    app.wantsTextInput = ImGui::GetIO().WantTextInput;
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

} // namespace ui
