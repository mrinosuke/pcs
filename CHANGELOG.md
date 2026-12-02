# Changelog

## v6.7 - Source logos in the PCS picker
- The PCS source picker (click a game with several sources) now shows
  each source's logo - the site's favicon, downloaded and cached like
  the card icons - next to the source name; a letter tile stands in
  until the logo arrives.

## v6.6 - libcurl engine + in-page download popup
- Downloads now run on libcurl (https://curl.se) - the real open-source
  transfer engine used across the industry - statically linked with
  Windows' own TLS (Schannel). It replaces the hand-written WinINet
  transfer code; the segmented/pause/resume behaviour stays, and libcurl
  brings proper redirects, retries and proxy support.
- Browser downloads now show a popup ON the web page ("Download started -
  click to view downloads"); clicking it opens the Downloads panel. (The
  app's own toasts render underneath the web view, so they were easy to
  miss - and the Downloads panel itself now correctly hides the web view
  while it is open over the browser.)

## v6.5 - aria2 removed; the built-in engine is THE engine
- The external aria2 engine is gone completely (no aria2c.exe in the
  package, no background process). Every download - panel, link chooser,
  browser - runs on PC Station's own built-in engine: segmented
  multi-connection downloads, pause/resume, resume after restart.
- The Settings "Download engine" row went away with it; the speed-limit
  row now drives the built-in engine. Magnet links need a torrent app;
  the built-in engine does direct (http/https) downloads.

## v6.4 - Built-in download engine (FDM-style)
- PC Station now has its own download engine alongside aria2: segmented
  multi-connection HTTP downloads (up to 8 connections), pause/resume,
  and resume-after-restart via a sidecar state file - the feature set of
  a classic download manager, built in.
- Settings > General > Download engine: Auto / Built-in / aria2. In Auto
  mode, if aria2 does not start within 6 seconds of a download click
  (blocked or missing), the built-in engine takes over automatically and
  says so - a download click can no longer die silently.
- Note: FDM itself is a standalone app; its engine is not published as a
  component other apps can embed (most open-source download managers are
  front-ends for aria2). The built-in engine covers the same ground.

## v6.3 - Chrome backend + Settings Browser tab
- Settings is now tabbed (General | Browser, L1/R1 or click). The Browser
  tab holds: Browser engine, Ad block, Stick sensitivity (web), Scroll
  speed (web), Browser homepage and Restore tabs on open.
- Browser engine can be Chrome: pages and YouTube open in a real Chrome
  app window (own profile in %APPDATA%\PCStation\Chrome), so every site
  opens and downloads are handled by Chrome itself. While the Chrome
  window is in front, the gamepad drives the cursor (left stick = mouse,
  A = click, B = back, Y = reload, right stick/D-pad = scroll,
  Start = close) at the sensitivity set in Settings.
- Official store cards show the stores' real logos (downloaded once,
  drawn brand marks until then).

## v6.2 - Downloads never fail silently
- Every "Download" click (link chooser, Downloads panel, paste) now goes
  through one smart path: aria2 when it is there - QUEUED while the engine
  is still starting instead of failing - and a built-in WinINet fallback
  download (into the Downloads folder, with a saved/failed message) when
  aria2c.exe is missing.
- The Downloads panel says so when it is in built-in mode.
- Magnet links work now: DHT is enabled (it was off) with seeding off.

## v6.1 - Desktop shortcut setting
- New Settings toggle: **Desktop shortcut** - creates a "PC Station"
  shortcut on the Desktop (pointing at the current PCStation.exe, with
  its icon); turning it off removes the shortcut again.

## v6.0 - The big polish
- Settings panel fits again: with the two rows added in v4.15 the list
  overflowed the panel - rows are denser now and the footer carries the
  About line: PC Station v6.0, by MR. INOSUKE, with the engine credits
  (Brave adblock-rust, aria2, WebView2). Exe version info bumped to 6.0.0.

## v5.0 - On-screen keyboard
- A full **on-screen keyboard** for controller users: open it from the
  keyboard button in the library search pill, the browser bar's Keyboard
  button, the Downloads panel's Keyboard button, or the Type name / link /
  icon buttons in the PCS form. D-pad/stick moves, Confirm types, Shift
  latches capitals; Done writes the text back to the field it came from
  (the address-bar entry resolves URLs and searches exactly like typing
  Enter there), Cancel discards.

## v4.15 - Accent colors + start with Windows
- **Accent color** setting: Cyan, Violet, Emerald, Amber, Rose or Sky -
  the whole UI recolors instantly.
