#pragma once
#include <string>

struct ID3D11ShaderResourceView;

// ---------------------------------------------------------------------------
// Remote card icons: the optional "icon" field in pcs.json / unofficial.json
// holds an image URL (a site favicon, a Steam header capsule, ...). Icons
// are downloaded once in the background (WinINet), cached on disk in
// %APPDATA%\PCStation\iconcache, decoded with stb_image and kept as D3D11
// textures. Call from the UI thread only; returns nullptr while the icon is
// still loading or when it failed, so callers fall back to drawn art.
// ---------------------------------------------------------------------------
namespace IconCache {

// Texture for `url` (nullptr while loading / on failure). When a texture
// is returned, `aspectOut` (width / height) is set if non-null.
ID3D11ShaderResourceView* Get(const std::string& url, float* aspectOut = nullptr);

} // namespace IconCache
