// SPDX-License-Identifier: GPL-3.0-or-later
// THE SDL FRONTEND's bodies - `sdlfront.h` has the class. Split out of
// `play.cpp` by `todo/play-split.md` S1c.
#include "sdlfront.h"
#if OMK_OPENXR
#include "../openxr/xrhost.h"
#endif

#include "input/pad.h"
#include "ui/surface.h"

#if defined(__SWITCH__)
#include <switch.h>   // appletGetOperationMode - the dock (`displayModeSize`)
#include "platform/env.h"
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

namespace omk {
namespace {

// SDL scancode -> the engine's own DIK code. The interface's own keys come
// first, because `Input::poll` matches these against the live binding tables
// (docs/UI.md 3c: the four arrows, ENTER, SPACE and TAB are the whole of the
// menu's vocabulary). The letters and brackets after them are for the SCENE
// VIEWER below and reach no binding table at all - an unbound code produces no
// bit, so adding them cannot change what the interface does. They are the real
// set-1 scan codes rather than invented ones, so this map stays one thing.
// The optional mapping file, and how often the attached pads are rescanned: a
// pump is a frame, so about once a second.
constexpr const char* kPadMappingFile = "gamecontrollerdb.txt";
constexpr int kPadRescanPumps = 30;

const std::map<int, int>& keymap() {
    static const std::map<int, int> m = {
        {SDL_SCANCODE_UP,     0xC8}, {SDL_SCANCODE_DOWN,  0xD0},
        {SDL_SCANCODE_LEFT,   0xCB}, {SDL_SCANCODE_RIGHT, 0xCD},
        {SDL_SCANCODE_RETURN, 0x1C}, {SDL_SCANCODE_SPACE, 0x39},
        {SDL_SCANCODE_TAB,    0x0F}, {SDL_SCANCODE_ESCAPE,0x01},
        // `Input_Poll` compares against scan code 56 - DIK_LMENU, the key
        // that skips ALL three movies (docs/BOOT.md 2, asserted by
        // `verify.py: boot sequence`). ALT is the engine's own choice, not
        // this frontend's.
        {SDL_SCANCODE_LALT,   0x38},
        // the viewer's: WASD to fly, QE up and down, [ ] to step the set's own
        // cameras, L to cycle the baked light, P to print the camera
        {SDL_SCANCODE_W, 0x11}, {SDL_SCANCODE_A, 0x1E}, {SDL_SCANCODE_S, 0x1F},
        {SDL_SCANCODE_D, 0x20}, {SDL_SCANCODE_Q, 0x10}, {SDL_SCANCODE_E, 0x12},
        {SDL_SCANCODE_L, 0x26}, {SDL_SCANCODE_P, 0x19},
        {SDL_SCANCODE_LEFTBRACKET, 0x1A}, {SDL_SCANCODE_RIGHTBRACKET, 0x1B},
        {SDL_SCANCODE_LSHIFT, 0x2A}, {SDL_SCANCODE_V, 0x2F},
        {SDL_SCANCODE_M, 0x32},
        // ...and the two ADVENTURE bindings that had no key at all, which is
        // why neither could be pressed. `tables/key_bindings.json` group 0:
        // "Courir" is action 11, bit 0x800, keyboard **54** = DIK_RSHIFT -
        // the RIGHT shift, not the left, which was mapped (0x2A) and reaches
        // no binding; and "Pas de cote / Demi-tour" is action 10, bit 0x400,
        // keyboard **157** = DIK_RCONTROL. Both are the engine's own defaults.
        {SDL_SCANCODE_RSHIFT, 0x36}, {SDL_SCANCODE_RCTRL, 0x9D},
        // ...and the LEFT control sends its OWN code, DIK_LCONTROL, because
        // the ENGINE maps it: `Input_Poll` sets state[157] whenever state[29]
        // is down (and mirrors the two shifts), ported as
        // `keyboardAsPolled` (input/bindings.h). DIK_RCONTROL is the binding
        // for "Plonger" (group 1 slot 5, the key that SWIMS) and the adventure
        // sidestep, and a Mac laptop keyboard HAS NO RIGHT CONTROL - without
        // the engine's mapping such a player cannot swim at all. Left SHIFT,
        // which reaches no binding, runs.
        {SDL_SCANCODE_LCTRL, 0x1D},
        // ...and OMK's own: F10 switches the original and the remaster's look
        // (`backends/remaster/playremaster_mode.cpp`), off every binding path
        {SDL_SCANCODE_F10, 0x44},
        // ...and F9, OMK's own too: where the player stands, printed as the
        // `--stand` that puts him back there (`playframe_input_parts.cpp`)
        {SDL_SCANCODE_F9, 0x43},
        // ...AND EVERY OTHER KEY, because a binding is the player's to choose
        // (`Opt_RebindKey` reads any scan code) and because the schemes bind
        // keys this map never carried - the shoot group turns on NUMPAD 4 and 6.
        // All of them are the table's own codes, `tables/key_names.json`.
        {SDL_SCANCODE_1, 0x02}, {SDL_SCANCODE_2, 0x03}, {SDL_SCANCODE_3, 0x04},
        {SDL_SCANCODE_4, 0x05}, {SDL_SCANCODE_5, 0x06}, {SDL_SCANCODE_6, 0x07},
        {SDL_SCANCODE_7, 0x08}, {SDL_SCANCODE_8, 0x09}, {SDL_SCANCODE_9, 0x0A},
        {SDL_SCANCODE_0, 0x0B}, {SDL_SCANCODE_MINUS, 0x0C}, {SDL_SCANCODE_EQUALS, 0x0D},
        {SDL_SCANCODE_BACKSPACE, 0x0E}, {SDL_SCANCODE_R, 0x13}, {SDL_SCANCODE_T, 0x14},
        {SDL_SCANCODE_Y, 0x15}, {SDL_SCANCODE_U, 0x16}, {SDL_SCANCODE_I, 0x17},
        {SDL_SCANCODE_O, 0x18}, {SDL_SCANCODE_F, 0x21}, {SDL_SCANCODE_G, 0x22},
        {SDL_SCANCODE_H, 0x23}, {SDL_SCANCODE_J, 0x24}, {SDL_SCANCODE_K, 0x25},
        {SDL_SCANCODE_SEMICOLON, 0x27}, {SDL_SCANCODE_APOSTROPHE, 0x28},
        {SDL_SCANCODE_GRAVE, 0x29}, {SDL_SCANCODE_BACKSLASH, 0x2B}, {SDL_SCANCODE_Z, 0x2C},
        {SDL_SCANCODE_X, 0x2D}, {SDL_SCANCODE_C, 0x2E}, {SDL_SCANCODE_B, 0x30},
        {SDL_SCANCODE_N, 0x31}, {SDL_SCANCODE_COMMA, 0x33}, {SDL_SCANCODE_PERIOD, 0x34},
        {SDL_SCANCODE_SLASH, 0x35}, {SDL_SCANCODE_KP_MULTIPLY, 0x37},
        {SDL_SCANCODE_CAPSLOCK, 0x3A}, {SDL_SCANCODE_F1, 0x3B}, {SDL_SCANCODE_F2, 0x3C},
        {SDL_SCANCODE_F3, 0x3D}, {SDL_SCANCODE_F4, 0x3E}, {SDL_SCANCODE_F5, 0x3F},
        {SDL_SCANCODE_F6, 0x40}, {SDL_SCANCODE_F7, 0x41}, {SDL_SCANCODE_F8, 0x42},
        {SDL_SCANCODE_NUMLOCKCLEAR, 0x45}, {SDL_SCANCODE_SCROLLLOCK, 0x46},
        {SDL_SCANCODE_KP_7, 0x47}, {SDL_SCANCODE_KP_8, 0x48}, {SDL_SCANCODE_KP_9, 0x49},
        {SDL_SCANCODE_KP_MINUS, 0x4A}, {SDL_SCANCODE_KP_4, 0x4B}, {SDL_SCANCODE_KP_5, 0x4C},
        {SDL_SCANCODE_KP_6, 0x4D}, {SDL_SCANCODE_KP_PLUS, 0x4E}, {SDL_SCANCODE_KP_1, 0x4F},
        {SDL_SCANCODE_KP_2, 0x50}, {SDL_SCANCODE_KP_3, 0x51}, {SDL_SCANCODE_KP_0, 0x52},
        {SDL_SCANCODE_KP_PERIOD, 0x53}, {SDL_SCANCODE_NONUSBACKSLASH, 0x56},
        {SDL_SCANCODE_F11, 0x57}, {SDL_SCANCODE_F12, 0x58}, {SDL_SCANCODE_KP_ENTER, 0x9C},
        {SDL_SCANCODE_KP_DIVIDE, 0xB5}, {SDL_SCANCODE_PRINTSCREEN, 0xB7},
        {SDL_SCANCODE_RALT, 0xB8}, {SDL_SCANCODE_PAUSE, 0xC5}, {SDL_SCANCODE_HOME, 0xC7},
        {SDL_SCANCODE_PAGEUP, 0xC9}, {SDL_SCANCODE_END, 0xCF}, {SDL_SCANCODE_PAGEDOWN, 0xD1},
        {SDL_SCANCODE_INSERT, 0xD2}, {SDL_SCANCODE_DELETE, 0xD3},
    };
    return m;
}

// THE CONTROL CHARACTERS THE ENGINE'S CHARACTER CHANNEL CARRIES.
//
// `sub_4397B0` hands the name-field hook ONE character a frame, and the
// hook's switch covers 8..27 - so BACKSPACE, TAB, RETURN and ESCAPE arrive
// there as characters, not as input bits. That channel is Windows' `WM_CHAR`,
// which delivers exactly those four alongside the printable keys.
//
// SDL's text-input events do NOT: `SDL_TEXTINPUT` carries printable text
// only. So the frontend has to put them back, which is the same job
// `keymap()` above does for scan codes - a physical key turned into the code
// the engine expects, and no interface behaviour of its own. Without it a
// player could type a name and never correct it: backspace did nothing at
// all, which is what one reported.
//
// A key that is both - RETURN is character 13 AND the confirm bit - reaches
// the walk twice, exactly as it reaches the engine twice (DirectInput for the
// scan code, `WM_CHAR` for the character). `Ui_DispatchInput` stops at the
// first hook to return 1, and the caller below models that by dropping the
// frame's bits when the field consumed it.
//
// Repeats are kept rather than filtered: `WM_CHAR` auto-repeats, so holding
// BACKSPACE deletes until the field is empty.
const std::map<int, char>& charmap() {
    static const std::map<int, char> m = {
        {SDL_SCANCODE_BACKSPACE, 8},  {SDL_SCANCODE_TAB,    9},
        {SDL_SCANCODE_RETURN,    13}, {SDL_SCANCODE_KP_ENTER, 13},
        {SDL_SCANCODE_ESCAPE,    27},
    };
    return m;
}

// A scope lock over an SDL mutex - `std::lock_guard`'s shape, SDL's lock.
class AudioLock {
public:
#if defined(OMK_SDL3)
    explicit AudioLock(SDL_Mutex* m) : m_(m) { SDL_LockMutex(m_); }
#else
    explicit AudioLock(SDL_mutex* m) : m_(m) { SDL_LockMutex(m_); }
#endif
    ~AudioLock() { SDL_UnlockMutex(m_); }
    AudioLock(const AudioLock&) = delete;
    AudioLock& operator=(const AudioLock&) = delete;
private:
#if defined(OMK_SDL3)
    SDL_Mutex* m_;
#else
    SDL_mutex* m_;
#endif
};

}  // namespace

// OPTIONS ROW 2's LIST - `sub_43AE70`, the DirectDraw mode callback: 16-bit
// modes only, none under 640x480, at most 32 (`sub_43B100(32, ...)`), each
// labelled `"%d x %d x %d bpp"`, and the one the display is in made current.
// The port takes the host's display modes instead of DirectDraw's - and its
// framebuffer IS 16 bits (RGB565, PORTING A3), so the label is true. A size
// the host does not list as a mode (any window) is added, so the row can say
// what is running.
int optionDisplayModes(int curW, int curH, std::vector<std::string>& names) {
    std::vector<std::pair<int, int>> modes;
#if defined(__SWITCH__)
    // THE SWITCH's: no display modes to ask SDL for (no window under deko3d)
    // - the handheld's panel, the dock's 1080p, and the 4:3 frame
    // (`switch_main.cpp`); the `Auto` entry before them is the frontend's
    // (`deviceDisplay`), put there by the menu's host
    modes = {{1280, 720}, {1920, 1080}, {960, 720}};
#elif defined(OMK_SDL3)
    int n = 0;
    const SDL_DisplayID disp = SDL_GetPrimaryDisplay();
    if (SDL_DisplayMode** ms = SDL_GetFullscreenDisplayModes(disp, &n)) {
        for (int i = 0; i < n; ++i) modes.push_back({ms[i]->w, ms[i]->h});
        SDL_free(ms);
    }
    // ...and the DESKTOP's, which SDL2's list carried and SDL3's need not
    // (its dummy driver lists none but it)
    if (const SDL_DisplayMode* dm = SDL_GetDesktopDisplayMode(disp)) modes.push_back({dm->w, dm->h});
#else
    const int n = SDL_GetNumDisplayModes(0);
    for (int i = 0; i < n; ++i) {
        SDL_DisplayMode m{};
        if (SDL_GetDisplayMode(0, i, &m) == 0) modes.push_back({m.w, m.h});
    }
#endif
    modes.push_back({curW, curH});
    std::sort(modes.begin(), modes.end());
    modes.erase(std::unique(modes.begin(), modes.end()), modes.end());
    modes.erase(std::remove_if(modes.begin(), modes.end(), [](const auto& m) {
                    return m.first < 640 || m.second < 480; }), modes.end());
#if !defined(__SWITCH__)   // (four at most there - and GCC 15 warns of this branch's copy on a list it can size)
    if (modes.size() > 32) {
        // keep the running size inside the 32
        const auto cur = std::find(modes.begin(), modes.end(), std::make_pair(curW, curH));
        const std::ptrdiff_t at = cur - modes.begin();
        const std::ptrdiff_t lo = std::clamp<std::ptrdiff_t>(at - 16, 0,
                                      static_cast<std::ptrdiff_t>(modes.size()) - 32);
        modes = std::vector<std::pair<int, int>>(modes.begin() + lo, modes.begin() + lo + 32);
    }
#endif
    names.clear();
    int current = 0;
    for (std::size_t i = 0; i < modes.size(); ++i) {
        char t[48];
        std::snprintf(t, sizeof t, "%d x %d x %d bpp", modes[i].first, modes[i].second, 16);
        names.push_back(t);
        if (modes[i] == std::make_pair(curW, curH)) current = static_cast<int>(i);
    }
    return current;
}

// ---- THE GATEWAY'S CLOCKS AND WINDOW (platform/frontend.h) -----------
//
// Each is the plain SDL call, behind the gateway
// (`todo/classic-mac-port-1999.md` step 5): the tick truncated to 32 bits as
// a `Uint32` truncates it, the counter and its rate as SDL gives them.
std::uint32_t SdlFrontend::ticksMs() { return static_cast<std::uint32_t>(SDL_GetTicks()); }
std::uint64_t SdlFrontend::perfCounter() { return SDL_GetPerformanceCounter(); }
std::uint64_t SdlFrontend::perfFrequency() { return SDL_GetPerformanceFrequency(); }
void SdlFrontend::delayMs(std::uint32_t ms) { SDL_Delay(ms); }
std::string SdlFrontend::windowTitle() const {
    SDL_Window* w = active();
    const char* t = w ? SDL_GetWindowTitle(w) : nullptr;
    return t ? t : "";
}
void SdlFrontend::setWindowTitle(const std::string& t) {
    if (SDL_Window* w = active()) SDL_SetWindowTitle(w, t.c_str());
}
// The name field is real typing, so ask the host for characters. Not on
// the Vita: there SDL answers with the system's on-screen keyboard, which
// would cover the game from the first frame (`todo/vita-port.md` F4). Nor
// on Android - the Quest opens its keyboard under the panel at boot;
// the name field's keyboard is `todo/quest-port.md` step 6. Nor on the
// Switch, whose SDL shows libnx's inline keyboard the moment text input
// starts - up at launch, never again (the reader's report, 2026-11-25); its
// name field opens the system keyboard itself (`backends/switch/swkbd.cpp`).
void SdlFrontend::startTextInput() {
#if defined(__SWITCH__)
    SDL_StopTextInput();   // and put away anything SDL itself started
#elif !defined(__vita__) && !defined(__ANDROID__)
#  if defined(OMK_SDL3)
    if (SDL_Window* w = active()) SDL_StartTextInput(w);   // SDL3's is per window
#  else
    SDL_StartTextInput();
#  endif
#endif
}
// THE NAME FIELD'S KEYBOARD ON ANDROID (the Quest, step 6c): SDL's text
// input there IS the soft keyboard - `SDL_StartTextInput` makes SDLActivity
// focus its dummy edit and call `InputMethodManager.showSoftInput` - so it is
// started only while the field has the focus and stopped when the focus
// leaves, which is what kept it off at boot. The manifest's
// `oculus.software.overlay_keyboard` lets an immersive app show the system
// keyboard over the eyes. The letters come back as `SDL_TEXTINPUT`, BACKSPACE
// and RETURN as key events (`charmap`), so the field sees what a desktop sends.
void SdlFrontend::fieldKeyboard(bool on) {
#if defined(__ANDROID__)
    static int was = -1;
    if (was == (on ? 1 : 0)) return;
    was = on ? 1 : 0;
#  if defined(OMK_SDL3)
    if (SDL_Window* w = active()) { if (on) SDL_StartTextInput(w); else SDL_StopTextInput(w); }
#  else
    if (on) SDL_StartTextInput(); else SDL_StopTextInput();
#  endif
    std::printf("[in] the name field %s - the system keyboard %s\n", on ? "has the focus" : "lost the focus",
                on ? "asked for (SDL_StartTextInput)" : "put away (SDL_StopTextInput)");
#else
    (void)on;
#endif
}
std::string SdlFrontend::lastError() const {
    const char* e = SDL_GetError();
    return e ? e : "";
}

std::unique_ptr<Frontend> makeHostFrontend() { return std::make_unique<SdlFrontend>(); }
SdlFrontend& sdlFrontend(Frontend& f) { return static_cast<SdlFrontend&>(f); }

// ---- FULLSCREEN (`todo/options-menu.md` 1) ---------------------------
//
// The original is FULLSCREEN unless told otherwise: `[Preferences]
// window` is read into `byte_91030B` (0x0040F0ED), absent means 0, and
// the `WINDOW` word on the command line sets it to 1 (`03_win32.c`). It
// took the display mode itself (`DirectDraw` exclusive). This takes the
// DESKTOP's mode instead and scales the framebuffer into it at its own
// aspect - the framebuffer is still the resolution row 2 chose, so what
// is drawn is the same picture either way, only larger.
//
// Asked for BEFORE a window exists, it is a creation flag; after, it is
// a toggle (F11).
void SdlFrontend::setFullscreen(bool on) {
    fullscreen_ = on;
    if (SDL_Window* wnd = active()) {
#if defined(OMK_SDL3)
        SDL_SetWindowFullscreen(wnd, on);
#else
        SDL_SetWindowFullscreen(wnd, on ? static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u);
#endif
        std::printf("fullscreen: %s\n", on ? "on (F11 leaves it)" : "off");
    }
}

// The flags every window of the viewer carries. RESIZABLE because that is
// what macOS wants before it offers the green button's "Enter Full Screen"
// and the Window menu's entry for it - with the Spaces hint below, those
// go through SDL into the same desktop fullscreen F11 asks for. Every
// backend already fits the frame into whatever the window is (the software
// path's logical size, GLES's `destRect`, Vulkan's swapchain remake), so a
// dragged edge rescales the picture and changes no resolution.
std::uint32_t SdlFrontend::windowFlags() const {
    static const bool spaces = [] {
        SDL_SetHint("SDL_VIDEO_MAC_FULLSCREEN_SPACES", "1");
        return true;
    }();
    (void)spaces;
#if defined(OMK_SDL3)
    return SDL_WINDOW_RESIZABLE | (fullscreen_ ? SDL_WINDOW_FULLSCREEN : 0u);
#else
    return SDL_WINDOW_RESIZABLE | (fullscreen_ ? static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u);
#endif
}

// THE FRAMEBUFFER'S SIZE CHANGED - options row 2. A window is resized to
// it (fullscreen keeps the desktop and scales), and the software path's
// streaming texture is remade at the new size.
bool SdlFrontend::resize(int w, int h) {
    w_ = w; h_ = h;
    if (SDL_Window* wnd = active(); wnd && !fullscreen_) SDL_SetWindowSize(wnd, w, h);
    if (!ren_) return true;
    if (tex_) SDL_DestroyTexture(tex_);
    tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB565,
                             SDL_TEXTUREACCESS_STREAMING, w, h);
    logical();
    return tex_ != nullptr;
}

