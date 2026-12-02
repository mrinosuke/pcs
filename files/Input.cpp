#include "Input.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mmsystem.h>

// ============================================================================
// InputManager - UI navigation input.
//
// Xbox fix (v4): the old build read Xbox pads ONLY through SDL_GameController.
// That silently fails for a lot of real Xbox pads on Windows (HIDAPI path,
// missing mapping entry, Bluetooth Xbox One/Series pads), leaving the pad
// visible nowhere and completely dead in the UI. PC Station now polls Xbox
// pads through the native Windows XInput API as the primary path, keeps SDL
// for PlayStation / Switch / DirectInput pads, and de-duplicates pads that
// both paths can see.
// ============================================================================

namespace {
constexpr int kAxisThreshold = 18000;   // ~55 % stick travel

enum Btn { B_CONFIRM, B_BACK, B_ADD, B_OPTIONS, B_L1, B_R1, B_SETTINGS, B_REMOVE, B_FULLSCREEN, B_COUNT };

bool KeyDown(int vk) { return (::GetAsyncKeyState(vk) & 0x8000) != 0; }

PadFamily FamilyFromName(const char* n) {
    std::string s = n ? n : "";
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    if (s.find("xbox") != std::string::npos || s.find("x-box") != std::string::npos ||
        s.find("xinput") != std::string::npos || s.find("x-input") != std::string::npos)
        return PadFamily::Xbox;
    if (s.find("dualshock") != std::string::npos || s.find("dualsense") != std::string::npos ||
        s.find("ps4") != std::string::npos || s.find("ps5") != std::string::npos ||
        s.find("playstation") != std::string::npos || s.find("wireless controller") != std::string::npos)
        return PadFamily::PlayStation;
    if (s.find("nintendo") != std::string::npos || s.find("switch") != std::string::npos) return PadFamily::Switch;
    return PadFamily::Generic;
}

// ---- native XInput, loaded at runtime (no import library needed) ----------
typedef DWORD (WINAPI *XInputGetStateFn)(DWORD, XINPUT_STATE*);
typedef DWORD (WINAPI *XInputSetStateFn)(DWORD, XINPUT_VIBRATION*);
XInputGetStateFn g_XInputGetState = nullptr;
XInputSetStateFn g_XInputSetState = nullptr;

void LoadXInput() {
    if (g_XInputGetState) return;
    const char* dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (const char* dll : dlls) {
        HMODULE h = ::LoadLibraryA(dll);
        if (!h) continue;
        g_XInputGetState = (XInputGetStateFn)::GetProcAddress(h, "XInputGetState");
        g_XInputSetState = (XInputSetStateFn)::GetProcAddress(h, "XInputSetState");
        if (g_XInputGetState) return;
    }
}
} // namespace

bool InputManager::Init() {
    // Keep SDL off its HIDAPI Xbox path (a frequent cause of dead Xbox pads in
    // SDL apps on Windows) - native XInput below is the Xbox path now anyway.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    LoadXInput();
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0)
        return false;
    PollXInput();   // Xbox pads first, so the SDL pass below can de-duplicate them
    for (int i = 0; i < SDL_NumJoysticks(); ++i) AddDevice(i);
    return true;
}

void InputManager::Shutdown() {
    for (Pad& p : m_pads) {
        if (p.gc) SDL_GameControllerClose(p.gc);
        else if (p.js) SDL_JoystickClose(p.js);
    }
    m_pads.clear();
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
}

int InputManager::IndexOfKey(int key) const {
    if (key < 0) return -1;
    for (size_t i = 0; i < m_pads.size(); ++i)
        if (KeyOf(m_pads[i]) == key) return (int)i;
    return -1;
}

const InputManager::Pad* InputManager::PrimaryPad() const {
    if (m_pads.empty()) return nullptr;
    int i = IndexOfKey(m_selectedKey >= 0 ? m_selectedKey : m_activeKey);
    if (i < 0) i = 0;
    return &m_pads[(size_t)i];
}

PadFamily InputManager::Family() const {
    const Pad* p = PrimaryPad();
    return p ? p->family : PadFamily::None;
}

std::string InputManager::PadName() const {
    const Pad* p = PrimaryPad();
    return p ? p->name : std::string();
}

std::vector<PadInfo> InputManager::Pads() const {
    std::vector<PadInfo> out;
    int sel = SelectedPad();
    int act = IndexOfKey(m_activeKey);
    for (size_t i = 0; i < m_pads.size(); ++i) {
        PadInfo info;
        info.name = m_pads[i].name;
        info.family = m_pads[i].family;
        info.xinput = m_pads[i].xinput;
        info.selected = ((int)i == sel);
        info.active = ((int)i == act);
        out.push_back(info);
    }
    return out;
}

