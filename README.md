# PC Station — Play • Work • Create

An animated, console-style **game launcher / home screen** for Windows, rebuilt
from the old "Input Home" (DS4 Launcher v3) codebase and rebranded end to end:
new name, new logo, new icon, new boot splash.

**PCStation.exe** — one static executable, no drivers, no extra DLLs, no install.

## What's new in v6.0

- **Signed by MR. INOSUKE** - the exe carries a developer signature;
  run `install-cert.bat` once (as Administrator) and Windows shows
  MR. INOSUKE as a known publisher instead of "unknown developer".
- **Library search + Favorites filter** in the top bar.
- **On-screen keyboard** - type with the controller anywhere text is
  needed (search, address bar, download links, the PCS form).
- **Browser history panel** and **tab restore** across restarts.
- **Downloads**: Pause all / Resume all, automatic retries, session
  totals. **Settings**: six accent colors, Start with Windows.
- **Card icons**: `pcs.json` / `unofficial.json` cards can carry an
  `"icon"` image URL that is downloaded once, cached, and drawn on the
  card (Steam header art, site favicons, ...).

## What's new in v4.0

- **Full PC Station rebrand** — name, window title, app icon (taskbar / Explorer /
  Alt-Tab), boot-splash logo and wordmark all use the new PCS artwork you supplied.
  Your old library and settings are migrated automatically from
  `%APPDATA%\Input\` to `%APPDATA%\PCStation\` on first run.
- **Xbox controllers fixed** — Xbox pads are now read through the **native
  Windows XInput API** instead of only through SDL's game-controller layer
  (the old path silently failed for many Xbox One / Series / 360 pads).
  PlayStation, Switch and generic DirectInput pads still come through SDL2,
  and a pad visible through both paths is de-duplicated automatically.
- **Clickable controller selector** — the controller chip at the top-right shows
  the active controller. Click it (or navigate to it with the pad and press
  Confirm) to open a list of every connected controller and pick which one is
  primary. A badge shows how many controllers are connected. Your pick stays
  primary — name, button glyphs and rumble all follow it — until it disconnects.
  Navigation input from other pads still works, so you can never lock yourself out.
- **Built-in YouTube, inside the app** — exactly one YouTube entry, always
  pinned as the first tile. It can't be removed or duplicated. Opening it loads
  the real youtube.com **inside the PC Station window** (embedded Microsoft
  Edge WebView2) — no other window opens, and you control everything with the
  controller: left stick moves the mouse cursor, **A** clicks, right stick
  scrolls, **X** play/pause, **Y** opens search, **L1/R1** seek -/+10 s,
  **B** goes back, **Start** closes YouTube and returns home. Keyboard and
  mouse work normally too, and your YouTube sign-in is remembered between
  runs. A slim bar at the top offers Back / Home / Reload / Close. A built-in
  **Real Brave ad blocking** (Settings toggle "Ad block - YouTube", on by
  default): the browser is powered by Brave's own open-source engine,
  adblock-rust v0.13.6, linked into the exe. Every request is matched by the
  engine against EasyList + EasyPrivacy + uBlock filters (~200k rules in the
  `filters/` folder next to the exe - drop in more `.txt` lists to extend),
  and the engine's cosmetic rules hide ad slots and run its scriptlets,
  exactly like Brave Shields. No hand-rolled blocklist, no auto-skip hacks.
  **Downloads with a built-in engine** (top-bar button): PC Station's own
  download panel, transfers by **libcurl** (the open-source engine from
  curl.se, statically linked; Windows TLS). Segmented
  multi-connection downloads, pause/resume, a live speed graph with MB/s
  and time remaining, and downloads that resume even after the app
  restarts. Add links by typing or Paste & Add; files go to your Windows
  Downloads folder.
  **Full browser (v4.8)**: the browser bar has an editable address bar
  (type a URL or a search, Enter navigates) and Back / Forward / Home /
  Reload, and page downloads go straight to the built-in download engine.
  **Browser tabs & downloads (v4.7)**: the built-in browser has real tabs -
  links that would open a new window open as new tabs inside PC Station
  instead, the **+** button adds a tab, L1/R1 switch tabs (outside YouTube),
  and each tab's **x** closes it. When a page starts a file download, it is
  handed to the Downloads panel automatically (watch the
  **Downloads (n)** button in the browser bar).

  **Add Game hub**: Local (games found on this PC - Desktop shortcuts and
  your Steam library - plus manual browse), Official store cards (with
  brand icons), Unofficial website cards from `unofficial.json`, and PCS
  popular-game cards from `pcs.json` (both JSON files are fully editable
  and are read from beside PCStation.exe when present there, else from
  %APPDATA%\PCStation; PCS also has an in-app
  "Add New Game" form). Opening a link asks: built-in browser
  (recommended), Chrome, or Download. PCS games can carry several sources:
  add a `"links": [ { "label": "Steam", "url": "..." }, ... ]` array to a
  card and clicking the game asks which source to open - PCS links always
  open in the built-in browser. Any card can also carry an
  `"icon": "https://..."` image URL (a favicon, a Steam header capsule -
  PNG or JPEG): PC Station downloads it once, caches it under
  %APPDATA%\PCStation\iconcache and draws the real picture on the card. Add your own sites to `unofficial.json`
  the same way (name / url / note) and they appear with icon tiles.
  Requires
  the WebView2 Runtime (built into Windows 11 and Microsoft Edge) and the
  `WebView2Loader.dll` shipped next to the exe — if either is missing, PC
  Station automatically falls back to opening YouTube in a Chrome app window,
  and the hero's "In Browser" button always opens your default browser.
- **New sound pass** — every effect was re-synthesized: layered bell tones for
  select / success / connect, a new C-major boot chime for PC Station, softer
  back / error sounds, airier panel whooshes. Custom WAV overrides still work.
- **UI polish** — floating top-bar pills with the date next to the clock,
  controller count badge and dropdown caret, boot loading bar, red YouTube
  tile art, a smaller and more transparent button-hint legend at the bottom,
  and a settings footer with version info.

## What you get

- **Home screen:** horizontal game ribbon with spring animations, glow in each
  game's icon colour, shine sweep on the selected tile, big animated title,
  *Play / Open Folder / Remove* buttons.
- **Boot splash** with the PC Station logo animation, startup chime and a
  loading bar; **launch animation** (tile expands, spinner, sparks).
- **Animated background:** aurora ribbons, breathing glows, stardust, shooting
  stars — tinted by the selected game.
- **Sound effects** for everything (move, select, back, open/close, toggle,
  error, launch, boot, controller connect/disconnect), all synthesized in code.
- **Controller rumble feedback** on launch / errors (can be turned off).
- **Sort:** library order / recently played / A–Z (L1 / R1 or Q / E).
- **Drag & drop** a game `.exe` / `.lnk` / `.bat` onto the window to add it.
- **Settings panel:** sound on/off, volume, animations Full/Reduced, fullscreen,
  confirm button (Cross vs Circle), rumble, minimize after launch, exit.
- **Fullscreen** (F11 / Alt+Enter); the launcher renders at a low rate while a
  game is in front.

## Input

| Action | Gamepad | Keyboard | Mouse |
|---|---|---|---|
| Move | D-pad / left stick (triggers also page with L1/R1 feel) | Arrows or WASD | click a tile, wheel |
| Play / confirm | Cross / A | Enter / Space | click the selected tile / Play |
| Back | Circle / B | Esc / Backspace | — |
| Add game | Square / X | N / Insert | “Add Game” tile or top bar |
| Game options (focus buttons) | Triangle / Y | O | — |
| Sort | L1 / R1 (or LT / RT on Xbox) | Q / E (PgUp / PgDn) | — |
| Settings | Options / Start / Menu | F1 / M | top bar |
| Controller selector | navigate to the top-right chip, Confirm | navigate to the chip, Enter | **click the controller chip** |
| Remove game | Options row → Remove (press twice) | Delete (press twice) | Remove button |
| Fullscreen | — | F11 / Alt+Enter | Settings |

Setting “Confirm button → Circle / B” swaps confirm/back on gamepads.
The button hints at the bottom change automatically (PlayStation shapes /
Xbox letters / keyboard keys) depending on the controller you selected / used last.

## Custom sounds

**Easy way (free CC0 pack):** double-click `get_sounds.bat`. It downloads the
Kenney *Interface Sounds* pack (public domain) and puts matching WAVs into
`output\sounds`. Keep that `sounds` folder next to `PCStation.exe`.
Sounds that are not found in the pack keep the built-in synthesized version.

**Manual way:** create a folder named `sounds` next to `PCStation.exe` and put
WAV files in it. Any of these names replaces the built-in sound:
`move, tab, select, back, open, close, toggle, error, launch, boot, connect,
disconnect, remove, success` (e.g. `boot.wav`).

## Code layout (easy to edit)

```
files/
  main.cpp        window, D3D11, fullscreen, drag & drop, main loop
  Config.*        settings.cfg + games.cfg (%APPDATA%\PCStation\)
  Audio.*         synthesized sound effects + WAV overrides (SDL audio mixer)
  Input.*         native XInput (Xbox) + SDL pads + keyboard + mouse -> nav signals
  UI.h            AppState (all animation / navigation state)
  ui/
    UIInternal.h  shared declarations + map of the files below
    Common.cpp    colors, easing, springs, text helpers
    Theme.cpp     ImGui theme + font loading
    Icons.cpp     game icon textures + accent colour + tile art + logo texture
    Glyphs.cpp    gamepad / keyboard glyphs + bottom button-hint bar
    Background.cpp  animated background
    Effects.cpp   ripples, sparks, toast notifications
    Splash.cpp    boot splash (PC Station logo)
    Library.cpp   add / remove / sort / launch, drag & drop, built-in YouTube + Chrome
    TopBar.cpp    top pills, clock, clickable controller chip + selector dropdown
    Ribbon.cpp    game tile ribbon
    Hero.cpp      title, info chips, buttons, poster
    LaunchOverlay.cpp  launch animation
    AddModal.cpp  Add Game dialog
    Settings.cpp  settings side panel
    Navigation.cpp  button -> action mapping (+ controller selector navigation)
    UI.cpp        per-frame orchestration (RenderMainUI)
