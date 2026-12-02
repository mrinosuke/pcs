#include "Downloader.h"
#include "Config.h"
#include <windows.h>
#include <curl/curl.h>
#include <shlobj.h>
#include <fstream>
#include <memory>
#include <atomic>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cctype>
#include <cstring>

// ---------------------------------------------------------------------------
// Download engine: PC Station's own, built in (v6.5 - it replaced the
// external aria2 process, which would not start on every PC). Segmented
// multi-connection HTTP downloads on WinINet with pause/resume and
// resume-after-restart via a sidecar state file (<name>.pcsdl) - the
// classic download-manager feature set, no external engine needed.
// ---------------------------------------------------------------------------

namespace Downloader {
namespace {

std::vector<DlItem> g_items;
std::vector<float> g_history;      // MB/s samples
int g_active = 0;
long long g_sessionBytes = 0;
int g_sessionDone = 0;
int64_t g_totalSpeed = 0;
std::string g_dir;
std::atomic<int> g_limitMB{ 0 };

std::string PickDownloadDir() {
    PWSTR wide = nullptr;
    std::string dir;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &wide)) && wide) {
        int n = ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
        if (n > 1) { dir.resize((size_t)n - 1); ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, dir.data(), n, nullptr, nullptr); }
        ::CoTaskMemFree(wide);
    }
    if (dir.empty()) {
        char profile[MAX_PATH] = {};
        if (::GetEnvironmentVariableA("USERPROFILE", profile, MAX_PATH)) dir = std::string(profile) + "\\Downloads";
    }
    if (dir.empty()) dir = ConfigDir() + "\\Downloads";
    ::SHCreateDirectoryExA(nullptr, dir.c_str(), nullptr);
    return dir;
}

} // namespace

