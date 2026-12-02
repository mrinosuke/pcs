#pragma once
#include <string>
#include <vector>
#include <cstdint>

// ---------------------------------------------------------------------------
// Download engine: PC Station's own, built in (since v6.5). Segmented
// multi-connection HTTP downloads on libcurl: pause/resume, a live speed
// graph, and resume-after-restart via a sidecar state file next to each
// partial download (libcurl). No external engine process is involved.
// ---------------------------------------------------------------------------

struct DlItem {
    std::string gid;
    std::string name;      // file name (falls back to the URL tail)
    std::string dir;
    std::string path;      // full file path once known
    std::string status;    // active / waiting / paused / complete / error / removed
    std::string error;
    int64_t total = 0;     // bytes (0 = unknown)
    int64_t done = 0;      // bytes
    int64_t speed = 0;     // bytes per second (this item)
};

namespace Downloader {

void InitAsync();              // pick the downloads folder, restore paused downloads
bool EnginePresent();          // always true (built-in engine)
bool EngineReady();
std::string EngineVersion();   // e.g. "1.37.0"

bool AddUrl(const std::string& url);
// One entry point for every "Download" click in the app:
//   0 = download started, -1 = rejected (empty URL or a magnet link).
int DownloadSmart(const std::string& url);
// Built-in fallback results, drained by the UI into toasts.
bool ConsumeFallbackEvent(std::string& text, int& kind);
// Starts a download right away (browser downloads use this).
void QueueUrl(const std::string& url);
int PendingCount();
void Pause(const std::string& gid);
void PauseAll();
void ResumeAll();
long long SessionBytes();   // bytes downloaded across the current list
int SessionDone();          // completed downloads in the current list
void Resume(const std::string& gid);
void Remove(const std::string& gid);
void Shutdown();               // save session, stop the engine

void SetSpeedLimitMB(int mb);  // 0 = unlimited; stored and (re)applied when the engine is up
void ClearFinished();          // drop completed / error entries from the list
double FreeSpaceGB();          // free space on the downloads drive (-1 = unknown)
void Poll();                   // full refresh (items + speed history)
void PollLight();              // badge-only refresh (global stats)
const std::vector<DlItem>& Items();
int ActiveCount();
int64_t TotalSpeed();                          // bytes/sec, all active items
const std::vector<float>& SpeedHistory();      // MB/s samples, oldest first
std::string DownloadDir();

} // namespace Downloader