- **Start with Windows** setting: adds/removes the HKCU Run entry for
  PCStation.exe.

## v4.14 - Browser history + tab restore
- **History**: the browser records the pages you visit (history.json,
  most recent first); the new History button in the tab bar opens the
  panel - click to revisit, x removes one entry, Clear all wipes it.
- **Tab restore**: the open tabs are saved (tabs.txt) and restored on
  the next browser open, with the page you asked for added as a new tab.

## v4.13 - Downloads, round two
- **Pause all / Resume all** buttons in the Downloads panel.
- New downloads auto-retry (aria2 max-tries 5) instead of dying on a
  flaky connection, and the panel's stats line shows how much has been
  downloaded in total.

## v4.12 - Library search + favorites filter
- A **search box** in the top bar filters the game ribbon as you type.
- A **Favorites chip** next to it narrows the ribbon to your favorite
  games only. Both combine with the existing sort modes.

## v4.11 - Signed by MR. INOSUKE
- PCStation.exe is now **Authenticode-signed** with the developer
  certificate of **MR. INOSUKE** (self-signed, valid to 2031, timestamped),
  and the exe's own version info names MR. INOSUKE as the company.
- The release zip ships `MR_INOSUKE.cer` + `install-cert.bat`: run the
  .bat once as Administrator on a PC and Windows trusts the publisher -
  the "unknown developer" warning goes away there and dialogs show
  MR. INOSUKE as the publisher. (On PCs without the certificate, and for
  SmartScreen reputation on fresh downloads, only a CA-issued certificate
  helps - a self-signed one cannot provide that.)
- Builds sign automatically when a certificate is configured
  (-DPCS_SIGN_PFX=...); the private key never ships in the zip.

## v4.10 - Card icons from JSON
- The card files grew an optional **"icon"** field: an image URL (a site
  favicon, a Steam header capsule - PNG or JPEG). PC Station downloads it
  once in the background, caches it in %APPDATA%\PCStation\iconcache and
  draws the real picture on Unofficial rows and PCS cards; cards without an
  icon (or while it loads) keep the drawn tile/monogram.
- The shipped pcs.json / unofficial.json now carry icon URLs (Steam header
  art for the games, favicons for the sites), and EA SPORTS FC 25 links
  straight to its Steam app page.
- The in-app "Add New Game" form gained an optional Icon Image URL field,
  and saving a card no longer drops the icon field of existing cards.

## v4.9.0 - Favorites, bookmarks, zoom + download controls (2026-12-01)

- **Favorites**: every game gets a Favorite hero button - favorites are
  pinned ahead of the other games in the ribbon (inside the current sort),
  wear a gold star on their tile and a Favorite chip in the hero.
- **Browser bookmarks**: Save Page / Saved on the tab row bookmarks the
  current page (stored in bookmarks.json); the Bookmarks panel opens any
  saved page in the current tab or removes it. B closes the panel.
- **Browser zoom**: Zoom - / percentage / Zoom + on the tab row (25%-300%,
  per tab; click the percentage to reset to 100%).
- **Download speed limit**: new Settings row - Unlimited / 1 / 2 / 5 / 10 /
  20 / 50 MB/s, applied to the aria2 engine live and remembered.
- **Downloads panel**: free disk space in the status line, a queued-for-
  engine count, an **Open folder** button and a **Clear done** button.

## v4.8.1 - Release packaging (2026-12-01)

- **Every build now produces `output/win_release.zip`** automatically
  (CMake POST_BUILD): the runnable release at the zip root - PCStation.exe,
  WebView2Loader.dll, aria2c.exe, filters/, pcs.json, unofficial.json,
  docs - plus the full source tree under `source/`.
- **The JSON files beside the exe are the live ones**: pcs.json /
  unofficial.json next to PCStation.exe now take priority over the
  %APPDATA% copies, so hand-editing the files in the release folder works
  directly (the hub also saves back to the same file). %APPDATA% remains
  the fallback when no JSON sits beside the exe.

## v4.8.0 - Full browser + download fixes (2026-12-01)

- **Full browser bar**: an editable **address bar** (click it, type a URL
  or a search, Enter goes - plain words search Google), a **Forward**
  button next to Back, on top of the tab strip from v4.7.
- **Downloads fixed**: browser downloads could silently vanish when the
  aria2 engine was still starting. Now a clicked file is **queued** and
  starts automatically when the engine is ready (the engine start itself
  is retried if the first attempt fails), the Downloads panel queues the
  same way instead of erroring, and if aria2c.exe is missing entirely the
  browser downloads the file itself into the Windows Downloads folder and
  reports "Download saved" / "Download failed" - never silence.