int InputManager::SelectedPad() const {
    if (m_pads.empty()) return -1;
    int i = IndexOfKey(m_selectedKey >= 0 ? m_selectedKey : m_activeKey);
    return (i >= 0) ? i : 0;
}

void InputManager::SelectPad(int index) {
    if (index < 0 || index >= (int)m_pads.size()) return;
    m_selectedKey = KeyOf(m_pads[(size_t)index]);
    m_activeKey = m_selectedKey;
    m_source = InputSource::Gamepad;
}

void InputManager::PlaySelectFeedback() { Rumble(0.35f, 70); }

void InputManager::NoteActivity(const Pad& p) {
    m_activeKey = KeyOf(p);
    // A manual pick stays primary until it disconnects; activity on the picked
    // pad is what updates the hints either way.
    if (m_selectedKey < 0 || m_selectedKey == m_activeKey) m_source = InputSource::Gamepad;
}

void InputManager::RemovePadAt(size_t i, bool notify) {
    Pad& p = m_pads[i];
    std::string name = p.name;
    int key = KeyOf(p);
    if (p.gc) SDL_GameControllerClose(p.gc);
    else if (p.js) SDL_JoystickClose(p.js);
    m_pads.erase(m_pads.begin() + (long)i);
    if (m_activeKey == key) m_activeKey = m_pads.empty() ? -1 : KeyOf(m_pads[0]);
    if (m_selectedKey == key) m_selectedKey = -1;   // manual pick is gone -> back to automatic
    if (notify) m_events.push_back({ false, name });
}

void InputManager::AddDevice(int deviceIndex) {
    if (deviceIndex < 0 || deviceIndex >= SDL_NumJoysticks()) return;
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
    for (const Pad& p : m_pads) if (!p.xinput && p.id == id) return;   // already open

    Pad pad;
    pad.id = id;
    if (SDL_IsGameController(deviceIndex)) {
        pad.gc = SDL_GameControllerOpen(deviceIndex);
        if (!pad.gc) return;
        const char* n = SDL_GameControllerName(pad.gc);
        pad.name = n ? n : "Controller";
        switch (SDL_GameControllerGetType(pad.gc)) {
            case SDL_CONTROLLER_TYPE_XBOX360:
            case SDL_CONTROLLER_TYPE_XBOXONE:
                pad.family = PadFamily::Xbox; break;
            case SDL_CONTROLLER_TYPE_PS3:
            case SDL_CONTROLLER_TYPE_PS4:
            case SDL_CONTROLLER_TYPE_PS5:
                pad.family = PadFamily::PlayStation; break;
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
                pad.family = PadFamily::Switch; break;
            default:
                pad.family = FamilyFromName(pad.name.c_str()); break;
        }
    } else {
        pad.js = SDL_JoystickOpen(deviceIndex);   // plain DirectInput / generic HID pad
        if (!pad.js) return;
        const char* n = SDL_JoystickName(pad.js);
        pad.name = n ? n : "Generic Controller";
        pad.family = FamilyFromName(pad.name.c_str());
    }

    // De-duplicate: an Xbox pad that XInput already covers must not appear twice.
    if (pad.family == PadFamily::Xbox) {
        for (const Pad& p : m_pads) {
            if (p.xinput) {
                if (pad.gc) SDL_GameControllerClose(pad.gc);
                else if (pad.js) SDL_JoystickClose(pad.js);
                return;
            }
        }
    }
    m_pads.push_back(pad);
    if (m_activeKey < 0) m_activeKey = KeyOf(pad);
    if (!m_silent) m_events.push_back({ true, pad.name });
}

void InputManager::RemoveDevice(SDL_JoystickID id) {
    for (size_t i = 0; i < m_pads.size(); ++i) {
        if (!m_pads[i].xinput && m_pads[i].id == id) { RemovePadAt(i, true); return; }
    }
}

