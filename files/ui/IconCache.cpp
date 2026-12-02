#include "UIInternal.h"
#include "../IconCache.h"
#include "../Config.h"
#include <windows.h>
#include <wininet.h>
#include <d3d11.h>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "../../deps/stb/stb_image.h"

namespace {

struct Entry {
    int state = 0;   // 0 idle, 1 downloading, 2 decoded, 3 ready, 4 failed
    ID3D11ShaderResourceView* srv = nullptr;
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;
};

std::map<std::string, Entry> g_entries;
std::mutex g_mtx;
std::atomic<int> g_inflight{ 0 };

std::string HashName(const std::string& url) {
    unsigned long long h = 1469598103934665603ULL;   // FNV-1a 64
    for (unsigned char c : url) { h ^= c; h *= 1099511628211ULL; }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%016llx", h);
    return buf;
}

std::string CacheFile(const std::string& url) {
    std::string dir = ConfigDir() + "\\iconcache";
    ::CreateDirectoryA(ConfigDir().c_str(), nullptr);
    ::CreateDirectoryA(dir.c_str(), nullptr);
    return dir + "\\" + HashName(url) + ".bin";
}

bool ReadBytes(const std::string& path, std::vector<unsigned char>& out) {
    HANDLE f = ::CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!::GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 4 * 1024 * 1024) {
        ::CloseHandle(f);
        return false;
    }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    bool ok = ::ReadFile(f, out.data(), (DWORD)out.size(), &got, nullptr) && got == (DWORD)out.size();
    ::CloseHandle(f);
    return ok;
}

void WriteBytes(const std::string& path, const std::vector<unsigned char>& data) {
    HANDLE f = ::CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD put = 0;
    ::WriteFile(f, data.data(), (DWORD)data.size(), &put, nullptr);
    ::CloseHandle(f);
}

bool Download(const std::string& url, std::vector<unsigned char>& out) {
    HINTERNET net = ::InternetOpenA("PCStation", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!net) return false;
    DWORD timeout = 9000;
    ::InternetSetOptionA(net, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    ::InternetSetOptionA(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    HINTERNET page = ::InternetOpenUrlA(net, url.c_str(), nullptr, 0,
                                        INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_UI, 0);
    if (!page) { ::InternetCloseHandle(net); return false; }
    bool ok = true;
    char buf[16384];
    DWORD n = 0;
    while (::InternetReadFile(page, buf, sizeof(buf), &n) && n > 0) {
        out.insert(out.end(), buf, buf + n);
        if (out.size() > 4 * 1024 * 1024) { ok = false; break; }
    }
    ::InternetCloseHandle(page);
    ::InternetCloseHandle(net);
    return ok && !out.empty();
}

void Worker(std::string url) {
    std::vector<unsigned char> bytes;
    if (!ReadBytes(CacheFile(url), bytes)) {
        if (Download(url, bytes)) WriteBytes(CacheFile(url), bytes);
    }
    int w = 0, h = 0;
    unsigned char* px = bytes.empty() ? nullptr
        : stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, nullptr, 4);
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        Entry& e = g_entries[url];
        if (px && w > 0 && h > 0) {
            e.rgba.assign(px, px + (size_t)w * h * 4);
            e.w = w;
            e.h = h;
            e.state = 2;
        } else {
            e.state = 4;
        }
    }
    if (px) stbi_image_free(px);
    g_inflight--;
}

ID3D11ShaderResourceView* Upload(Entry& e) {
    ID3D11Device* device = GetD3D11Device();
    if (!device || e.rgba.empty()) return nullptr;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)e.w;
    desc.Height = (UINT)e.h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = e.rgba.data();
    initData.SysMemPitch = (UINT)(e.w * 4);
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, &initData, &tex)) || !tex) return nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    ID3D11ShaderResourceView* srv = nullptr;
    HRESULT hr = device->CreateShaderResourceView(tex, &srvDesc, &srv);
    tex->Release();
    if (FAILED(hr) || !srv) return nullptr;
    e.srv = srv;
    e.state = 3;
    e.rgba.clear();
    e.rgba.shrink_to_fit();
    return srv;
}

} // namespace

namespace IconCache {

ID3D11ShaderResourceView* Get(const std::string& url, float* aspectOut) {
    if (url.empty()) return nullptr;
    std::lock_guard<std::mutex> lk(g_mtx);
    Entry& e = g_entries[url];
    if (e.state == 3) {
        if (aspectOut && e.h > 0) *aspectOut = (float)e.w / (float)e.h;
        return e.srv;
    }
    if (e.state == 2) {
        ID3D11ShaderResourceView* srv = Upload(e);
        if (srv && aspectOut && e.h > 0) *aspectOut = (float)e.w / (float)e.h;
        return srv;
    }
    if (e.state == 0) {
        if (g_inflight.load() < 6) {
            e.state = 1;
            g_inflight++;
            std::thread(Worker, url).detach();
        }
    }
    return nullptr;
}

} // namespace IconCache