namespace {

struct FbEvent { std::string text; int kind; };
std::mutex g_fbMutex;
std::vector<FbEvent> g_fbEvents;

void PushFb(const std::string& text, int kind) {
    std::lock_guard<std::mutex> lk(g_fbMutex);
    g_fbEvents.push_back({ text, kind });
}

std::string FileNameFor(const std::string& url) {
    std::string name = url;
    size_t q = name.find_first_of("?#");
    if (q != std::string::npos) name = name.substr(0, q);
    size_t slash = name.find_last_of('/');
    if (slash != std::string::npos) name = name.substr(slash + 1);
    if (name.empty() || name.find('.') == std::string::npos) name = "download.bin";
    return name;
}

// ---------------------------------------------------------------------------
// Built-in download engine (the "FDM-style" one): segmented multi-connection
// HTTP downloads with pause/resume, written on WinINet. Used when aria2c.exe
// is missing, when the user picks it in Settings, or automatically when the
// aria2 engine does not come up within a few seconds of a queued download -
// so a Download click can never end in silence again. Progress lives in a
// sidecar file (<name>.pcsdl) next to the partial file, so an interrupted
// download can resume even after the app restarts.
// ---------------------------------------------------------------------------

struct NativeSeg { int64_t start = 0, end = -1, cur = 0; };   // end -1 = to EOF

struct NativeDl {
    std::string gid, url, name, path, sidecar;
    int64_t total = 0;
    std::atomic<int64_t> done{ 0 };
    std::atomic<bool> pauseReq{ false }, cancelReq{ false }, running{ false };
    std::string status = "waiting";      // guarded by g_natMtx
    std::string error;                   // guarded by g_natMtx
    std::vector<NativeSeg> segs;         // seg.cur guarded by g_segMtx
    std::mutex segMtx;
    bool probed = false;
    int64_t lastDone = 0;
    int64_t speed = 0;
    DWORD lastTick = 0;
    std::atomic<int64_t> throttleBytes{ 0 };
    DWORD throttleStart = 0;
};

std::mutex g_natMtx;
std::vector<std::shared_ptr<NativeDl>> g_nats;
int g_natSeq = 0;
bool g_natRestored = false;

void SaveSidecar(const std::shared_ptr<NativeDl>& dl) {
    std::ofstream f(dl->sidecar, std::ios::trunc);
    if (!f) return;
    std::lock_guard<std::mutex> lk(dl->segMtx);
    f << dl->url << "\n" << dl->total << "\n" << dl->segs.size() << "\n";
    for (const NativeSeg& s : dl->segs) f << s.start << " " << s.end << " " << s.cur << "\n";
}

bool LoadSidecar(const std::string& sidecar, std::shared_ptr<NativeDl>& dl) {
    std::ifstream f(sidecar);
    if (!f) return false;
    std::string url;
    int64_t total = 0;
    size_t n = 0;
    if (!std::getline(f, url)) return false;
    f >> total >> n;
    if (n == 0 || n > 64) return false;
    dl->url = url;
    dl->total = total;
    dl->probed = true;
    int64_t done = 0;
    for (size_t i = 0; i < n; ++i) {
        NativeSeg s;
        if (!(f >> s.start >> s.end >> s.cur)) return false;
        dl->segs.push_back(s);
        done += (s.end >= 0) ? (s.cur - s.start) : s.cur;
    }
    dl->done = done;
    return true;
}

struct SegCtx {
    NativeDl* dl;
    NativeSeg* seg;
    HANDLE fh = INVALID_HANDLE_VALUE;
    bool badRange = false;
};

size_t SegHeaderCb(char* data, size_t size, size_t nitems, void* userdata) {
    size_t n = size * nitems;
    auto* ctx = (SegCtx*)userdata;
    std::string line(data, n);
    if (line.rfind("HTTP/", 0) == 0) {
        long code = std::atol(line.c_str() + 9);
        // A 200 where a partial answer was required means the server
        // ignored the Range header: writing would corrupt the file.
        if (code == 200 && ctx->dl->segs.size() > 1) ctx->badRange = true;
        if (code == 200 && ctx->dl->segs.size() == 1 && ctx->seg->cur > ctx->seg->start) ctx->badRange = true;
    }
    return n;
}

size_t SegWriteCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = (SegCtx*)userdata;
    size_t n = size * nmemb;
    if (ctx->badRange) return 0;
    if (ctx->dl->cancelReq.load() || ctx->dl->pauseReq.load()) return 0;
    {
        std::lock_guard<std::mutex> lk(ctx->dl->segMtx);
        if (ctx->seg->end >= 0) {
            int64_t room = ctx->seg->end - ctx->seg->cur + 1;
            if (room <= 0) return 0;
            if ((int64_t)n > room) n = (size_t)room;
        }
    }
    DWORD put = 0;
    if (!::WriteFile(ctx->fh, ptr, (DWORD)n, &put, nullptr) || put != n) return 0;
    {
        std::lock_guard<std::mutex> lk(ctx->dl->segMtx);
        ctx->seg->cur += put;
    }
    ctx->dl->done += put;
    int lim = g_limitMB.load();
    if (lim > 0) {
        ctx->dl->throttleBytes += put;
        DWORD el = ::GetTickCount() - ctx->dl->throttleStart;
        int64_t allowed = (int64_t)lim * 1024 * 1024 * std::max<DWORD>(el, 1) / 1000;
        if (ctx->dl->throttleBytes.load() > allowed) ::Sleep(40);
    }
    return put;
}

int SegProgressCb(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto* ctx = (SegCtx*)clientp;
    return (ctx->dl->pauseReq.load() || ctx->dl->cancelReq.load()) ? 1 : 0;
}