## v4.7.1 - Hotfix (2026-12-01)

- Fixed "libunwind.dll was not found" on startup: the LLVM-MinGW build now
  links fully static like the GCC build (no runtime DLLs needed).

## v4.7.0 - Browser tabs + browser downloads (2026-12-01)

- **Real browser tabs**: the built-in browser is now multi-tab like Chrome.
  A tab strip sits under the browser bar (page titles, favicon dots, close
  buttons, a **+** new-tab button). Links that try to open a new window
  (target=_blank, popups) are captured and open as **new tabs inside
  PC Station** - pages no longer escape to another browser.
- Controller: **L1/R1 switch tabs** (on YouTube they keep their -10s/+10s
  seek job); mouse users click tabs directly.
- **Downloads like a real browser**: when a page starts a file download,
  the file is handed to the aria2 Downloads panel automatically - progress
  bar, live speed graph, MB/s and ETA - with a toast and a **Downloads (n)**
  button right in the browser bar. If the engine is still starting, the
  browser downloads the file itself so nothing is lost.
- Downloads panel can now be opened on top of the browser and closed back
  into it.

## v4.6.0 - PCS sources + store icons (2026-12-01)

- **PCS games now carry per-source links** (`links` in pcs.json): clicking
  a game with several sources (Steam, Epic, Battle.net, official site)
  opens a picker, and the chosen page opens **in the built-in browser**
  with Brave AdBlock on. Single-source games open directly.
- **Store icons**: Official store cards got proper brand marks (Steam ring,
  EPIC / GOG / EA tiles, Xbox ring-and-X, Ubisoft rings), and Unofficial
  cards got monogram icon tiles.
- pcs.json files created by older versions are refreshed once to the new
  defaults (only when they contain no `links` yet); your own edits with
  links are never touched. Add your own sources any time - see README.

## v4.5.0 - Downloads, powered by the aria2 engine (2026-12-01)
- NEW Downloads panel (button in the top bar, with a live badge showing how
  many downloads are running). Downloads run on **aria2 1.37.0** - the
  open-source download engine (GPL) that most open-source download managers
  are built on - shipped as the official `aria2c.exe` next to PCStation.exe
  and driven through its JSON-RPC API. Nothing hand-rolled.
- Segmented multi-connection downloading (16 connections per file), pause /
  resume, and session saving: quit PC Station mid-download and it continues
  next launch. Files land in your Windows Downloads folder.
- The panel shows a live speed graph, current MB/s, per-file progress with
  downloaded/total, speed and time remaining, plus Pause / Resume / Remove /
  Open / Folder actions. Controller friendly (Confirm = pause/resume/open,
  Y = remove). Add links by typing, or with Paste & Add (clipboard).
- The Add Game link dialog gains a third choice: **Download** - send a file
  link straight to the downloader instead of opening it.
- Verified end-to-end against a local test server: add, active state with
  real speeds, pause (progress halts), resume, completion with exact byte
  counts, remove - all through the same RPC calls the app makes.