void InputManager::PollXInput() {
    if (!g_XInputGetState) return;
    for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
        XINPUT_STATE st = {};
        bool present = (g_XInputGetState(slot, &st) == ERROR_SUCCESS);

        int idx = -1;
        for (size_t i = 0; i < m_pads.size(); ++i)
            if (m_pads[i].xinput && m_pads[i].xslot == (int)slot) { idx = (int)i; break; }

        if (present && idx < 0) {
            // An SDL entry for this same physical pad may already exist - drop it.
            for (size_t i = 0; i < m_pads.size();) {
                if (!m_pads[i].xinput && m_pads[i].family == PadFamily::Xbox) RemovePadAt(i, false);
                else ++i;
            }
            Pad pad;
            pad.xinput = true;
            pad.xslot = (int)slot;
            pad.family = PadFamily::Xbox;
            pad.name = "Xbox Controller (XInput " + std::to_string(slot + 1) + ")";
            pad.xiGamepad = st.Gamepad;
            pad.xiPresent = true;
            m_pads.push_back(pad);
            if (m_activeKey < 0) m_activeKey = KeyOf(pad);
            if (!m_silent) m_events.push_back({ true, pad.name });
        } else if (present) {
            m_pads[(size_t)idx].xiGamepad = st.Gamepad;
            m_pads[(size_t)idx].xiPresent = true;
        } else if (idx >= 0) {
            RemovePadAt((size_t)idx, true);
        }
    }
}

bool InputManager::PopPadEvent(PadEvent* out) {
    if (m_events.empty()) return false;
    *out = m_events.front();
    m_events.erase(m_events.begin());
    return true;
}

void InputManager::Rumble(float strength01, int ms) {
    Uint16 s = (Uint16)(std::clamp(strength01, 0.0f, 1.0f) * 0xFFFF);
    int only = IndexOfKey(m_selectedKey);   // manual pick -> rumble that pad only
    for (size_t i = 0; i < m_pads.size(); ++i) {
        if (only >= 0 && (int)i != only) continue;
        Pad& p = m_pads[i];
        if (p.xinput) {
            if (g_XInputSetState) {
                XINPUT_VIBRATION v = {};
                v.wLeftMotorSpeed = s;
                v.wRightMotorSpeed = s;
                g_XInputSetState((DWORD)p.xslot, &v);
                // XInput rumble has no duration: schedule the stop by sending a
                // zero state from a detached timer via timeSetEvent is overkill;
                // the motors are stopped on the next Update tick instead.
                m_rumbleStopAt = ::timeGetTime() + (DWORD)ms;
                m_rumbleSlot = p.xslot;
            }
        } else if (p.gc) SDL_GameControllerRumble(p.gc, s, s, (Uint32)ms);
        else if (p.js) SDL_JoystickRumble(p.js, s, s, (Uint32)ms);
    }
}