void NatSegThread(std::shared_ptr<NativeDl> dl, int idx) {
    NativeSeg& seg = dl->segs[idx];
    int64_t cur;
    { std::lock_guard<std::mutex> lk(dl->segMtx); cur = seg.cur; }
    if (seg.end >= 0 && cur > seg.end) return;
    HANDLE fh = ::CreateFileA(dl->path.c_str(), GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        std::lock_guard<std::mutex> lk(g_natMtx);
        if (dl->error.empty()) dl->error = "could not open the file";
        return;
    }
    LARGE_INTEGER pos{}; pos.QuadPart = cur;
    ::SetFilePointerEx(fh, pos, nullptr, FILE_BEGIN);
    SegCtx ctx{ dl.get(), &seg, fh };
    CURL* c = ::curl_easy_init();
    if (!c) { ::CloseHandle(fh); return; }
    std::string range = std::to_string(cur) + "-";
    if (seg.end >= 0) range += std::to_string(seg.end);
    ::curl_easy_setopt(c, CURLOPT_URL, dl->url.c_str());
    ::curl_easy_setopt(c, CURLOPT_RANGE, range.c_str());
    ::curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, SegWriteCb);
    ::curl_easy_setopt(c, CURLOPT_WRITEDATA, &ctx);
    ::curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, SegHeaderCb);
    ::curl_easy_setopt(c, CURLOPT_HEADERDATA, &ctx);
    ::curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, SegProgressCb);
    ::curl_easy_setopt(c, CURLOPT_XFERINFODATA, &ctx);
    ::curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    ::curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    ::curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
    ::curl_easy_setopt(c, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Safari/537.36");
    ::curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
    ::curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    CURLcode rc = ::curl_easy_perform(c);
    ::curl_easy_cleanup(c);
    ::CloseHandle(fh);
    if (dl->pauseReq.load() || dl->cancelReq.load()) return;
    if (ctx.badRange) {
        std::lock_guard<std::mutex> lk(g_natMtx);
        if (dl->error.empty()) dl->error = "server does not support partial downloads";
        return;
    }
    if (rc == CURLE_OK || rc == CURLE_ABORTED_BY_CALLBACK) return;
    std::lock_guard<std::mutex> lk(g_natMtx);
    if (dl->error.empty())
        dl->error = (rc == CURLE_WRITE_ERROR) ? "could not write the file"
                                              : std::string("connection problem: ") + ::curl_easy_strerror(rc);
}

struct ProbeCtx { std::string contentRange; };

size_t ProbeHeaderCb(char* data, size_t size, size_t nitems, void* userdata) {
    size_t n = size * nitems;
    auto* ctx = (ProbeCtx*)userdata;
    std::string line(data, n);
    if (line.size() > 14 && _strnicmp(line.c_str(), "Content-Range:", 14) == 0)
        ctx->contentRange = line.substr(14);
    return n;
}

size_t ProbeWriteCb(void*, size_t size, size_t nmemb, void*) { return size * nmemb; }