icon/
  icon.ico / icon.png   app icon (from the PC Station artwork)
  logo.png              transparent wide logo artwork
```

## Build on Windows (MSYS2) — recommended

1. Install MSYS2 from https://www.msys2.org
2. Open **"MSYS2 UCRT64"** from the Start Menu.
3. Run `pacman -Syu` (close/reopen if it asks, then run it again).
4. Run:
   ```bash
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
                       mingw-w64-ucrt-x86_64-ninja git
   ```
5. Copy this folder under your MSYS2 home, then:
   ```bash
   cd PC_Station_v4.0
   chmod +x build-windows.sh
   ./build-windows.sh
   ```
Output: `output\PCStation.exe`

## Build on Ubuntu (cross-compile)

```bash
chmod +x build.sh
./build.sh
```

The script installs everything it needs (MinGW-w64 cross-compiler, CMake,
Ninja, Python 3) via apt if missing, downloads SDL2 / Dear ImGui source,
builds them, and cross-compiles a Windows executable.
Output: `output/PCStation.exe`. Re-running is safe — finished steps are skipped.

## Using it

1. Run `PCStation.exe` (no driver or extra install needed).
2. YouTube is already on your home screen — pick it and press Cross / A / Enter.
3. Add games: press **Square / X / N**, click the **+ Add Game** tile, or drag &
   drop a game onto the window.
4. Multiple controllers? Click the controller chip at the top-right and pick one.

## Troubleshooting

**Xbox controller does nothing**
- v4 reads Xbox pads through native XInput, so this should just work for Xbox
  360 / One / Series pads, wired or Bluetooth. Make sure the pad is on and
  shows in Windows *Settings → Bluetooth & devices* / `joy.cpl`.
- A pad icon with a **count badge** on the chip means several pads are connected —
  click the chip and make sure the right one is selected.

**build-windows.sh (MSYS2)**
- "This must be run from the 'MSYS2 UCRT64' terminal" — use the Start Menu
  shortcut named exactly "MSYS2 UCRT64".
- Missing build tools — run the `pacman -S --needed ...` command from setup.

**build.sh (Ubuntu)**
- Build fails partway through fetching a dependency — just re-run `./build.sh`.
- Clean rebuild — delete `build/`, `deps/` and `output/`, then re-run.

## Notes

- The exe is statically linked (no extra DLLs) and renders with Dear ImGui over
  Direct3D 11 with VSync.
- Settings and your game list live in `%APPDATA%\PCStation\` (`settings.cfg`,
  `games.cfg`). Data from the old `%APPDATA%\Input\` folder is moved over
  automatically the first time PC Station runs.
- Works on Windows 10/11.