void InputManager::Update(HWND hwnd, bool textInputActive, bool swapConfirmBack) {
    // --- XInput hot-plug + state (Xbox pads) ---
    PollXInput();
    if (m_rumbleSlot >= 0 && (LONG)(::timeGetTime() - m_rumbleStopAt) >= 0) {
        if (g_XInputSetState) {
            XINPUT_VIBRATION v = {};
            g_XInputSetState((DWORD)m_rumbleSlot, &v);
        }
        m_rumbleSlot = -1;
    }

    // --- SDL hot-plug + housekeeping (all other pads) ---
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_CONTROLLERDEVICEADDED: AddDevice(ev.cdevice.which); break;
            case SDL_JOYDEVICEADDED:        AddDevice(ev.jdevice.which); break;
            case SDL_CONTROLLERDEVICEREMOVED: RemoveDevice(ev.cdevice.which); break;
            case SDL_JOYDEVICEREMOVED:        RemoveDevice(ev.jdevice.which); break;
            default: break;
        }
    }
    m_silent = false;

    m_nav = NavSignals{};
    const bool focused = (::GetForegroundWindow() == hwnd);
    if (!focused) {
        std::memset(m_prevDir, 0, sizeof(m_prevDir));
        std::memset(m_prevBtn, 0, sizeof(m_prevBtn));
        std::memset(m_prevPadBtn, 0, sizeof(m_prevPadBtn));
        std::memset(m_padEdge, 0, sizeof(m_padEdge));
        m_sticks = StickState{};
        return;
    }

    bool dir[4] = {};          // left, right, up, down
    bool btn[B_COUNT] = {};
    bool padActive = false;
    bool padBtn[PB_COUNT] = {};
    m_sticks = StickState{};
    const int primIdx = SelectedPad();

    // --- every connected pad ---
    for (size_t pi = 0; pi < m_pads.size(); ++pi) {
        const Pad& p = m_pads[pi];
        bool l = false, r = false, u = false, d = false;
        bool c = false, b = false, x = false, y = false, l1 = false, r1 = false, st = false;
        if (p.xinput) {
            const XINPUT_GAMEPAD& g = p.xiGamepad;
            const WORD bt = g.wButtons;
            l = (bt & XINPUT_GAMEPAD_DPAD_LEFT) != 0  || g.sThumbLX < -kAxisThreshold;
            r = (bt & XINPUT_GAMEPAD_DPAD_RIGHT) != 0 || g.sThumbLX >  kAxisThreshold;
            u = (bt & XINPUT_GAMEPAD_DPAD_UP) != 0    || g.sThumbLY >  kAxisThreshold;
            d = (bt & XINPUT_GAMEPAD_DPAD_DOWN) != 0  || g.sThumbLY < -kAxisThreshold;
            c  = (bt & XINPUT_GAMEPAD_A) != 0;
            b  = (bt & XINPUT_GAMEPAD_B) != 0;
            x  = (bt & XINPUT_GAMEPAD_X) != 0;
            y  = (bt & XINPUT_GAMEPAD_Y) != 0;
            l1 = (bt & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0  || g.bLeftTrigger > 60;
            r1 = (bt & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 || g.bRightTrigger > 60;
            st = (bt & XINPUT_GAMEPAD_START) != 0 || (bt & XINPUT_GAMEPAD_BACK) != 0;
            if ((int)pi == primIdx) {
                m_sticks.lx = g.sThumbLX / 32767.0f;  m_sticks.ly = -g.sThumbLY / 32767.0f;
                m_sticks.rx = g.sThumbRX / 32767.0f;  m_sticks.ry = -g.sThumbRY / 32767.0f;
            }
        } else if (p.gc) {
            SDL_GameController* g = p.gc;
            int lx = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTX);
            int ly = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTY);
            l = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -kAxisThreshold;
            r = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  kAxisThreshold;
            u = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -kAxisThreshold;
            d = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  kAxisThreshold;
            c  = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_A) != 0;
            b  = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_B) != 0;
            x  = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_X) != 0;
            y  = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_Y) != 0;
            l1 = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) != 0 ||
                 SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000;
            r1 = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) != 0 ||
                 SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000;
            st = SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_START) != 0 ||
                 SDL_GameControllerGetButton(g, SDL_CONTROLLER_BUTTON_BACK) != 0;
            if ((int)pi == primIdx) {
                m_sticks.lx = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
                m_sticks.ly = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
                m_sticks.rx = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
                m_sticks.ry = SDL_GameControllerGetAxis(g, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
            }
        } else if (p.js) {
            SDL_Joystick* j = p.js;
            int nb = SDL_JoystickNumButtons(j), na = SDL_JoystickNumAxes(j), nh = SDL_JoystickNumHats(j);
            auto B = [&](int i) { return i < nb && SDL_JoystickGetButton(j, i) != 0; };
            if (nh > 0) {
                Uint8 h = SDL_JoystickGetHat(j, 0);
                l = (h & SDL_HAT_LEFT) != 0;  r = (h & SDL_HAT_RIGHT) != 0;
                u = (h & SDL_HAT_UP) != 0;    d = (h & SDL_HAT_DOWN) != 0;
            }
            if (na >= 2) {
                int ax = SDL_JoystickGetAxis(j, 0), ay = SDL_JoystickGetAxis(j, 1);
                l = l || ax < -kAxisThreshold;  r = r || ax > kAxisThreshold;
                u = u || ay < -kAxisThreshold;  d = d || ay > kAxisThreshold;
            }
            // generic layout: 0=south 1=east 2=west 3=north 4/5=bumpers 6=select 7=start
            c = B(0); b = B(1); x = B(2); y = B(3); l1 = B(4); r1 = B(5); st = B(6) || B(7);
            if ((int)pi == primIdx && na >= 2) {
                m_sticks.lx = SDL_JoystickGetAxis(j, 0) / 32767.0f;
                m_sticks.ly = SDL_JoystickGetAxis(j, 1) / 32767.0f;
            }
        }
        bool thisPad = l || r || u || d || c || b || x || y || l1 || r1 || st;
        if (thisPad) NoteActivity(p);
        dir[0] |= l; dir[1] |= r; dir[2] |= u; dir[3] |= d;
        if (swapConfirmBack) std::swap(c, b);
        btn[B_CONFIRM] |= c; btn[B_BACK] |= b; btn[B_ADD] |= x; btn[B_OPTIONS] |= y;
        btn[B_L1] |= l1; btn[B_R1] |= r1; btn[B_SETTINGS] |= st;
        padBtn[PB_CONFIRM] |= c; padBtn[PB_BACK] |= b; padBtn[PB_ADD] |= x; padBtn[PB_OPTIONS] |= y;
        padBtn[PB_L1] |= l1; padBtn[PB_R1] |= r1; padBtn[PB_SETTINGS] |= st;
    }
    for (int i = 0; i < PB_COUNT; ++i) { m_padEdge[i] = padBtn[i] && !m_prevPadBtn[i]; m_prevPadBtn[i] = padBtn[i]; }
    padActive = dir[0] || dir[1] || dir[2] || dir[3] || btn[B_CONFIRM] || btn[B_BACK] || btn[B_ADD] ||
                btn[B_OPTIONS] || btn[B_L1] || btn[B_R1] || btn[B_SETTINGS];

    // --- keyboard ---
    bool keyActive = false;
    const bool alt = KeyDown(VK_MENU);
    bool kb[B_COUNT] = {};
    bool kdir[4] = {};
    if (!textInputActive) {
        kdir[0] = KeyDown(VK_LEFT)  || KeyDown('A');
        kdir[1] = KeyDown(VK_RIGHT) || KeyDown('D');
        kdir[2] = KeyDown(VK_UP)    || KeyDown('W');
        kdir[3] = KeyDown(VK_DOWN)  || KeyDown('S');
        kb[B_CONFIRM]  = (KeyDown(VK_RETURN) && !alt) || KeyDown(VK_SPACE);
        kb[B_BACK]     = KeyDown(VK_BACK);
        kb[B_ADD]      = KeyDown(VK_INSERT) || KeyDown('N');
        kb[B_OPTIONS]  = KeyDown('O');
        kb[B_L1]       = KeyDown('Q') || KeyDown(VK_PRIOR);
        kb[B_R1]       = KeyDown('E') || KeyDown(VK_NEXT);
        kb[B_SETTINGS] = KeyDown(VK_F1) || KeyDown('M');
        kb[B_REMOVE]   = KeyDown(VK_DELETE);
    }
    kb[B_BACK]      = kb[B_BACK] || KeyDown(VK_ESCAPE);          // Esc always works (closes dialogs)
    kb[B_FULLSCREEN]= KeyDown(VK_F11) || (alt && KeyDown(VK_RETURN));
    for (int i = 0; i < 4; ++i) { dir[i] |= kdir[i]; keyActive |= kdir[i]; }
    for (int i = 0; i < B_COUNT; ++i) { btn[i] |= kb[i]; keyActive |= kb[i]; }

    // --- mouse movement marks the mouse as the active source ---
    POINT cur;
    bool mouseMoved = false;
    if (::GetCursorPos(&cur)) {
        if (m_cursorInit && (std::abs(cur.x - m_prevCursor.x) + std::abs(cur.y - m_prevCursor.y)) > 3)
            mouseMoved = true;
        m_prevCursor = cur;
        m_cursorInit = true;
    }
    if (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) mouseMoved = true;

    // --- edge detection + repeat ---
    DWORD now = ::timeGetTime();
    bool trig[4] = {};
    for (int i = 0; i < 4; ++i) {
        if (dir[i]) {
            if (!m_prevDir[i]) { trig[i] = true; m_nextRepeat[i] = now + 340; }
            else if (now >= m_nextRepeat[i]) { trig[i] = true; m_nextRepeat[i] = now + 120; }
        }
        m_prevDir[i] = dir[i];
    }
    bool edge[B_COUNT] = {};
    for (int i = 0; i < B_COUNT; ++i) { edge[i] = btn[i] && !m_prevBtn[i]; m_prevBtn[i] = btn[i]; }

    m_nav.left = trig[0]; m_nav.right = trig[1]; m_nav.up = trig[2]; m_nav.down = trig[3];
    m_nav.confirm = edge[B_CONFIRM]; m_nav.back = edge[B_BACK]; m_nav.add = edge[B_ADD];
    m_nav.options = edge[B_OPTIONS]; m_nav.l1 = edge[B_L1]; m_nav.r1 = edge[B_R1];
    m_nav.settings = edge[B_SETTINGS]; m_nav.remove = edge[B_REMOVE]; m_nav.fullscreen = edge[B_FULLSCREEN];

    // which device did the user touch last? (drives the on-screen button hints)
    if (m_nav.any()) {
        if (padActive && !keyActive) m_source = InputSource::Gamepad;
        else if (keyActive) m_source = InputSource::Keyboard;
    }
    if (mouseMoved) m_source = InputSource::Mouse;
}