void NativeRun(std::shared_ptr<NativeDl> dl, bool resume) {
    dl->running = true;
    dl->pauseReq = false;
    dl->throttleBytes = 0;
    dl->throttleStart = ::GetTickCount();
    { std::lock_guard<std::mutex> lk(g_natMtx); dl->status = "active"; dl->error.clear(); }

    if (!resume || !dl->probed) {
        // Probe with libcurl: one ranged request tells us the size and
        // whether the server supports partial downloads.
        ProbeCtx pc;
        long status = 0;
        int64_t total = 0;
        bool probeOk = false;
        CURL* c = ::curl_easy_init();
        if (c) {
            ::curl_easy_setopt(c, CURLOPT_URL, dl->url.c_str());
            ::curl_easy_setopt(c, CURLOPT_RANGE, "0-0");
            ::curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, ProbeWriteCb);
            ::curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, ProbeHeaderCb);
            ::curl_easy_setopt(c, CURLOPT_HEADERDATA, &pc);
            ::curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
            ::curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
            ::curl_easy_setopt(c, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Safari/537.36");
            ::curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
            ::curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
            ::curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
            CURLcode rc = ::curl_easy_perform(c);
            if (rc == CURLE_OK || rc == CURLE_RANGE_ERROR) {
                probeOk = true;
                ::curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
                if (status == 206) {
                    size_t slash = pc.contentRange.find_last_of('/');
                    if (slash != std::string::npos) total = std::atoll(pc.contentRange.c_str() + slash + 1);
                } else {
                    curl_off_t cl = 0;
                    ::curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
                    if (cl > 0) total = (int64_t)cl;
                }
            }
            ::curl_easy_cleanup(c);
        }
        if (!probeOk) {
            std::lock_guard<std::mutex> lk(g_natMtx);
            dl->status = "error"; dl->error = "could not connect";
            dl->running = false;
            PushFb("Download failed - " + dl->name, 2);
            return;
        }
        dl->total = total;
        dl->segs.clear();
        if (status == 206 && total >= 2 * 1024 * 1024) {
            int nseg = (int)std::clamp<int64_t>(total / (4 * 1024 * 1024), 2, 8);
            int64_t chunk = total / nseg;
            for (int i = 0; i < nseg; ++i) {
                NativeSeg sg;
                sg.start = i * chunk;
                sg.end = (i == nseg - 1) ? total - 1 : (i + 1) * chunk - 1;
                sg.cur = sg.start;
                dl->segs.push_back(sg);
            }
        } else {
            dl->segs.push_back(NativeSeg{ 0, (status == 206 ? total - 1 : -1), 0 });
        }
        dl->probed = true;
        dl->done = 0;
        HANDLE fh = ::CreateFileA(dl->path.c_str(), GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (fh == INVALID_HANDLE_VALUE) {
            std::lock_guard<std::mutex> lk(g_natMtx);
            dl->status = "error"; dl->error = "could not create the file";
            dl->running = false;
            PushFb("Download failed - " + dl->name, 2);
            return;
        }
        if (status == 206 && total > 0) {
            LARGE_INTEGER sz{}; sz.QuadPart = total;
            ::SetFilePointerEx(fh, sz, nullptr, FILE_BEGIN);
            ::SetEndOfFile(fh);
        }
        ::CloseHandle(fh);
        SaveSidecar(dl);
    }

    std::vector<std::thread> pool;
    for (size_t i = 0; i < dl->segs.size(); ++i) pool.emplace_back(NatSegThread, dl, (int)i);
    for (auto& th : pool) th.join();
    SaveSidecar(dl);

    bool complete = true;
    {
        std::lock_guard<std::mutex> lk(dl->segMtx);
        for (const NativeSeg& s : dl->segs)
            if (s.end >= 0 && s.cur <= s.end) complete = false;
        if (dl->segs.size() == 1 && dl->segs[0].end < 0) {
            // streamed to EOF without an error = complete (checked below)
        }
    }
    std::string err;
    { std::lock_guard<std::mutex> lk(g_natMtx); err = dl->error; }
    if (dl->cancelReq.load()) {
        ::DeleteFileA(dl->path.c_str());
        ::DeleteFileA(dl->sidecar.c_str());
    } else if (dl->pauseReq.load()) {
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->status = "paused";
    } else if (!err.empty()) {
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->status = "error";
        PushFb("Download failed - " + dl->name, 2);
    } else if (complete) {
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->status = "complete";
        ::DeleteFileA(dl->sidecar.c_str());
        PushFb("Saved " + dl->name + " to the Downloads folder", 1);
    } else {
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->status = "paused";   // stream ended early; resume continues it
    }
    dl->running = false;
}

void NativeStart(const std::string& url) {
    if (g_dir.empty()) g_dir = PickDownloadDir();
    {
        std::lock_guard<std::mutex> lk(g_natMtx);
        for (auto& d : g_nats) {
            if (d->url == url && d->status != "complete") {
                if ((d->status == "paused" || d->status == "error") && !d->running.load())
                    std::thread(NativeRun, d, true).detach();
                return;
            }
        }
    }
    auto dl = std::make_shared<NativeDl>();
    dl->url = url;
    dl->name = FileNameFor(url);
    dl->path = g_dir + "\\" + dl->name;
    dl->sidecar = dl->path + ".pcsdl";
    // Unique name unless a sidecar says this exact file is a resumable one.
    if (::GetFileAttributesA(dl->sidecar.c_str()) == INVALID_FILE_ATTRIBUTES) {
        for (int i = 1; ::GetFileAttributesA(dl->path.c_str()) != INVALID_FILE_ATTRIBUTES && i < 100; ++i) {
            std::string stem = dl->name, ext;
            size_t dot = dl->name.find_last_of('.');
            if (dot != std::string::npos) { stem = dl->name.substr(0, dot); ext = dl->name.substr(dot); }
            dl->path = g_dir + "\\" + stem + " (" + std::to_string(i) + ")" + ext;
            dl->sidecar = dl->path + ".pcsdl";
            if (::GetFileAttributesA(dl->sidecar.c_str()) != INVALID_FILE_ATTRIBUTES) break;
        }
    }
    bool resume = LoadSidecar(dl->sidecar, dl);
    if (resume) dl->name = dl->path.substr(dl->path.find_last_of('\\') + 1);
    {
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->gid = "nat" + std::to_string(++g_natSeq);
        dl->status = "active";
        dl->lastTick = ::GetTickCount();
        g_nats.push_back(dl);
    }
    std::thread(NativeRun, dl, resume).detach();
}