#if defined(__SWITCH__)
// THE DOCK (`todo/deko3d.md` D3). libnx keeps the operation mode, brought up
// to date by `appletMainLoop` (SDL's pump calls it) on the applet's
// OperationModeChanged message: 1920x1080 docked, 1280x720 handheld.
bool SdlFrontend::deviceDisplay(int& w, int& h) {
    // `OMK_SWITCH_FAKE_DOCK=N`: the mode taken as flipped from the Nth ask
    // to the 2Nth (one a frame) - the resize tried on a console that stays
    // in the hand
    static const long fake = omk::envInt("OMK_SWITCH_FAKE_DOCK", 0);
    static long asked = 0;
    ++asked;
    int docked = appletGetOperationMode() == AppletOperationMode_Console ? 1 : 0;
    if (fake > 0 && asked >= fake && asked < 2 * fake) docked ^= 1;
    w = docked ? 1920 : 1280;
    h = docked ? 1080 : 720;
    return true;
}
#endif

bool SdlFrontend::open(int w, int h, const std::string& title) {
    w_ = w; h_ = h;
#if defined(OMK_SDL3)
    if (!SDL_Init(SDL_INIT_VIDEO)) return false;
    win_ = SDL_CreateWindow(title.c_str(), w, h, windowFlags());
    if (!win_) return false;
    ren_ = SDL_CreateRenderer(win_, nullptr);
#else
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return false;
    win_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, w, h, windowFlags());
    if (!win_) return false;
    ren_ = SDL_CreateRenderer(win_, -1, 0);
