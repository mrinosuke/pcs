#pragma once
#include <string>

// ---------------------------------------------------------------------------
// Brave adblock engine wrapper (adblock-rust, MPL-2.0, via the FFI shim in
// files/adblock-ffi/). Filter lists are plain Adblock Plus text files loaded
// from the "filters" folder next to PCStation.exe (easylist.txt,
// easyprivacy.txt, ublock.txt ship with the app; users can drop in more
// .txt lists). When the prebuilt engine library is not linked, or no lists
// are found, every call is a safe no-op and the browser simply allows all.
// ---------------------------------------------------------------------------
namespace AdBlock {

// Loads the filter lists and builds the engine on a background thread.
void InitAsync();
bool Ready();

// Network layer: should this request be blocked?
bool ShouldBlock(const std::string& url, const std::string& sourceUrl,
                 const std::string& requestType, const std::string& method);

// Cosmetic layer: CSS selectors to hide + scriptlets to inject on a page.
std::string CosmeticHideSelectors(const std::string& pageUrl);
std::string CosmeticScript(const std::string& pageUrl);

void Shutdown();

} // namespace AdBlock
