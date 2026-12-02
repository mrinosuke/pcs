#pragma once
#include <string>

// ---------------------------------------------------------------------------
// Embedded browser (Microsoft Edge WebView2) hosted INSIDE the launcher
// window - this is how YouTube and web links open "within" PC Station
// instead of in an external Chrome window. The WebView2 loader DLL is loaded
// at runtime from next to the exe (WebView2Loader.dll, shipped in the
// package); page rendering uses the WebView2 Runtime that ships with
// Windows 11 / Microsoft Edge.
//
// TABS (v4.7): the browser is multi-tab like a real browser. Links that try
// to open a new window (target=_blank, popups) are captured and opened as
// new tabs inside PC Station instead of escaping to another browser.
//
// DOWNLOADS (v4.7): when a page starts a file download, the file is handed
// to the aria2-powered Downloads panel (see Downloader.h) with progress,
// speed graph and ETA, exactly like a browser's download shelf - watch for
// ConsumeDownloadEvent() notifications.
//
// If the loader DLL or runtime is missing, Open() reports it (LoaderPresent()
// == false for the DLL, Failed() == true when the runtime is absent) and the
// caller falls back to opening the page in Chrome, so links always open.
// ---------------------------------------------------------------------------
namespace Browser {

// True when WebView2Loader.dll was found next to the exe and loaded.
bool LoaderPresent();

// Start (or reuse) the embedded browser and navigate the current tab to
// `url`. userDataDir keeps cookies / sign-in between runs. Returns false
// only when the loader DLL is missing; runtime problems arrive
// asynchronously -> Failed().
bool Open(void* hwnd, const std::string& url, const std::string& userDataDir);

// Hide the browser and stop playback/audio (tabs are kept for next time).
void Close();

bool IsOpen();        // Open() was called and Close() was not
bool IsReady();       // the active tab's web view exists and can be navigated
bool Failed();        // async creation failed (e.g. no WebView2 Runtime)
void ClearFailed();

// Position the active tab's web view inside the parent window.
void SetBounds(int x, int y, int w, int h);

void Navigate(const std::string& url);
void GoHome();                        // back to the URL the browser was opened with
std::string CurrentUrl();             // the page currently shown ("" if none)
void GoBack();
void GoForward();
void ZoomStep(int dir);   // +1 zoom in, -1 out (x1.25 steps, 25%..300%)
int ZoomPercent();        // current zoom of the active tab (100 = normal)
void ZoomReset();         // back to 100%
void Reload();
void Focus();

// --- tabs ---
int  TabCount();
int  ActiveTab();
void SwitchTab(int index);
void NewTab(const std::string& url);  // "" opens the start page
void CloseTab(int index);             // closing the last tab closes the browser
std::string TabTitle(int index);      // page title ("" while unknown)
std::string TabUrl(int index);

// Pop one pending browser-download notification. `kind` says what happened:
//   0 = downloading in the aria2 panel      1 = queued (engine starting)
//   2 = browser is downloading it itself    3 = browser download saved
//   4 = browser download failed
bool ConsumeDownloadEvent(std::string& label, int& kind);

// Send a single key to the page as real keyboard input (YouTube shortcuts:
// 'k' play/pause, 'j'/'l' -/+10s, '/' search box, 'f' fullscreen, 'm' mute).
void SendChar(char c);
void SendVirtualKey(unsigned short vk);

void Shutdown();

// Ad blocking for the embedded browser, ON by default, powered by Brave's
// open-source adblock-rust engine (see AdBlock.h): network requests are
// checked against the filter lists by the engine itself, and the engine's
// cosmetic rules (hide selectors + scriptlets) are applied per page.
// SetAdBlockEnabled is wired to the Settings toggle and the saved config.
void SetAdBlockEnabled(bool enabled);

// Chrome backend mode (Settings > Browser > Browser engine): pages open in
// a real Chrome app window instead of the embedded WebView2, with a gamepad
// cursor thread while that window is in front. Downloads and site
// compatibility are then Chrome's own.
void SetChromeBackend(bool on);
bool ChromeBackend();
bool OpenChrome(const std::string& url);
bool ChromeActive();
void CloseChrome();
void SetChromeSens(float stick, float scroll);
void SetRestoreTabs(bool on);   // built-in browser: reopen last session's tabs
void RequestOpenDownloads();        // a page asked to show the Downloads panel
bool ConsumeOpenDownloadsRequest();
void SetVisible(bool visible);      // show/hide the web view (app overlays draw above it)
bool AdBlockEnabled();

} // namespace Browser