#endif
    if (!ren_) return false;
    logical();
    // RGB565 all the way to the window: A3 fixes the reference framebuffer
    // at 16 bits, and uploading 565 directly is what keeps what is shown
    // identical to what a capture is diffed against. Asking SDL for 888
    // here would expand every pixel by the HOST's rule, which A3 measured
    // as not being bit replication.
    tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB565,
                             SDL_TEXTUREACCESS_STREAMING, w, h);
    return tex_ != nullptr;
}

bool SdlFrontend::pump(omk::HostInput& out) {
    out.text.clear();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
#if defined(OMK_SDL3)
        if (e.type == SDL_EVENT_QUIT) out.quit = true;
        else if (e.type == SDL_EVENT_TEXT_INPUT) out.text += e.text.text;
        else if (e.type == SDL_EVENT_KEY_DOWN) {
            // F11 is the viewer's own fullscreen toggle - no DIK code
            // the game binds, so it reaches no input word
            if (e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat)
                setFullscreen(!fullscreen_);
            const auto c = charmap().find(static_cast<int>(e.key.scancode));
            if (c != charmap().end()) out.text += c->second;
        }
#else
        if (e.type == SDL_QUIT) out.quit = true;
        else if (e.type == SDL_TEXTINPUT) out.text += e.text.text;
        else if (e.type == SDL_KEYDOWN) {
            if (e.key.keysym.scancode == SDL_SCANCODE_F11 && !e.key.repeat)
                setFullscreen(!fullscreen_);
            const auto c = charmap().find(
                static_cast<int>(e.key.keysym.scancode));
            if (c != charmap().end()) out.text += c->second;
        }
#endif
    }
    out.held.clear();
    int n = 0;