void RestoreNative() {
    if (g_natRestored) return;
    g_natRestored = true;
    if (g_dir.empty()) g_dir = PickDownloadDir();
    std::string pat = g_dir + "\\*.pcsdl";
    WIN32_FIND_DATAA fd{};
    HANDLE h = ::FindFirstFileA(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string sidecar = g_dir + "\\" + fd.cFileName;
        std::string path = sidecar.substr(0, sidecar.size() - 6);   // strip .pcsdl
        if (::GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            ::DeleteFileA(sidecar.c_str());
            continue;
        }
        auto dl = std::make_shared<NativeDl>();
        dl->sidecar = sidecar;
        dl->path = path;
        if (!LoadSidecar(sidecar, dl)) continue;
        dl->name = path.substr(path.find_last_of('\\') + 1);
        std::lock_guard<std::mutex> lk(g_natMtx);
        dl->gid = "nat" + std::to_string(++g_natSeq);
        dl->status = "paused";
        dl->lastTick = ::GetTickCount();
        g_nats.push_back(dl);
    } while (::FindNextFileA(h, &fd));
    ::FindClose(h);
}

std::shared_ptr<NativeDl> FindNat(const std::string& gid) {
    std::lock_guard<std::mutex> lk(g_natMtx);
    for (auto& d : g_nats) if (d->gid == gid) return d;
    return nullptr;
}

void AppendNativeSnapshots(std::vector<DlItem>& into) {
    RestoreNative();
    std::lock_guard<std::mutex> lk(g_natMtx);
    DWORD now = ::GetTickCount();
    for (auto& d : g_nats) {
        DlItem it;
        it.gid = d->gid;
        it.name = d->name;
        it.dir = g_dir;
        it.path = d->path;
        it.status = d->status;
        it.error = d->error;
        it.total = d->total;
        it.done = d->done.load();
        DWORD dt = now - d->lastTick;
        if (dt >= 200 && d->status == "active") {
            d->speed = (it.done - d->lastDone) * 1000 / dt;
            d->lastDone = it.done;
            d->lastTick = now;
        }
        if (d->status != "active") d->speed = 0;
        it.speed = d->speed;
        into.push_back(it);
    }
}

} // namespace

void InitAsync() {
    static std::once_flag s_curlOnce;
    std::call_once(s_curlOnce, [] { ::curl_global_init(CURL_GLOBAL_DEFAULT); });
    if (g_dir.empty()) g_dir = PickDownloadDir();
    RestoreNative();
}

bool EnginePresent() { return true; }   // the engine is built in now
bool EngineReady() { return true; }
std::string EngineVersion() { return "Built-in"; }
std::string DownloadDir() {
    if (g_dir.empty()) g_dir = PickDownloadDir();
    return g_dir;
}

bool ConsumeFallbackEvent(std::string& text, int& kind) {
    std::lock_guard<std::mutex> lk(g_fbMutex);
    if (g_fbEvents.empty()) return false;
    text = g_fbEvents.front().text;
    kind = g_fbEvents.front().kind;
    g_fbEvents.erase(g_fbEvents.begin());
    return true;
}

bool AddUrl(const std::string& url) {
    if (url.empty()) return false;
    NativeStart(url);
    return true;
}

