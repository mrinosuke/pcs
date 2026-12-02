#include "AdBlock.h"
#include <windows.h>
#include <atomic>
#include <thread>

#ifdef PCS_ADBLOCK
#include "adblock/pcstation_adblock.h"
#endif

namespace AdBlock {
namespace {

std::atomic<bool> g_started{ false };
std::atomic<bool> g_ready{ false };

#ifdef PCS_ADBLOCK
PcsEngine* g_engine = nullptr;

std::string ExeDir() {
    char path[MAX_PATH] = {};
    if (!::GetModuleFileNameA(nullptr, path, MAX_PATH)) return {};
    std::string p(path);
    size_t slash = p.find_last_of("\\/");
    return slash == std::string::npos ? std::string{} : p.substr(0, slash);
}

bool ReadFile(const std::string& path, std::string& out) {
    HANDLE h = ::CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 64 * 1024 * 1024) {
        ::CloseHandle(h);
        return false;
    }
    out.resize((size_t)size.QuadPart);
    DWORD read = 0;
    bool ok = ::ReadFile(h, out.data(), (DWORD)out.size(), &read, nullptr) && read == out.size();
    ::CloseHandle(h);
    return ok;
}

void Init() {
    std::string dir = ExeDir();
    if (dir.empty()) return;
    std::string lists;
    // Fixed well-known lists first, then any extra .txt the user dropped in.
    const char* known[] = { "easylist.txt", "easyprivacy.txt", "ublock.txt" };
    for (const char* name : known) {
        std::string text;
        if (ReadFile(dir + "\\filters\\" + name, text)) { lists += text; lists += '\n'; }
    }
    WIN32_FIND_DATAA fd{};
    HANDLE find = ::FindFirstFileA((dir + "\\filters\\*.txt").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            bool already = false;
            for (const char* name : known) if (_stricmp(fd.cFileName, name) == 0) already = true;
            if (already || (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            std::string text;
            if (ReadFile(dir + "\\filters\\" + fd.cFileName, text)) { lists += text; lists += '\n'; }
        } while (::FindNextFileA(find, &fd));
        ::FindClose(find);
    }
    if (lists.empty()) return;   // no lists -> engine stays off, browser allows all
    g_engine = pcs_adblock_create(lists.c_str());
    g_ready = g_engine != nullptr;
}
#endif // PCS_ADBLOCK

} // namespace

void InitAsync() {
    if (g_started.exchange(true)) return;
#ifdef PCS_ADBLOCK
    std::thread([] { Init(); }).detach();
#endif
}

bool Ready() { return g_ready.load(); }

bool ShouldBlock(const std::string& url, const std::string& sourceUrl,
                 const std::string& requestType, const std::string& method) {
#ifdef PCS_ADBLOCK
    if (!g_ready.load() || !g_engine) return false;
    return pcs_adblock_check(g_engine, url.c_str(), sourceUrl.c_str(),
                             requestType.c_str(), method.c_str()) == 1;
#else
    (void)url; (void)sourceUrl; (void)requestType; (void)method;
    return false;
#endif
}

std::string CosmeticHideSelectors(const std::string& pageUrl) {
#ifdef PCS_ADBLOCK
    if (!g_ready.load() || !g_engine) return {};
    char* s = pcs_adblock_cosmetic_hide(g_engine, pageUrl.c_str());
    std::string out = s ? s : "";
    pcs_adblock_free_string(s);
    return out;
#else
    (void)pageUrl;
    return {};
#endif
}

std::string CosmeticScript(const std::string& pageUrl) {
#ifdef PCS_ADBLOCK
    if (!g_ready.load() || !g_engine) return {};
    char* s = pcs_adblock_cosmetic_script(g_engine, pageUrl.c_str());
    std::string out = s ? s : "";
    pcs_adblock_free_string(s);
    return out;
#else
    (void)pageUrl;
    return {};
#endif
}

void Shutdown() {
#ifdef PCS_ADBLOCK
    if (g_engine) { pcs_adblock_destroy(g_engine); g_engine = nullptr; }
    g_ready = false;
#endif
}

} // namespace AdBlock