#if defined(OMK_SDL3)
    const bool* ks = SDL_GetKeyboardState(&n);
#else
    const Uint8* ks = SDL_GetKeyboardState(&n);
#endif
    for (const auto& [sc, dik] : keymap())
        if (sc < n && ks[sc]) out.held.insert(dik);

    // ---- THE MOUSE (`todo/omk-play.md` 97b) --------------------------
    //
    // The engine's codes come straight out of `Input_ReadOneControl`
    // (0x0043E360), whose mouse arm reads a DirectInput `DIMOUSESTATE`
    // and tests the button bytes in order: `& 0x80` -> **12**,
    // `& 0x8000` -> **13**, `& 0x800000` -> **14**. So 12 is the LEFT
    // button, and the shoot scheme binds `Tir` - the trigger - to it.
    //
    // MOTION IS NOT A BINDING. That function maps motion to codes 0 and 4
    // only on the JOYSTICK arm; the mouse arm reads buttons alone. So
    // mouse look is not part of the 14-slot word at all - it aims the
    // camera directly, which is how these phases play with a mouse.
    out.mouse.clear();
    out.mouseDX = 0; out.mouseDY = 0;
#if defined(OMK_SDL3)
    float mx = 0.0f, my = 0.0f;
    const auto mb = SDL_GetRelativeMouseState(&mx, &my);
    if (mb & SDL_BUTTON_MASK(SDL_BUTTON_LEFT))   out.mouse.insert(12);
    if (mb & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT))  out.mouse.insert(13);
    if (mb & SDL_BUTTON_MASK(SDL_BUTTON_MIDDLE)) out.mouse.insert(14);
    out.mouseDX = mx; out.mouseDY = my;
