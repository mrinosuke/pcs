#pragma once
#include <SDL.h>
#include <windows.h>
#include <xinput.h>
#include <string>
#include <vector>

// Which kind of pad glyphs to show in the UI.
enum class PadFamily { None, Xbox, PlayStation, Switch, Generic };
enum class InputSource { Keyboard, Mouse, Gamepad };

// One-frame "just pressed" navigation signals (d-pad / stick / arrows repeat while held).
struct NavSignals {
    bool left = false, right = false, up = false, down = false;
    bool confirm = false;   // Cross / A / Enter / Space
    bool back = false;      // Circle / B / Esc / Backspace
    bool add = false;       // Square / X / Insert / N
    bool options = false;   // Triangle / Y / O
    bool l1 = false, r1 = false;   // L1 R1 / Q E / PageUp PageDown
    bool settings = false;  // Start / Options / F1 / M
    bool remove = false;    // Delete key
    bool fullscreen = false;// F11 / Alt+Enter
    bool any() const {
        return left || right || up || down || confirm || back || add || options ||
               l1 || r1 || settings || remove || fullscreen;
    }
};

struct PadEvent { bool connected; std::string name; };

// Analog sticks of the primary pad (selected, else last-used), -1..1.
// ly / ry are DOWN-positive (screen coordinates), like SDL.
struct StickState { float lx = 0, ly = 0, rx = 0, ry = 0; };

// Indices for PadPressed(): gamepad-only "just pressed" edges (never keyboard).
enum PadBtn { PB_CONFIRM = 0, PB_BACK, PB_ADD, PB_OPTIONS, PB_L1, PB_R1, PB_SETTINGS, PB_COUNT };

// Snapshot of one connected controller, for the top-bar controller selector.
struct PadInfo {
    std::string name;
    PadFamily   family = PadFamily::Generic;
    bool        xinput = false;    // read through native Windows XInput
    bool        selected = false;  // the pad the user picked in the selector
    bool        active = false;    // the pad that produced the latest input
};

// All-input navigation for the UI only (no controller mapping anywhere):
//  * Xbox pads are read through NATIVE XInput (loaded at runtime) - this is the
//    reliable path on Windows and does not depend on SDL's controller database
//    or on the HIDAPI driver recognising the pad.
//  * Everything else (PlayStation, Switch, DirectInput / generic HID) is read
//    through SDL2, and SDL pads that are also visible through XInput are
//    de-duplicated so one physical Xbox pad is never counted twice.
//  * Plus keyboard and mouse.
class InputManager {
public:
    bool Init();
    void Shutdown();

    // Call once per frame (also drains SDL hot-plug events + polls XInput).
    void Update(HWND hwnd, bool textInputActive, bool swapConfirmBack);

    const NavSignals& Nav() const { return m_nav; }
    InputSource LastSource() const { return m_source; }
    PadFamily Family() const;                 // family of the primary pad
    std::string PadName() const;              // name of the primary pad ("" when none)
    int PadCount() const { return (int)m_pads.size(); }

    // Controller selector (top-bar chip): list, current pick, choose one.
    std::vector<PadInfo> Pads() const;
    int  SelectedPad() const;                 // index into Pads(), -1 when no pad
    void SelectPad(int index);                // user pick: stays primary until it disconnects
    void PlaySelectFeedback();                // tiny rumble on the selected pad

    // In-app browser support: analog sticks + gamepad-only button edges, so the
    // embedded YouTube page can be driven entirely with a controller while real
    // keyboard input keeps flowing into the web page itself.
    StickState Sticks() const { return m_sticks; }
    bool PadPressed(int btn) const { return btn >= 0 && btn < PB_COUNT && m_padEdge[btn]; }

    bool PopPadEvent(PadEvent* out);              // connect / disconnect notifications
    void Rumble(float strength01, int ms);        // selected pad only, or all pads when auto

private:
    struct Pad {
        SDL_GameController* gc = nullptr;
        SDL_Joystick* js = nullptr;
        SDL_JoystickID id = -1;
        std::string name;
        PadFamily family = PadFamily::Generic;
        bool xinput = false;                  // true = native XInput slot below
        int  xslot = -1;                      // XInput user index 0..3
        XINPUT_GAMEPAD xiGamepad = {};        // last polled XInput state
        bool xiPresent = false;
    };

    void AddDevice(int deviceIndex);
    void RemoveDevice(SDL_JoystickID id);
    void PollXInput();                        // hot-plug + state for XInput slots 0..3
    void RemovePadAt(size_t i, bool notify);
    int  KeyOf(const Pad& p) const { return p.xinput ? (10000 + p.xslot) : (int)p.id; }
    int  IndexOfKey(int key) const;
    const Pad* PrimaryPad() const;
    void NoteActivity(const Pad& p);

    std::vector<Pad> m_pads;
    std::vector<PadEvent> m_events;
    NavSignals m_nav;
    InputSource m_source = InputSource::Mouse;
    int m_activeKey = -1;                     // pad that produced the latest input
    int m_selectedKey = -1;                   // user's manual pick (-1 = automatic)
    int m_rumbleSlot = -1;                    // XInput slot with a timed rumble running
    DWORD m_rumbleStopAt = 0;                 // when to stop that rumble
    bool m_silent = true;       // no connect toasts for pads already plugged in at startup

    StickState m_sticks;
    bool m_padEdge[PB_COUNT] = {};
    bool m_prevPadBtn[PB_COUNT] = {};

    // edge / repeat state
    bool m_prevDir[4] = {};
    DWORD m_nextRepeat[4] = {};
    bool m_prevBtn[9] = {};
    POINT m_prevCursor = {};
    bool m_cursorInit = false;
};