## v4.4.0 - Add Game hub (2026-12-01)
- "Add Game" is now a hub with four tabs:
  - **Local** - games found on this PC: Desktop shortcuts are resolved to
    their real .exe and the whole Steam library is read from Steam's own
    manifests (launches via steam://). One click adds. The classic manual
    Browse / type-a-path form is still there.
  - **Official** - store cards: Steam, Epic Games, GOG, Xbox, EA, Ubisoft.
  - **Unofficial** - website cards from `unofficial.json`.
  - **PCS** - popular games (GTA V, RDR 2, Elden Ring, ...) from `pcs.json`,
    plus an "Add New Game" form that writes new entries into pcs.json.
- `unofficial.json` and `pcs.json` live in %APPDATA%\\PCStation (starter
  copies ship next to the exe) - add, remove or edit cards with any text
  editor; the hub reloads them every time it opens.
- Opening any link asks first: **Built-in Browser (recommended, Brave
  AdBlock)** or Chrome - and the browser bar now titles itself by the site
  you are on, with Home returning to the page you opened.

## v4.3.0 - REAL Brave adblock engine (2026-12-01)
- The hand-rolled blocklist and auto-skip script from v4.2 are GONE. Ad
  blocking is now done by Brave's own open-source engine, adblock-rust
  v0.13.6 (github.com/brave/adblock-rust, MPL-2.0), compiled from source and
  linked into PCStation.exe through a thin Rust FFI shim
  (files/adblock-ffi/, prebuilt lib in files/adblock/).
- Every request in the embedded browser is checked by the engine against
  real filter lists shipped in the filters/ folder next to the exe:
  EasyList + EasyPrivacy + uBlock filters (~200k rules). Drop any extra
  ABP-syntax .txt list into filters/ and it is loaded too.
- The engine's cosmetic filtering is applied per page: its hide selectors
  (468 rules match youtube.com alone) are injected as CSS and its
  scriptlets (##+js rules) are executed - the same two layers Brave uses.
- Verified with a native test harness against the bundled lists: ad calls
  (doubleclick, google-analytics, tag manager, youtube pagead) blocked;
  video streams (googlevideo.com), thumbnails, player JS and fonts allowed.
- Settings toggle renamed in the bar readout: "Brave AdBlock ON".

## v4.2.0 - Brave-style Ad Block "Shield" (2026-12-01)
- The embedded YouTube browser now blocks ads like Brave Shields:
  network requests to 40+ ad/tracker domains (DoubleClick, Google AdSense /
  googlesyndication, google-analytics, IMA SDK, Taboola, Outbrain, Criteo...)
  and YouTube's own ad endpoints (/pagead/, /api/stats/ads, /ptracking) are
  redirected to about:blank before they load.
- An injected page script hides ad slots, banners and promo renderers, and
  auto-skips video ads: mute + fast-forward + Skip-button click the moment an
  ad appears, then restores sound and speed for the real video.
- New Settings toggle "Ad block - YouTube" (ON by default, saved in
  settings.cfg as adBlock). The browser bar shows "Shield ON (ads blocked)".
- Honest limit: YouTube sometimes stitches ads into the video stream itself
  server-side; those can't be blocked by any browser, but the auto-skip
  layer still fast-forwards through most of them.

## v4.1.0 — YouTube inside the app (2026-12-01)
- YouTube now opens INSIDE PC Station: an embedded WebView2 browser fills the
  window under a slim in-app bar (Back / Home / Reload / Close). No external
  window. Full controller control: left stick = mouse cursor, A = click,
  right stick = scroll, D-pad scroll/nudge, X = play/pause, Y = search,
  L1/R1 = -/+10 s, B = back, Start = close. Sign-in persists
  (%APPDATA%\\PCStation\\WebView2). WebView2Loader.dll ships next to the exe;
  if the DLL or the WebView2 Runtime is missing, YouTube automatically falls
  back to the Chrome app window from v4.0.
- Top bar: removed the long glass strip behind the pills (feedback) - pills,
  controller chip and clock float on the background.
- Bottom button-hint legend: smaller and more transparent (feedback).

## v4.0.0 — PC Station (2026-12-01)

Rebrand and feature release, based on DS4 Launcher / "Input Home" v3.

### Added
- PC Station branding everywhere: exe name (PCStation.exe), window title,
  version info, config folder (%APPDATA%\PCStation, with automatic migration
  from %APPDATA%\Input), README and build scripts.
- New app icon + boot logo generated from the supplied PCS artwork
  (transparent, multi-size .ico: 16–256 px; icon/logo.png included).
- Native XInput input path for Xbox controllers (runtime-loaded
  xinput1_4 / 1_3 / 9_1_0), with XInput rumble including timed stop.
- Clickable controller selector in the top bar: dropdown listing all
  connected controllers (family, XInput tag, selected / in-use state),
  mouse + gamepad + keyboard operable; count badge on the chip.
- Built-in YouTube entry: exactly one, pinned first, not removable;
  launches YouTube in a Chrome app window (registry + standard path
  detection), with default-browser fallback and an "In Browser" button.
- Boot loading bar; date next to the clock; glass top-bar strip.

### Changed
- Sound design pass: all 14 synthesized effects reworked (bell partials,
  softer error/back, new C-major boot chime, launch chord hit).
- SDL pads that duplicate an XInput Xbox pad are no longer double-counted;
  SDL's HIDAPI Xbox path is disabled so SDL cannot fight XInput.
- The on-screen pad name / glyph family now follow the pad that actually
  produced input (previously always the first pad), or the user's manual
  selection when one is set.
- Triggers (LT/RT) now also work as L1/R1 for sorting on gamepads.

### Fixed
- Xbox controllers not responding at all in the launcher UI (v3 relied
  solely on SDL_GameController).
- Controller chip was display-only; it is now a working control.

## v4.0.1 — UI tweak (2026-12-01, feedback)
- Removed the long glass strip behind the top bar (pills, controller chip and
  clock/date stay, floating directly on the background as before).
- Bottom button-hint legend made smaller (38 px bar, smaller glyphs/caps)
  and more transparent (~half the background opacity, softer text).