#else
    int mx = 0, my = 0;
    const Uint32 mb = SDL_GetRelativeMouseState(&mx, &my);
    if (mb & SDL_BUTTON(SDL_BUTTON_LEFT))   out.mouse.insert(12);
    if (mb & SDL_BUTTON(SDL_BUTTON_RIGHT))  out.mouse.insert(13);
    if (mb & SDL_BUTTON(SDL_BUTTON_MIDDLE)) out.mouse.insert(14);
    out.mouseDX = static_cast<float>(mx);
    out.mouseDY = static_cast<float>(my);
#endif
    readPad(out);
#if OMK_OPENXR
    omk::xr::readControllers(out);   // the Touch controllers (step 5)
#endif
    // the green button and the Window menu change the window behind F11's
    // back - take the state from the window, so the next F11 undoes it
    if (SDL_Window* wnd = active()) {
#if defined(OMK_SDL3)
        const bool fs = (SDL_GetWindowFlags(wnd) & SDL_WINDOW_FULLSCREEN) != 0;
#else
        const bool fs = (SDL_GetWindowFlags(wnd) & SDL_WINDOW_FULLSCREEN) != 0;
#endif
        if (fs != fullscreen_) {
            fullscreen_ = fs;
            std::printf("fullscreen: %s (by the window)\n", fs ? "on" : "off");
        }
    }
    return !out.quit;
}

// ---- THE GAMEPAD (`input/pad.h`, `todo/vita-port.md` F2) -----------------
//
// SDL's game controller, in positional terms (SOUTH is Xbox A and the
// PlayStation CROSS - which is also how SDL2 reports the Vita's own
// pad), handed on as `pad::Pad`; `pad::toDevices` then makes it the
// engine's JOYSTICK device. The subsystem is started HERE, lazily, rather
// than in `open`, because a Vulkan window never calls `open`. Every pad
// attached is read and merged, and one plugged in later is picked up.
#if OMK_OPENXR
bool SdlFrontend::headPose(omk::vr::HeadPose& out) { return omk::xr::headPose(out); }
bool SdlFrontend::paces() const { return omk::xr::running(); }
#endif

// Options row 2's list: the host's display modes - or, with a headset session
// running, the EYE sizes (`xr::eyeModes`)
int SdlFrontend::displayModes(int curW, int curH, std::vector<std::string>& names) {
#if OMK_OPENXR
    if (omk::xr::running()) return omk::xr::eyeModes(names);
#endif
    return optionDisplayModes(curW, curH, names);
}

// `gamecontrollerdb.txt`, the community's mapping file (or one's own line for an
// odd pad), beside the executable or in the directory the game runs from - both
// are read if both are there. Not shipped; SDL already knows the common pads.
// SDL also reads SDL_GAMECONTROLLERCONFIG from the environment by itself.
void SdlFrontend::loadPadMappings() {
    std::vector<std::string> paths;
#if defined(OMK_SDL3)
    if (const char* base = SDL_GetBasePath()) paths.push_back(std::string(base) + kPadMappingFile);
#else
    if (char* base = SDL_GetBasePath()) {
        paths.push_back(std::string(base) + kPadMappingFile);
        SDL_free(base);
    }
#endif
    paths.push_back(kPadMappingFile);
    if (paths.front() == paths.back()) paths.pop_back();
    for (const std::string& p : paths) {
        std::FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) continue;
        std::fclose(f);
#if defined(OMK_SDL3)
        const int n = SDL_AddGamepadMappingsFromFile(p.c_str());
#else
        const int n = SDL_GameControllerAddMappingsFromFile(p.c_str());
#endif
        std::printf("pad: %d mappings from %s\n", n, p.c_str());
    }
}

