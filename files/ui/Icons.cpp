#include "UIInternal.h"
#include <shellapi.h>
#include <map>

// Game icon extraction (from the .exe / .lnk) -> D3D11 textures, plus a dominant
// "accent" color per game and the drawing of a game's tile art.

namespace ui {
namespace {

struct CachedIcon {
    ID3D11ShaderResourceView* srv = nullptr;
    int width = 0, height = 0;
    bool attempted = false;
    ImVec4 accent = ImVec4(0, 0.44f, 0.91f, 1);
    bool hasAccent = false;
};
std::map<std::string, CachedIcon> g_cache;

float g_logoAspect = 1.88f;

static ID3D11ShaderResourceView* CreateTextureFromHICON(HICON hIcon, ID3D11Device* device, int* outW, int* outH, ImVec4* outAccent, bool* outHasAccent, bool trimTransparent = false) {
    if (!hIcon || !device) return nullptr;

    ICONINFO ii = {};
    if (!::GetIconInfo(hIcon, &ii)) return nullptr;

    BITMAP bmp = {};
    HBITMAP targetBmp = ii.hbmColor ? ii.hbmColor : ii.hbmMask;
    if (!targetBmp || ::GetObjectW(targetBmp, sizeof(bmp), &bmp) == 0) {
        if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
        if (ii.hbmMask)  ::DeleteObject(ii.hbmMask);
        return nullptr;
    }

    int w = bmp.bmWidth;
    int h = ii.hbmColor ? bmp.bmHeight : (bmp.bmHeight / 2);
    if (w <= 0 || h <= 0 || w > 512 || h > 512) {
        if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
        if (ii.hbmMask)  ::DeleteObject(ii.hbmMask);
        return nullptr;
    }

    std::vector<uint32_t> pixels((size_t)w * (size_t)h, 0);
    HDC hdc = ::GetDC(nullptr);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    bool gotColor = ii.hbmColor &&
        ::GetDIBits(hdc, ii.hbmColor, 0, (UINT)h, pixels.data(), &bmi, DIB_RGB_COLORS) != 0;

    bool hasAlpha = false;
    if (gotColor) {
        for (uint32_t px : pixels) {
            if ((px & 0xFF000000u) != 0) { hasAlpha = true; break; }
        }
        if (!hasAlpha && ii.hbmMask) {
            std::vector<uint32_t> mask((size_t)w * (size_t)h, 0);
            if (::GetDIBits(hdc, ii.hbmMask, 0, (UINT)h, mask.data(), &bmi, DIB_RGB_COLORS)) {
                for (size_t i = 0; i < pixels.size(); ++i) {
                    bool transparent = (mask[i] & 0x00FFFFFFu) != 0;
                    pixels[i] = (pixels[i] & 0x00FFFFFFu) | (transparent ? 0x00000000u : 0xFF000000u);
                }
            } else {
                for (uint32_t& px : pixels) px |= 0xFF000000u;
            }
        }
    }

    ::ReleaseDC(nullptr, hdc);
    if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
    if (ii.hbmMask)  ::DeleteObject(ii.hbmMask);

    if (!gotColor) return nullptr;

    // BGRA -> RGBA
    for (uint32_t& px : pixels) {
        uint32_t b = (px & 0x000000FFu);
        uint32_t g = (px & 0x0000FF00u);
        uint32_t r = (px & 0x00FF0000u) >> 16;
        uint32_t a = (px & 0xFF000000u);
        px = a | (b << 16) | g | r;
    }

    // Dominant "accent" color of the icon (used for glows and the background tint)
    {
        double sr = 0, sg = 0, sb = 0, sw = 0;
        for (uint32_t px : pixels) {
            uint32_t a = px >> 24;
            if (a < 128) continue;
            double r = (px & 0xFF), g = ((px >> 8) & 0xFF), b = ((px >> 16) & 0xFF);
            double mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
            double sat = (mx - mn) / 255.0;
            double lum = (r + g + b) / 765.0;
            double wgt = 0.15 + sat * sat * 2.0;
            if (lum > 0.92 || lum < 0.06) wgt *= 0.15;
            sr += r * wgt; sg += g * wgt; sb += b * wgt; sw += wgt;
        }
        if (sw > 0.0 && outAccent && outHasAccent) {
            float r = (float)(sr / sw / 255.0), g = (float)(sg / sw / 255.0), b = (float)(sb / sw / 255.0);
            float mx = std::max(r, std::max(g, b));
            if (mx > 0.01f && mx < 0.75f) { float k = std::min(3.0f, 0.75f / mx); r *= k; g *= k; b *= k; }
            *outAccent = ImVec4(std::min(r, 1.0f), std::min(g, 1.0f), std::min(b, 1.0f), 1.0f);
            *outHasAccent = true;
        }
    }

    // Optional crop of fully transparent borders (used for the wide PC Station
    // logo inside the square icon, so the splash can draw it at true aspect).
    if (trimTransparent) {
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (int yy = 0; yy < h; ++yy)
            for (int xx = 0; xx < w; ++xx)
                if ((pixels[(size_t)yy * w + xx] >> 24) > 8) {
                    if (xx < x0) x0 = xx; if (xx > x1) x1 = xx;
                    if (yy < y0) y0 = yy; if (yy > y1) y1 = yy;
                }
        if (x1 > x0 && y1 > y0 && (x0 > 0 || y0 > 0 || x1 < w - 1 || y1 < h - 1)) {
            std::vector<uint32_t> cropped((size_t)(x1 - x0 + 1) * (size_t)(y1 - y0 + 1), 0);
            for (int yy = y0; yy <= y1; ++yy)
                for (int xx = x0; xx <= x1; ++xx)
                    cropped[(size_t)(yy - y0) * (x1 - x0 + 1) + (xx - x0)] = pixels[(size_t)yy * w + xx];
            pixels.swap(cropped);
            w = x1 - x0 + 1; h = y1 - y0 + 1;
        }
    }

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)w;
    desc.Height = (UINT)h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = pixels.data();
    initData.SysMemPitch = (UINT)(w * 4);