int DownloadSmart(const std::string& url) {
    if (url.empty()) return -1;
    if (url.rfind("magnet:", 0) == 0) {
        PushFb("Magnet links need a torrent app - the built-in engine does direct downloads", 2);
        return -1;
    }
    NativeStart(url);
    return 0;
}

void QueueUrl(const std::string& url) {
    if (!url.empty()) NativeStart(url);
}

int PendingCount() { return 0; }

void Pause(const std::string& gid) {
    if (auto d = FindNat(gid)) d->pauseReq = true;
}
void PauseAll() {
    std::lock_guard<std::mutex> lk(g_natMtx);
    for (auto& d : g_nats) d->pauseReq = true;
}
void ResumeAll() {
    std::lock_guard<std::mutex> lk(g_natMtx);
    for (auto& d : g_nats)
        if ((d->status == "paused" || d->status == "error") && !d->running.load())
            std::thread(NativeRun, d, true).detach();
}
void Resume(const std::string& gid) {
    if (auto d = FindNat(gid)) {
        if (!d->running.load()) std::thread(NativeRun, d, true).detach();
    }
}
void Remove(const std::string& gid) {
    auto d = FindNat(gid);
    if (!d) return;
    bool wasComplete = false;
    {
        std::lock_guard<std::mutex> lk(g_natMtx);
        wasComplete = d->status == "complete";
        g_nats.erase(std::remove(g_nats.begin(), g_nats.end(), d), g_nats.end());
    }
    if (d->running.load()) d->cancelReq = true;   // worker deletes the partial file
    else if (!wasComplete) { ::DeleteFileA(d->path.c_str()); ::DeleteFileA(d->sidecar.c_str()); }
}

void ClearFinished() {
    std::lock_guard<std::mutex> lk(g_natMtx);
    for (auto& d : g_nats)
        if (d->status == "complete" || d->status == "error") ::DeleteFileA(d->sidecar.c_str());
    g_nats.erase(std::remove_if(g_nats.begin(), g_nats.end(),
        [](const std::shared_ptr<NativeDl>& d) { return d->status == "complete" || d->status == "error"; }),
        g_nats.end());
}

void SetSpeedLimitMB(int mb) { g_limitMB = std::clamp(mb, 0, 500); }

double FreeSpaceGB() {
    std::string dir = DownloadDir();
    ULARGE_INTEGER free{};
    if (!::GetDiskFreeSpaceExA(dir.c_str(), &free, nullptr, nullptr)) return -1.0;
    return (double)free.QuadPart / (1024.0 * 1024.0 * 1024.0);
}

void Poll() {
    std::vector<DlItem> items;
    AppendNativeSnapshots(items);
    g_items = items;
    g_active = 0;
    g_totalSpeed = 0;
    g_sessionBytes = 0;
    g_sessionDone = 0;
    for (const DlItem& it : g_items) {
        if (it.status == "active") { ++g_active; g_totalSpeed += it.speed; }
        g_sessionBytes += it.done;
        if (it.status == "complete") ++g_sessionDone;
    }
    g_history.push_back((float)g_totalSpeed / (1024.0f * 1024.0f));
    if (g_history.size() > 120) g_history.erase(g_history.begin(), g_history.begin() + (g_history.size() - 120));
}

void PollLight() {
    int act = 0;
    int64_t spd = 0;
    {
        std::lock_guard<std::mutex> lk(g_natMtx);
        for (auto& d : g_nats) if (d->status == "active") { ++act; spd += d->speed; }
    }
    g_active = act;
    g_totalSpeed = spd;
}

const std::vector<DlItem>& Items() { return g_items; }
long long SessionBytes() { return g_sessionBytes; }
int SessionDone() { return g_sessionDone; }
int ActiveCount() { return g_active; }
int64_t TotalSpeed() { return g_totalSpeed; }
const std::vector<float>& SpeedHistory() { return g_history; }

void Shutdown() {
    std::lock_guard<std::mutex> lk(g_natMtx);
    for (auto& d : g_nats) {
        if (d->status == "complete") continue;
        if (d->running.load()) d->pauseReq = true;
        SaveSidecar(d);
    }
}

} // namespace Downloader