// Open what is attached and not open yet. `Open` on an open pad hands back the
// same object with its count raised, which is what tells them apart on every
// SDL this builds with - 2.0.3 on Tiger has no device-instance call.
void SdlFrontend::scanPads() {
#if defined(OMK_SDL3)
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; ++i) {
        if (SDL_GetGamepadFromID(ids[i])) continue;
        if (SDL_Gamepad* p = SDL_OpenGamepad(ids[i])) {
            pads_.push_back(p);
            std::printf("pad: %s\n", SDL_GetGamepadName(p));
        }
    }
    SDL_free(ids);
    if (!padUnmappedTold_) {
        int joys = 0;
        SDL_JoystickID* js = SDL_GetJoysticks(&joys);
        for (int i = 0; js && i < joys; ++i)
            if (!SDL_IsGamepad(js[i])) {
                padUnmappedTold_ = true;
                std::printf("pad: \"%s\" has no mapping and is not read - one line in %s adds it\n",
                            SDL_GetJoystickNameForID(js[i]), kPadMappingFile);
            }
        SDL_free(js);
    }
#else
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) {
            if (!padUnmappedTold_) {
                padUnmappedTold_ = true;
                std::printf("pad: \"%s\" has no mapping and is not read - one line in %s adds it\n",
                            SDL_JoystickNameForIndex(i), kPadMappingFile);
            }
            continue;
        }
        SDL_GameController* p = SDL_GameControllerOpen(i);
        if (!p) continue;
        if (std::find(pads_.begin(), pads_.end(), p) != pads_.end()) {
            SDL_GameControllerClose(p);   // the count this call raised
            continue;
        }
        pads_.push_back(p);
        std::printf("pad: %s\n", SDL_GameControllerName(p));
    }
#endif
}

void SdlFrontend::readPad(omk::HostInput& out) {
    out.pad = {};
    if (!padInit_) {
        padInit_ = true;
#if defined(OMK_SDL3)
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
#else
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
#endif
        loadPadMappings();
    }
    if (--padRescan_ <= 0) {
        padRescan_ = kPadRescanPumps;
        scanPads();
    }
#if defined(OMK_SDL3)
    for (std::size_t i = 0; i < pads_.size();) {
        SDL_Gamepad* pad = pads_[i];
        if (!SDL_GamepadConnected(pad)) {
            SDL_CloseGamepad(pad);
            pads_.erase(pads_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
        omk::pad::Pad one;
        const auto btn = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
        const auto axis = [&](SDL_GamepadAxis a) {
            return static_cast<int>(SDL_GetGamepadAxis(pad, a)) * 1000 / 32767; };
        const std::pair<SDL_GamepadButton, omk::pad::Button> map[] = {
            {SDL_GAMEPAD_BUTTON_SOUTH, omk::pad::South}, {SDL_GAMEPAD_BUTTON_EAST, omk::pad::East},
            {SDL_GAMEPAD_BUTTON_WEST, omk::pad::West}, {SDL_GAMEPAD_BUTTON_NORTH, omk::pad::North},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, omk::pad::LeftShoulder},
            {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, omk::pad::RightShoulder},
            {SDL_GAMEPAD_BUTTON_BACK, omk::pad::Back}, {SDL_GAMEPAD_BUTTON_START, omk::pad::Start},
            {SDL_GAMEPAD_BUTTON_DPAD_UP, omk::pad::DpadUp}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, omk::pad::DpadDown},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, omk::pad::DpadLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, omk::pad::DpadRight}};
        for (const auto& [b, m] : map) if (btn(b)) one.buttons |= m;
        one.lx = axis(SDL_GAMEPAD_AXIS_LEFTX);  one.ly = axis(SDL_GAMEPAD_AXIS_LEFTY);
        one.rx = axis(SDL_GAMEPAD_AXIS_RIGHTX); one.ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
        if (axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > omk::pad::kTriggerPress)  one.buttons |= omk::pad::LeftTrigger;
        if (axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > omk::pad::kTriggerPress) one.buttons |= omk::pad::RightTrigger;
        one.hasTriggers = SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        omk::pad::merge(out.pad, one);
    }
#else
    for (std::size_t i = 0; i < pads_.size();) {
        SDL_GameController* pad = pads_[i];
        if (!SDL_GameControllerGetAttached(pad)) {
            SDL_GameControllerClose(pad);
            pads_.erase(pads_.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
        omk::pad::Pad one;
        const auto btn = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
        const auto axis = [&](SDL_GameControllerAxis a) {
            return static_cast<int>(SDL_GameControllerGetAxis(pad, a)) * 1000 / 32767; };
        const std::pair<SDL_GameControllerButton, omk::pad::Button> map[] = {
#if defined(__SWITCH__)
            // BY LABEL ON A NINTENDO PAD: devkitPro's SDL2 maps the Switch's
            // buttons by POSITION (its "A" is the bottom button, Nintendo's
            // B), so the confirm sat on B and the back on A - the Vita's
            // layout (the reader's report, 2026-11-25). Nintendo's confirm is
            // A, the RIGHT button, and back is B: the two are swapped here.
            // X / Y keep their places (left = West, top = North).
            {SDL_CONTROLLER_BUTTON_B, omk::pad::South}, {SDL_CONTROLLER_BUTTON_A, omk::pad::East},
#else
            {SDL_CONTROLLER_BUTTON_A, omk::pad::South}, {SDL_CONTROLLER_BUTTON_B, omk::pad::East},
#endif
            {SDL_CONTROLLER_BUTTON_X, omk::pad::West}, {SDL_CONTROLLER_BUTTON_Y, omk::pad::North},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, omk::pad::LeftShoulder},
            {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, omk::pad::RightShoulder},
            {SDL_CONTROLLER_BUTTON_BACK, omk::pad::Back}, {SDL_CONTROLLER_BUTTON_START, omk::pad::Start},
            {SDL_CONTROLLER_BUTTON_DPAD_UP, omk::pad::DpadUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, omk::pad::DpadDown},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, omk::pad::DpadLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, omk::pad::DpadRight}};
        for (const auto& [b, m] : map) if (btn(b)) one.buttons |= m;
        one.lx = axis(SDL_CONTROLLER_AXIS_LEFTX);  one.ly = axis(SDL_CONTROLLER_AXIS_LEFTY);
        one.rx = axis(SDL_CONTROLLER_AXIS_RIGHTX); one.ry = axis(SDL_CONTROLLER_AXIS_RIGHTY);
        if (axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > omk::pad::kTriggerPress)  one.buttons |= omk::pad::LeftTrigger;
        if (axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > omk::pad::kTriggerPress) one.buttons |= omk::pad::RightTrigger;
#if !defined(__vita__)   // the Vita's own pad has no triggers, whatever a mapping says
        one.hasTriggers = SDL_GameControllerGetBindForAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT).bindType
                          != SDL_CONTROLLER_BINDTYPE_NONE;