    ID3D11Texture2D* tex = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, &initData, &tex)) || !tex) return nullptr;

    ID3D11ShaderResourceView* srv = nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    HRESULT hr = device->CreateShaderResourceView(tex, &srvDesc, &srv);
    tex->Release();

    if (FAILED(hr)) return nullptr;
    if (outW) *outW = w;
    if (outH) *outH = h;
    return srv;
}


CachedIcon& Entry(const std::string& exePath) {
    CachedIcon& e = g_cache[exePath];
    if (e.attempted) return e;
    e.attempted = true;

    ID3D11Device* device = GetD3D11Device();
    if (!device || exePath.empty()) return e;
    if (IsYouTube(GameEntry{ "", exePath, 0, 0 })) return e;   // built-in entry: art is drawn, no file icon

    int wlen = ::MultiByteToWideChar(CP_ACP, 0, exePath.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return e;
    std::wstring wpath((size_t)wlen, L'\0');
    ::MultiByteToWideChar(CP_ACP, 0, exePath.c_str(), -1, wpath.data(), wlen);

    HICON hIcon = nullptr;
    UINT iconId = 0;
    if (::PrivateExtractIconsW(wpath.c_str(), 0, 128, 128, &hIcon, &iconId, 1, 0) == 0 || !hIcon) {
        SHFILEINFOW sfi = {};
        if (::SHGetFileInfoW(wpath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON))
            hIcon = sfi.hIcon;
    }
    if (hIcon) {
        e.srv = CreateTextureFromHICON(hIcon, device, &e.width, &e.height, &e.accent, &e.hasAccent);
        ::DestroyIcon(hIcon);
    }
    return e;
}

unsigned NameHash(const std::string& s) {
    unsigned h = 2166136261u;
    for (unsigned char ch : s) h = (h ^ ch) * 16777619u;
    return h;
}

} // namespace

ID3D11ShaderResourceView* GetIconTexture(const std::string& exePath) { return Entry(exePath).srv; }

ImVec4 GameAccent(const GameEntry& g) {
    if (IsYouTube(g)) return ImVec4(0.96f, 0.10f, 0.16f, 1.0f);
    CachedIcon& e = Entry(g.exePath);
    if (e.hasAccent) return e.accent;
    float h = (NameHash(g.name) % 360) / 360.0f;
    float r, gg, b;
    ImGui::ColorConvertHSVtoRGB(h, 0.70f, 0.85f, r, gg, b);
    return ImVec4(r, gg, b, 1.0f);
}