#endif
        omk::pad::merge(out.pad, one);
    }
#endif
    // START is the menu key, read straight from `held` (`pad::kEscape`)
    if (out.pad.buttons & omk::pad::Start) out.held.insert(omk::pad::kEscape);
}

// `sub_490BB0`'s question to Windows: which character is on this key, here
std::string SdlFrontend::keyCap(int dik) const {
    for (const auto& [sc, d] : keymap()) {
        if (d != dik) continue;
#if defined(OMK_SDL3)
        const SDL_Keycode k = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(sc), SDL_KMOD_NONE, false);
#else
        const SDL_Keycode k = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(sc));
#endif
        // the interface's fonts are Latin-1
        if (k <= 0x20 || k > 0xFF || (k >= 0x7F && k < 0xA1)) return {};
        return std::string(1, static_cast<char>((k >= 'a' && k <= 'z') ? k - 'a' + 'A' : k));
    }
    return {};
}

// Grab the pointer for first-person aiming, and let it go again. Called
// when shoot mode's own camera comes and goes, not when the mode does -
// the two are not the same thing (issue 97a).
void SdlFrontend::setRelativeMouse(bool on) {
#if defined(OMK_SDL3)
    SDL_SetWindowRelativeMouseMode(win_, on);
#else
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
#endif
}

void SdlFrontend::present(const omk::Surface& fb) {
    // One upload of the finished framebuffer. No filtering; in a window
    // the window is the framebuffer's own size and nothing scales, and
    // fullscreen scales it to the desktop at its own aspect (`logical`).
    if (fb.w != w_ || fb.h != h_) resize(fb.w, fb.h);
    SDL_UpdateTexture(tex_, nullptr, fb.px.data(),
                      static_cast<int>(fb.w * sizeof(std::uint16_t)));
    SDL_RenderClear(ren_);
#if defined(OMK_SDL3)
    SDL_RenderTexture(ren_, tex_, nullptr, nullptr);
#else
    SDL_RenderCopy(ren_, tex_, nullptr, nullptr);
#endif
    SDL_RenderPresent(ren_);
}

// ---- THE MIXER -------------------------------------------------
//
// SDL's queue is a FIFO with no mixing, so a queued blip plays AFTER
// whatever is already there. Flushing the device before each one is fine
// while a blip is the only sound and wrong the moment music plays
// underneath: the first keypress would cut the track. So the device is driven by a CALLBACK that sums two things:
//
//   * the STREAM - the movie soundtrack, or the music - a ring buffer fed
//     as it is decoded;
//   * a few ONE-SHOT voices for the interface sounds.
//
// `PORTING` A8 rule 3 is satisfied because there is no ported mixer to
// step on: `Sound_Init` hands DirectSound a 22050/16/stereo primary buffer
// and DirectSound does the summing, so that half never had a portable
// counterpart (`src/audio/mixer.h`). This is the device's job, done here.
void SdlFrontend::feed(void* user, Uint8* out, int len) {
    auto* self = static_cast<SdlFrontend*>(user);
    AudioLock lk(self->amx_);
    self->mix_.mix(reinterpret_cast<float*>(out), static_cast<std::size_t>(len) / sizeof(float));
}

#if defined(OMK_SDL3)
void SdlFrontend::feed3(void* user, SDL_AudioStream* s, int more, int) {
    auto* self = static_cast<SdlFrontend*>(user);
    if (more <= 0) return;
    // whole frames, rounded up: SDL asks again for what is still short
    const int frame = static_cast<int>(sizeof(float)) * self->achan_;
    const int bytes = (more + frame - 1) / frame * frame;
    self->abuf_.assign(static_cast<std::size_t>(bytes) / sizeof(float), 0.0f);
    feed(user, reinterpret_cast<Uint8*>(self->abuf_.data()), bytes);
    SDL_PutAudioStreamData(s, self->abuf_.data(), bytes);
}
#endif

bool SdlFrontend::openAudio(int rate, int channels) {
    // One device, not one per movie: reopening it per file was how the
    // previous movie's audio kept playing under the next.
#if defined(OMK_SDL3)
    if (astream_) return true;
#else
    if (adev_) return true;
#endif
    arate_ = rate; achan_ = channels;
    SDL_AudioSpec want{};
    want.freq = rate;
#if defined(OMK_SDL3)
    // SDL3's spec is the format alone - native-order floats (`SDL_AUDIO_F32`
    // is the host's order there) - and the callback is the stream's
    want.format = SDL_AUDIO_F32;
    want.channels = channels;
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");   // SDL2's `samples`
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    astream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want,
                                         &SdlFrontend::feed3, this);   // MIXED, not queued
    if (!astream_) return false;
    SDL_ResumeAudioStreamDevice(astream_);
    // what the DEVICE runs at - the stream converts to it
    SDL_AudioSpec got{};
    int frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(astream_), &got, &frames))
        std::printf("audio: device %d Hz, %d channels, %d frames a period (SDL3: the stream converts from "
                    "%d Hz, %d)\n", got.freq, got.channels, frames, rate, channels);
    return true;