void DrawGameArt(ImDrawList* dl, const GameEntry& g, ImVec2 mn, ImVec2 mx, float round, float alpha) {
    if (IsYouTube(g)) {
        // Built-in YouTube art: red tile, white play pill, wordmark.
        float w = mx.x - mn.x, h = mx.y - mn.y;
        dl->AddRectFilled(mn, mx, IM_COL32(196, 12, 24, (int)(255 * alpha)), round);
        dl->AddRectFilled(ImVec2(mn.x, mn.y + h * 0.55f), mx, IM_COL32(120, 4, 14, (int)(150 * alpha)),
                          round, ImDrawFlags_RoundCornersBottom);
        ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f - h * 0.07f);
        float pw = w * 0.52f, ph = pw * 0.70f;
        dl->AddRectFilled(ImVec2(c.x - pw * 0.5f, c.y - ph * 0.5f), ImVec2(c.x + pw * 0.5f, c.y + ph * 0.5f),
                          IM_COL32(255, 255, 255, (int)(255 * alpha)), ph * 0.28f);
        float ts = ph * 0.26f;
        dl->AddTriangleFilled(ImVec2(c.x - ts * 0.55f, c.y - ts), ImVec2(c.x - ts * 0.55f, c.y + ts),
                              ImVec2(c.x + ts * 0.85f, c.y), IM_COL32(230, 20, 35, (int)(255 * alpha)));
        TextCenter(dl, fBold, w * 0.155f, ImVec2(c.x, mx.y - h * 0.155f),
                   IM_COL32(255, 255, 255, (int)(255 * alpha)), "YouTube");
        dl->AddRect(mn, mx, IM_COL32(255, 190, 190, (int)(70 * alpha)), round, 0, 1.2f);
        return;
    }
    ImVec4 ac = GameAccent(g);
    ImU32 base = Col(Mix(ac, ImVec4(0.03f, 0.05f, 0.10f, 1.0f), 0.45f), alpha);
    dl->AddRectFilled(mn, mx, base, round);
    // darker lower half gives depth
    dl->AddRectFilled(ImVec2(mn.x, (mn.y + mx.y) * 0.5f), mx, IM_COL32(6, 10, 22, (int)(120 * alpha)),
                      round, ImDrawFlags_RoundCornersBottom);

    float w = mx.x - mn.x;
    ID3D11ShaderResourceView* tex = Entry(g.exePath).srv;
    if (tex) {
        float pad = w * 0.17f;
        dl->AddImageRounded((ImTextureID)tex, ImVec2(mn.x + pad, mn.y + pad), ImVec2(mx.x - pad, mx.y - pad),
                            ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(255 * alpha)), round * 0.4f);
    } else {
        std::string initials;
        if (!g.name.empty()) initials += (char)std::toupper((unsigned char)g.name[0]);
        size_t sp = g.name.find(' ');
        if (sp != std::string::npos && sp + 1 < g.name.size())
            initials += (char)std::toupper((unsigned char)g.name[sp + 1]);
        ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
        dl->AddCircleFilled(c, w * 0.27f, IM_COL32(8, 14, 30, (int)(200 * alpha)), 32);
        TextCenter(dl, fBold, w * 0.26f, c, IM_COL32(240, 248, 255, (int)(255 * alpha)), initials.c_str());
    }
    dl->AddRect(mn, mx, IM_COL32(190, 215, 255, (int)(70 * alpha)), round, 0, 1.2f);
}

ID3D11ShaderResourceView* LoadLogoTexture(HINSTANCE hInst) {
    ID3D11Device* device = GetD3D11Device();
    if (!device) return nullptr;
    HICON icon = (HICON)::LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR);   // IDI_APPICON
    if (!icon) return nullptr;
    int w = 0, h = 0;
    ID3D11ShaderResourceView* srv = CreateTextureFromHICON(icon, device, &w, &h, nullptr, nullptr, true);
    ::DestroyIcon(icon);
    if (srv && w > 0 && h > 0) g_logoAspect = (float)w / (float)h;
    return srv;
}

float LogoAspect() { return g_logoAspect; }

void ReleaseIcons() {
    for (auto& kv : g_cache) {
        if (kv.second.srv) { kv.second.srv->Release(); kv.second.srv = nullptr; }
    }
    g_cache.clear();
}

} // namespace ui