#else
    // native-order floats, which is what the mixer hands over: AUDIO_F32 is
    // LITTLE-endian in SDL2, so on a big-endian Mac every sample played
    // byte-reversed - noise on PowerPC
    want.format = AUDIO_F32SYS;
    want.channels = static_cast<Uint8>(channels);
    want.samples = 1024;
    want.callback = &SdlFrontend::feed;   // MIXED, not queued
    want.userdata = this;
    if (SDL_Init(SDL_INIT_AUDIO) != 0) return false;
    SDL_AudioSpec got{};
    adev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    if (!adev_) return false;
    SDL_PauseAudioDevice(adev_, 0);
    std::printf("audio: device %d Hz, %d channels, %d frames a period\n", got.freq, got.channels, got.samples);
    return true;
#endif
}

bool SdlFrontend::reopenAudio(int rate, int channels) {
#if defined(OMK_SDL3)
    const bool open = astream_ != nullptr;
#else
    const bool open = adev_ != 0;
#endif
    if (open && arate_ == rate && achan_ == channels) return true;
    if (open) {
        // CLOSED before anything is dropped: closing waits for the
        // callback, so nothing reads the buffers below while they clear
#if defined(OMK_SDL3)
        SDL_DestroyAudioStream(astream_);
        astream_ = nullptr;
#else
        SDL_CloseAudioDevice(adev_);
        adev_ = 0;
#endif
        AudioLock lk(amx_);
        mix_.clear();
    }
    return openAudio(rate, channels);
}

void SdlFrontend::setMusicGain(float g) {
    AudioLock lk(amx_);
    mix_.setMusicGain(g);
}

void SdlFrontend::queueAudio(std::span<const float> s) {
    if (s.empty()) return;
    AudioLock lk(amx_);
    // NO DEVICE, NOTHING QUEUED (todo/optimization.md step 5). With no
    // device the callback that consumes the stream never runs and
    // `queuedSeconds` answers 0 for ever, so the music's "keep a second
    // queued" asked for another second EVERY frame and a headless run grew
    // this vector by ~1 MB a frame - 45 MB after 117 frames. Nothing could
    // ever have played it; with a device open this changes nothing.
#if defined(OMK_SDL3)
    const bool open = astream_ != nullptr;
#else
    const bool open = adev_ != 0;
#endif
    if (!open) {
        if (!droppedToldOnce_) {
            droppedToldOnce_ = true;
            std::printf("audio: no device - the stream is dropped, not queued\n");
        }
        return;
    }
    mix_.queue(s);
}

// Every play SHARES its samples (`Shot::pcm`): a caller's own span is
// copied once, BEFORE the lock, a vector is taken, and a shared sample -
// an effect out of the cache - costs the play nothing.
int SdlFrontend::playSound(std::span<const float> s, bool loop,
              float gain) {
    if (s.empty()) return -1;
    return playSound(std::make_shared<const std::vector<float>>(s.begin(), s.end()),
                     loop, gain);
}

int SdlFrontend::playSound(std::vector<float>&& s, bool loop,
              float gain) {
    if (s.empty()) return -1;
    return playSound(std::make_shared<const std::vector<float>>(std::move(s)), loop, gain);
}

int SdlFrontend::playSound(std::shared_ptr<const std::vector<float>> s, bool loop,
              float gain) {
    if (!s || s->empty()) return -1;
    // what the cap pushes out is freed AFTER the lock, not under it
    std::shared_ptr<const void> dropped;
    AudioLock lk(amx_);
    return mix_.play(std::move(s), loop, gain, &dropped);
}

int SdlFrontend::playSound(std::shared_ptr<const omk::DeviceSound> s, bool loop,
              float gain) {
    if (!s || !s->size) return -1;
    std::shared_ptr<const void> dropped;
    AudioLock lk(amx_);
    return mix_.play(std::move(s), loop, gain, &dropped);
}

int SdlFrontend::openSound(int channels, int rate, std::size_t frames, float gain) {
    if (arate_ <= 0) return -1;
    std::shared_ptr<const void> dropped;
    AudioLock lk(amx_);
    return mix_.open(channels, rate, frames, arate_, gain, &dropped);
}

void SdlFrontend::feedSound(int handle, std::span<const std::int16_t> pcm) {
    if (handle < 0 || pcm.empty()) return;
    AudioLock lk(amx_);
    mix_.feed(handle, pcm);
}

void SdlFrontend::stopSound(int handle) {
    if (handle < 0) return;
    AudioLock lk(amx_);
    mix_.stop(handle);
}

void SdlFrontend::setSoundGain(int handle, float gain) {
    if (handle < 0) return;
    AudioLock lk(amx_);
    mix_.setGain(handle, gain);
}

double SdlFrontend::soundPlayedSeconds(int handle) {
    if (handle < 0 || arate_ <= 0) return -1.0;
    AudioLock lk(amx_);
    const long long p = mix_.played(handle);
    return p < 0 ? -1.0 : static_cast<double>(p) / (arate_ * achan_);
}

void SdlFrontend::flushAudio() {
    AudioLock lk(amx_);
    mix_.flush();
}

double SdlFrontend::queuedSeconds() {
    AudioLock lk(amx_);
    const double per = arate_ > 0 ? 1.0 / (arate_ * achan_) : 0.0;
    return static_cast<double>(mix_.queued()) * per;
}

void SdlFrontend::close() {
#if defined(OMK_SDL3)
    if (astream_) SDL_DestroyAudioStream(astream_);
#else
    if (adev_) SDL_CloseAudioDevice(adev_);
#endif
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    pads_.clear();   // SDL_Quit closes them
    SDL_Quit();
}

// The framebuffer is the LOGICAL size and SDL fits it into whatever the
// window is, letterboxed - which is a no-op in a window of the same size.
void SdlFrontend::logical() {
    if (!ren_) return;
#if defined(OMK_SDL3)
    SDL_SetRenderLogicalPresentation(ren_, w_, h_, SDL_LOGICAL_PRESENTATION_LETTERBOX);
#else
    SDL_RenderSetLogicalSize(ren_, w_, h_);
#endif
}

}  // namespace omk
