// SPDX-License-Identifier: GPL-3.0-or-later
// The resolved game settings, and where each one came from.
//
// The game keeps its options in TWO places, and a port has to know which is
// which (`todo/options-config.md`, GAME_STATE 8a):
//
//   * the `.ini` - 65 `[Preferences]` keys read with `GetPrivateProfileStringA`
//     at boot, written by the setup dialog `Runtime.exe CONFIG` opens;
//   * the SAVE FILE's 3496-byte header - the global `byte_90E180`, which
//     `Game_WriteSave` rewrites on every slot save and `SaveDir_Load` reads
//     back.  This is what the options MENU edits, and it carries all 74 rows'
//     state including the three control-scheme tables.
//
// They overlap on three of the five graphical rows (`clipdistance`,
// `displaysky`, `displayshadows`).  The ini is what the game boots with and
// the header is what the menu last wrote, so the header is the LATER of the
// two and wins for anything the player has touched:
//
//     defaults (sub_41F4C0)  <-  [Preferences]  <-  the save header
//
// `Source` records which of the three actually supplied each field, because a
// setting that silently came from the wrong place is the kind of error that
// only shows up as "the config file does nothing".
//
// TWO SETTINGS HAVE NO INI KEY: the crowd density (row 6) and the level of
// detail (row 7).  They are in the save header, so a player who has saved has
// them - but a fresh tree with only a config file has no way to say them.
// This port adds an `[Options]` section of ITS OWN for those two, which is
// marked as this port's addition wherever it appears; it sits at the ini's
// precedence level, so a save still wins.
//
// AND A THIRD SECTION, `[Enhancements]`, FOR WHAT THE ORIGINAL NEVER HAD.
// `[Options]` stands in for real menu rows; `[Enhancements]` is for options
// the 1999 renderer has no state for at all - the first is anti-aliasing,
// which `sub_4638C0` explicitly turns OFF (`docs/ASSETS.md` 4). Everything
// in it defaults to OFF, because the replica is judged against the original
// and an enhancement on by default would make every comparison a comparison
// against something the game never drew. The save header cannot carry them,
// so the ini and the command line are their only sources.
#pragma once

#include "platform/options.h"
#include "script/savefile.h"

#include <cstdlib>
#include <optional>
#include <string>

namespace omk {

// The world unit is an INCH and the clip distance is in METRES - the engine
// converts with this exact literal (`04_sys.c`, `05_sys.c`), which is 1/0.0254.
inline constexpr double kInchesPerMetre = 39.37007874015748;

struct Settings {
    enum class Source { Default, Ini, Save };

    SettingsBlock v{};
    // Per field, whichever source last wrote it.  Only the fields either the
    // ini or the header can carry are listed.
    Source clipDistance = Source::Default;
    Source sky = Source::Default;
    Source shadows = Source::Default;
    Source screen = Source::Default;
    Source streetActivity = Source::Default;
    Source levelOfDetail = Source::Default;
    Source mouseSensitivity = Source::Default;
    Source volumes = Source::Default;
    Source bindings = Source::Default;

    // `[Preferences] window`, the game's own key: 0x0040F0ED reads it into
    // `byte_91030B` and a nonzero value is a WINDOW, zero FULLSCREEN. The
    // original treats an ABSENT key as 0 - fullscreen - and so does a `WINDOW`
    // word on its command line the other way. This viewer keeps a window when
    // nothing says otherwise, because it is also an instrument run headless
    // by the checks; `window = 0` or `--fullscreen` asks for the game's.
    bool   fullscreen = false;
    Source fullscreenSource = Source::Default;

    // ---- [Enhancements] - OFF unless the file or a flag says so ----------
    // (all but `texturefiltering`'s bilinear, which is the original's own -
    // see below; the key lives here because its other two values do not)
    // `antialiasing = N`: MSAA samples per pixel, 0 off, else 2/4/8. Only the
    // Vulkan backend honours it; the software reference stands where D3D
    // stood and draws what the original drew.
    int    antiAliasing = 0;
    Source antiAliasingSource = Source::Default;
    // `texturefiltering = nearest|bilinear|trilinear` (or 0|1|2). NOT an
    // enhancement at 1, and the one key of this section that is on by
    // default, because the default is what the original does: the original's device set-up has two
    // arms (`sub_4638C0`, docs/ASSETS.md 4), and the HARDWARE one - a 3D
    // card, the boot default - sets MAG/MIN LINEAR with MIP NONE, while the
    // SOFTWARE devices sample POINT. So 1 is the default, the GPU backends
    // draw it as the card did, and the software reference declines it and
    // point-samples as the software devices did. 0 is the software devices'
    // picture on a GPU backend; 2, a generated mip chain, is the enhancement.
    int    textureFilter = 1;
    Source textureFilterSource = Source::Default;
    // `anisotropy = N` (1..16, 1 off): with trilinear only.
    int    anisotropy = 1;
    Source anisotropySource = Source::Default;
    // `shadowquality = classic|fitted|mapped` (or 0|1|2), and it is
    // SUBORDINATE to the game's own option row 5: `v.shadows` says whether a
    // character casts one at all, this says how it is drawn. 0 is what the
    // engine draws - a flat quad per bone laid at the height probed under the
    // bone's own centre - so the default changes nothing.
    int    shadowQuality = 0;
    Source shadowQualitySource = Source::Default;
    // `lighting = pervertex|perpixel` (or 0|1). 0 is what the engine does -
    // the `.3DO` lights applied per VERTEX and to the procedural crowd alone,
    // which is where all eight of `sub_4380B0`'s call sites are. 1 evaluates
    // the same law per fragment and lets every character receive it.
    int    lighting = 0;
    Source lightingSource = Source::Default;
    // `supersampling = N` (1 off, 2, 4): render the frame N times larger each
    // way and average it down. NOT the same as MSAA - that samples geometry
    // edges, and this game's aliasing is mostly texture (256x256 atlases
    // sampled POINT) and CUTOUT, whose silhouette is a colour key inside a
    // triangle where MSAA never looks.
    int    supersample = 1;
    Source supersampleSource = Source::Default;

    // `uiscaling = nearest|linear`: the interface is authored at 640x480 and
    // `I2D_ScaleX/Y` scale its coordinates to whatever the display is, so any
    // display but 640x480 STRETCHES every interface bitmap - and DirectDraw's
    // `Blt`, which is what the original stretches with, takes one texel.
    // `linear` filters that stretch. The only enhancement in this section
    // that is not the Vulkan backend's: the interface is composed on the CPU
    // for both backends, so this one reaches the software renderer too.
    int    uiScaling = 0;
    Source uiScalingSource = Source::Default;

    // `textscaling = game|fit`: the original scales the interface's
    // COORDINATES to the display (`I2D_ScaleX/Y`) but draws every glyph at its
    // native size, so text shrinks as the resolution grows - a sixth of its
    // 640x480 size at 4K. `fit` scales the glyphs too, by the smaller of
    // width/640 and height/480, so the text keeps its proportion to the
    // layout (`TextLayout::setGlyphScale`). Filtered when `uiscaling` is.
    int    textScaling = 0;
    Source textScalingSource = Source::Default;

    // `radar = game|always`: shoot mode's MINIMAP (`ui/radar.h`). The game
    // shows it only when a script's op 146 turns it on - bare in the Archives
    // (AREA 63 and 67), and in the seven other arenas only when the player
    // carries object 980, "Radar activé", which nothing in the shipped game
    // gives - or when the robot's HUD (screen 33) opens. `always` draws it in
    // every shoot phase whose area has a radar file. Off by default, because
    // it is not what the game shows.
    bool   radarAlways = false;
    Source radarSource = Source::Default;

    // `framerate = N`: the viewer's presentation cap in frames per second,
    // 30 by default. The ORIGINAL has no cap at all - `Game_RunLoop` runs a
    // frame whenever the pump is idle, and the fullscreen `Flip` waits only
    // for the vertical blank - so on a fast machine it ran at the monitor's
    // rate with a delta of `30 / fps`. The port's 30 is its own; this lifts
    // it. The simulation is untouched: it already steps on the measured
    // delta (todo/sixty-fps.md; `todo/enhancements.md` 11).
    int    frameRate = 30;
    Source frameRateSource = Source::Default;

    // `animation = game|smooth`: bodies posed from the truncated key, as
    // `Anim_ApplyNodeFrame`'s `_ftol` does, or slerped between two keys by
    // the clock's fraction. Only visible above 30 fps, where the engine's
    // poses step at 30 while its root motion is fractional
    // (`todo/enhancements.md` 12, `actor/pose.h`).
    bool   smoothAnimation = false;
    Source smoothAnimationSource = Source::Default;

    // `clipdistance = 0` under `[Enhancements]`: UNLIMITED DRAW DISTANCE.
    //
    // Row 3 is a CAP in metres and its five values stop at 200 (`clipInches`
    // below); the engine has no unlimited setting, so this is genuinely new
    // and, like the rest of this section, off unless asked. Note that the KEY
    // NAME is deliberately the option's own - it is that option pushed past
    // the range the menu offers - but it is read from `[Enhancements]` only:
    // a 0 under `[Preferences]` is a bad value and is still clamped to 1.
    //
    // What it lifts, and what it does NOT: the visible-set walk's distance
    // test and the FOG, because the fog's range IS the clip distance (start
    // at a quarter of it, end at it), so an unlimited distance leaves the fog
    // nothing to fade over and it goes off. It does not touch the bucket
    // key's two depth splits - `bucketKey`'s 0x80 and 0x1000, which decide
    // draw ORDER rather than draw distance, and which the world draw does not
    // apply at all today.
    bool   unlimitedDrawDistance = false;
    Source unlimitedDrawSource = Source::Default;

    // `all = max` under `[Enhancements]`: turn every enhancement up as far as
    // it goes, in ONE key, without having to know what the list currently is.
    //
    // "as far as it goes" is asked for rather than computed: MSAA and
    // anisotropy are capped by the DEVICE, and both backends already reduce a
    // request they cannot meet and say so, so the maximum is expressed by
    // asking for the largest defined value. The rest have a fixed top.
    //
    // It is a BASE, not an override: a specific key or flag beats it, whatever
    // the order. And it touches nothing outside `[Enhancements]` - the game's
    // own option rows are not enhancements and this must never move them.
    bool   enhanceAll = false;

    // ---- [Remaster] - what OVERRIDES authored art, OFF unless named -------
    // (`todo/remaster.md`). A section of its own, apart from `[Enhancements]`
    // and never touched by `all = max`: an enhancement draws the game's own
    // data better, a remaster feature replaces some of it.
    //
    // `texturepack = DIR`: a directory of replacement textures
    // (`o3de/texpack.h`), drawn by the Vulkan and GLES backends. Empty is off.
    std::string texturePack;
    Source texturePackSource = Source::Default;
    // `uipack = DIR`: the INTERFACE PACK (`ui/uipack.h`) - the 640x480
    // bitmaps drawn from upscaled ones when enlarged. Empty is off.
    std::string uiPack;
    Source uiPackSource = Source::Default;
    // `fontpack = DIR`: the FONT PACK (`ui/fontpack.h`) - the faces' glyphs
    // drawn finer where `textscaling fit` enlarges them. Empty is off.
    std::string fontPack;
    Source fontPackSource = Source::Default;
    // `filmpack = DIR`: the FILM PACK (`platform/filmpack.h`) - the intro
    // films played from upscaled copies. Empty is off.
    std::string filmPack;
    Source filmPackSource = Source::Default;
    // `bloom = S`: a glow from the pack's LIGHT MAPS (`<key>_e.png`), S the
    // strength (the previews' 1.3), 0 off. Needs a texture pack with light
    // maps; Vulkan and GLES only.
    float  bloom = 0.0f;
    Source bloomSource = Source::Default;
    // `grade = DIR`: a colour grade per city, DIR's `.cube` files
    // (`o3de/colourgrade.h`). Empty is off.
    std::string grade;
    Source gradeSource = Source::Default;
    // `dir = DIR`: THE REMASTER PRESET - the three above from one folder:
    // its `pack/` (or `full/pack/`, `tools/omktexpack.py export full`'s), the
    // bloom at the previews' 1.3, its `grades/`. A BASE, as `all = max` is for
    // `[Enhancements]`: any specific key or flag beats it.
    std::string remasterDir;
    Source remasterDirSource = Source::Default;
    // `water = S`: the WATER REFLECTS (`o3de/renderer.h` drawWithWater), S
    // the reflection's strength, 0 off; Vulkan and GLES only.
    float  water = 0.0f;
    Source waterSource = Source::Default;
    // `floors = S`: the FLOORS the grades' `floors.txt` lists reflect
    // (`o3de/floorreflect.h`), S times each one's strength. 0 = off.
    float  floors = 0.0f;
    Source floorsSource = Source::Default;
    // `reflections = N`: how many floor LEVELS mirror a frame (the weather
    // list's 9, `o3de/floorreflect.h` chooseFloorSecond) - 0 none (the wet
    // film stays), 1 the level below the eye, 2 that and a second (a walkway
    // above the street, a square below it), a second pass where there is one.
    // Unset: 1, as before; the preset's 2. The water's is its own (`water`).
    float  reflections = 1.0f;
    Source reflectionsSource = Source::Default;
    // `wet = S`: the game's weather ON THE GROUND (`o3de/wetfloor.h`): its RAIN
    // wets the floors under the open sky while the shower falls, and where its
    // SNOW falls, snow lies on them; S their strength. 0 = off.
    float  wet = 0.0f;
    Source wetSource = Source::Default;
    // `rain3d = S`: the game's RAIN and SNOW drawn IN THE SCENE
    // (`playremaster_rain.cpp`) - walls hide them, a roof stops them, the set's
    // lights light them, the sky darkens with the shower - S their brightness. 0 = off.
    float  rain3d = 0.0f;
    Source rain3dSource = Source::Default;
    // `mist = S`: the MIST, a height fog in the set's fog colour (`View::mist`). 0 = off.
    float  mist = 0.0f;
    Source mistSource = Source::Default;
    // `upscale = F`: THE UPSCALE, the frame drawn F times smaller each way and
    // brought up by AMD FSR 1 (`Renderer::setUpscale`), 1..3. 1 = off. On
    // deko3d the MOST: the frame's own is dynamic (`setUpscaleDynamic`).
    float  upscale = 1.0f;
    Source upscaleSource = Source::Default;
    // `preload = M`: THE PRELOAD RADIUS - the sets behind every door within M
    // metres (two hops: an airlock and what is beyond it) prepared on a thread
    // and their textures put on the GPU ahead, released past M + 10. 0 off.
    // More memory for no load on arriving; the `--remaster` preset's 15.
    float  preload = 0.0f;
    Source preloadSource = Source::Default;
    // `bodylight = S`: the BODIES LIT BY THEIR SURROUNDINGS (`o3de/lightprobe.h`),
    // S the tint's strength, 0 off; Vulkan and GLES only.
    float  bodyLight = 0.0f;
    Source bodyLightSource = Source::Default;
    // `fxlight = S`: the EMITTERS LIGHT (`o3de/emitterlight.h`) - the set's
    // flames and glows become point lights, S their strength, 0 off; Vulkan
    // and GLES only.
    float  fxLight = 0.0f;
    Source fxLightSource = Source::Default;
    // `relief = S`: the RELIEF - the textures' brightness read as height under
    // the emitters' point lights (`View::relief`), S its strength, 0 off.
    float  relief = 0.0f;
    Source reliefSource = Source::Default;
    // `smooth = S`: THE ROUNDED BODIES - each character triangle split 3x3 and
    // pulled toward its corners' normals by S (`o3de/smoothbody.h`). 0 = off.
    float  smooth = 0.0f;
    Source smoothSource = Source::Default;
    // `smoothskip = A,B`: the models the rounding leaves as they are, by name
    // - the way out for one that suffers, the rest still rounded
    std::string smoothSkip;
    Source smoothSkipSource = Source::Default;
    // `ao = S`: the AMBIENT OCCLUSION at contacts, from the frame's depth
    // (`Renderer::setAmbientOcclusion`), S its strength, 0 off. Vulkan only.
    float  ao = 0.0f;
    Source aoSource = Source::Default;
    // `mode = original|remaster`: the REMASTER'S SWITCH (`todo/graphics-menu.md`
    // B) - OMK's options menu and F10 write it. `original` arms every
    // `[Remaster]` key above as `remaster`, the default, does, and starts with
    // the original's look shown (`playremaster_mode.cpp`): F10 brings the
    // remaster's. A switch over the keys, not a key of its own to configure.
    bool   remasterOn = true;
    Source remasterModeSource = Source::Default;

    // ---- [OMK] - this port's own interface ---------------------------------
    // `language = fr|en`: the LANGUAGE OF OMK'S OWN MENU ROWS (`ui/omktext.h`,
    // `engine/lang/omk-menu.ini`). The game's own rows are the installed
    // copy's `IAM\Options`, whose language neither the data nor the exe names
    // - so this is set by hand. French, as the shipped data is.
    std::string language = "fr";
    Source languageSource = Source::Default;
    // `resolution = auto|WxH`: the frame's size on a device with one of its
    // own (`Frontend::deviceDisplay` - the Switch: 1280x720 handheld,
    // 1920x1080 docked). `auto`, the default, follows the device, docked or
    // not; a size holds it. Written by options row 2 on such a device (its
    // `Auto` entry or a size) - the save header's `+12`/`+14` cannot say
    // it: every save there carries the size that RAN. Ignored elsewhere.
    // 0x0 is `auto` (or unset).
    int resolutionW = 0, resolutionH = 0;
    Source resolutionSource = Source::Default;
    // `renderer = gles|deko3d`: THE SWITCH'S GPU BACKEND, for the NRO that
    // carries both (`backends/sdl/playgpu_switch.cpp`, `todo/deko3d.md`) -
    // read when the window opens, written by options row 8 for the next
    // start. GLES, the default. `OMK_RENDERER` beats it. Ignored elsewhere.
    std::string renderer = "gles";
    Source rendererSource = Source::Default;

    // ---- [Restored] - what the 1999 game PLANNED and never shipped ----------
    // Neither an enhancement (the original meant these) nor the remaster's
    // (they override no art). `todo/restore-weather.md`.
    // `weather = 0|1`: THE RESTORED WEATHER (`o3de/weather.h`) - Qalisar's and
    // Lahoreh's showers (their messages 23/24 and tracks 120/121 authored, their
    // AREA type 0) and type 3's sand (its arm complete behind the caller's
    // bit-4 test). Off by default; the remaster preset turns it on unless this
    // key or `--restore-weather` says otherwise.
    int    restoredWeather = 0;
    Source restoredWeatherSource = Source::Default;

    // whether any `[Remaster]` key asks for something: a build without
    // OMK_REMASTER says it ignores them (`playremaster_off.cpp`; the audit's
    // bug 5 - only the preset and the texture pack were named)
    bool anyRemaster() const {
        return !texturePack.empty() || !uiPack.empty() || !fontPack.empty() || !filmPack.empty() ||
               !grade.empty() || !remasterDir.empty() || !smoothSkip.empty() || bloom > 0.0f || water > 0.0f ||
               floors > 0.0f || wet > 0.0f || rain3d > 0.0f || mist > 0.0f || upscale > 1.0f || preload > 0.0f || ao > 0.0f || relief > 0.0f ||
               smooth > 0.0f || fxLight > 0.0f || bodyLight > 0.0f;
    }

    // ---- what the clip distance DERIVES, all in world units (inches) ----
    //
    // `sub_440BE0(scene, D, 1)` writes three floats on the scene, and D is
    // `clipdistance * kInchesPerMetre`:
    //
    //     +340 = D            the far distance
    //     +328 = D * 0.25     `bucketKey`'s nearSplit, and the FOG START
    //     +332 = D * 0.95     `bucketKey`'s farSplit
    //
    // The per-set path (`05_sys.c`) shows the option is a CAP rather than a
    // value: a set's own clip distance is used unless it is 0 or exceeds the
    // option, in which case the option wins.  So this can only ever reduce.
    double clipInches() const { return static_cast<double>(v.clipDistance) * kInchesPerMetre; }
    double nearSplit()  const { return clipInches() * 0.25; }
    double farSplit()   const { return clipInches() * 0.95; }
    // The fog is LINEAR (`D3DRENDERSTATE_FOGTABLEMODE` 3) with density 1.0,
    // from `+328` to `+340` - so it ENDS at the clip distance, not at the
    // 0.95 split.  Not drawn yet; step 4 of `todo/options-config.md`.
    double fogStart()   const { return nearSplit(); }
    double fogEnd()     const { return clipInches(); }
};

// An anti-aliasing request folded onto what a backend can be asked for:
// 0 (or 1) is off, anything else the largest of 2/4/8 not above it.
inline int msaaSamples(int n) { return n < 2 ? 0 : n < 4 ? 2 : n < 8 ? 4 : 8; }

// A texture-filter word onto the mode a backend is asked for: 0 nearest,
// 1 bilinear, 2 trilinear; -1 for a word that is none of them, so a typo
// does not silently become the default.
inline int textureFilterMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "nearest" || w == "point" || w == "off") return 0;
    if (w == "1" || w == "bilinear" || w == "linear") return 1;
    if (w == "2" || w == "trilinear" || w == "mipmap" || w == "mipmaps") return 2;
    return -1;
}
inline const char* textureFilterName(int m) {
    return m <= 0 ? "nearest" : m == 1 ? "bilinear" : "trilinear";
}

// A shadow-quality word onto its mode: 0 classic, 1 fitted, 2 mapped; -1 for
// a word that is none of them, so a typo does not silently become classic.
inline int shadowQualityMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "classic" || w == "off" || w == "original") return 0;
    if (w == "1" || w == "fitted" || w == "ground") return 1;
    if (w == "2" || w == "mapped" || w == "shadowmap") return 2;
    return -1;
}
inline const char* shadowQualityName(int m) {
    return m <= 0 ? "classic" : m == 1 ? "fitted" : "mapped";
}

// A lighting word onto its mode: 0 per vertex (the engine's), 1 per pixel;
// -1 for a word that is neither.
inline int lightingMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "pervertex" || w == "vertex" || w == "classic") return 0;
    if (w == "1" || w == "perpixel" || w == "pixel") return 1;
    return -1;
}
inline const char* lightingName(int m) { return m <= 0 ? "pervertex" : "perpixel"; }

// The interface-scaling word: 0 nearest (the original's stretch), 1 linear;
// -1 for a word that is neither, so a typo is reported rather than taken as
// the default.
inline int uiScalingMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "nearest" || w == "point" || w == "off") return 0;
    if (w == "1" || w == "linear" || w == "bilinear" || w == "filtered") return 1;
    return -1;
}
inline const char* uiScalingName(int m) { return m <= 0 ? "nearest" : "linear"; }

// The text-scaling word: 0 game (glyphs at their native size), 1 fit; -1 for
// a word that is neither.
inline int textScalingMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "game" || w == "original" || w == "off" || w == "native") return 0;
    if (w == "1" || w == "fit" || w == "on" || w == "scaled") return 1;
    return -1;
}
inline const char* textScalingName(int m) { return m <= 0 ? "game" : "fit"; }

// The radar word: 0 the game's own switch, 1 always; -1 for neither.
inline int radarMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "game" || w == "original" || w == "off") return 0;
    if (w == "1" || w == "always" || w == "on") return 1;
    return -1;
}
inline const char* radarName(int m) { return m <= 0 ? "game" : "always"; }

// `animation`: 0 game (the truncated key), 1 smooth; -1 for anything else.
inline int animationMode(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "0" || w == "game" || w == "original" || w == "off") return 0;
    if (w == "1" || w == "smooth" || w == "on") return 1;
    return -1;
}

// `framerate`: 30..240 frames per second, or `game` for the port's 30.
// -1 for anything else.
inline int frameRateValue(std::string w) {
    for (auto& c : w) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    while (!w.empty() && (w.back() == ' ' || w.back() == '\t')) w.pop_back();
    while (!w.empty() && (w.front() == ' ' || w.front() == '\t')) w.erase(w.begin());
    if (w == "game" || w == "original") return 30;
    if (w.empty() || w.find_first_not_of("0123456789") != std::string::npos) return -1;
    const int v = std::atoi(w.c_str());
    return v >= 30 && v <= 240 ? v : -1;
}

// THE TOP OF EACH ENHANCEMENT, in one place, so `all = max` and
// `--enhance-all` cannot drift apart from each other or from the parsers.
// The two the DEVICE caps are asked for at their largest defined value; the
// backend reduces what it cannot meet and reports it.
inline constexpr int kMaxAntiAliasing  = 8;   // msaaSamples() clamps here
inline constexpr int kMaxTextureFilter = 2;   // trilinear
inline constexpr int kMaxAnisotropy    = 16;
inline constexpr int kMaxShadowQuality = 2;   // mapped
inline constexpr int kMaxLighting      = 1;   // per pixel
// 4 means SIXTEEN times the fill. It is the top the parser accepts - and it is
// NOT part of `all = max`: at 4K it costs 120 -> 21.5 fps on an M3 for an edge that 4K pixels and MSAA already smooth, while every
// other enhancement together held 120. So it is asked for by name only,
// `supersampling = N` or `--ssaa N`.
inline constexpr int kMaxSupersample   = 4;
inline constexpr int kMaxUiScaling     = 1;   // linear
inline constexpr int kMaxTextScaling   = 1;   // fit
inline constexpr int kMaxUnlimitedDraw = 1;   // the cap lifted
inline constexpr int kMaxRadar         = 1;   // always
// 60, not 240: "as high as it goes" for a cap is the display's refresh, which
// a GPU backend's FIFO swapchain already enforces, and 60 is what was asked.
inline constexpr int kMaxFrameRate     = 60;
inline constexpr int kMaxAnimation     = 1;   // smooth
// The top of row 3's five values, and the furthest the ENGINE ever puts the
// clip distance. Kept as a named number because `all = max` has to say what
// "unlimited" replaces, and because a check quotes it.
inline constexpr int kMaxOptionClipMetres = 200;

// THE PLATFORM'S `all = max` (the reader, 2026-11-26: "a default
// configuration adapted to the platform, without changing the PC's" - and
// "rather than blocking"): what `all = max` / `--enhance-all` RAISE each of
// these to. The rows still take any value by hand - the parsers and the menu
// keep the kMax tops above; only the base `all` lays differs. On the SWITCH,
// from its console sweeps (`todo/switch-port.md`, Anekbah's street, Mesa's
// GLES): the mapped shadows ~11 ms (53.5 -> 42.7), per-pixel lighting
// ~6 ms there and the Qalisar freeze with 60 point lights a pixel, the
// unlimited distance 3-12 ms (Qalisar 35.4 -> 22.8), and a frame of 35-50
// ms paced at 60 jitters where 30 - the original's - holds.
#if defined(__SWITCH__)
inline constexpr int kAllShadowQuality = 1;   // fitted, not mapped
inline constexpr int kAllLighting      = 0;   // per vertex, the engine's own - under GLES
// ...and under DEKO3D per pixel: its TILED lights (`todo/deko3d.md` "the
// tiled lights"), 4 a cluster (`kTileCapPlatform`), the picture upscaled -
// Qalisar's neon street 28.7 ms of GPU in handheld, the neons' pools drawn
inline constexpr int kAllLightingDeko  = 1;
inline constexpr int kAllUnlimitedDraw = 0;   // the options' distance and its fog
inline constexpr int kAllFrameRate     = 30;
#else
inline constexpr int kAllShadowQuality = kMaxShadowQuality;
inline constexpr int kAllLighting      = kMaxLighting;
inline constexpr int kAllLightingDeko  = kMaxLighting;
inline constexpr int kAllUnlimitedDraw = kMaxUnlimitedDraw;
inline constexpr int kAllFrameRate     = kMaxFrameRate;
#endif
// The Switch's GPU backend for this run - `OMK_RENDERER`, else `[OMK]
// renderer` (`playgpu_switch.cpp` opens it by the same rule) - and the
// lighting `all` raises to under it
inline bool dekoChosen(const Settings& s) {
    const char* e = std::getenv("OMK_RENDERER");
    return e && *e ? std::string(e) == "deko3d" : s.renderer == "deko3d";
}
inline int allLighting(const Settings& s) { return dekoChosen(s) ? kAllLightingDeko : kAllLighting; }

// Apply them, leaving anything an explicit key already set alone.
// THE REMASTER PRESET'S STRENGTHS (`[Remaster] dir` / `--remaster DIR`): what
// each key takes when the preset is on and neither its flag nor its key says
// otherwise - read by the remaster's setup (`playremaster_setup.cpp`) and by
// OMK's options menu, which shows them as the defaults its reset returns to.
// The texture pack, the grades and the interface, font and film packs come
// from the preset's FOLDER and are not here; `upscale` is not the preset's.
struct RemasterPresetValue {
    const char* key;
    float value;
};
#if defined(__vita__)
// THE VITA'S PRESET: the Quest's GLES effects (the reader, 2026-12-19: "add
// the missing effects from the Quest's code") at the desktop's strengths -
// the bloom (its post pass without the copy vitaGL makes a readback of), the
// water and the floors (one level: each is a scene drawn again), the wet
// floors, the rain in 3D, the mist, the bodies' and the emitters' light, the
// rounded bodies. Not the relief nor the ambient occlusion: GLES draws
// neither. Not the preload: a thread and pinned textures, unmeasured. The
// bench's remaster plan prices each (`backends/vita/bench-plan.txt`).
inline constexpr RemasterPresetValue kRemasterPreset[] = {
    {"bloom", 1.6f}, {"water", 0.6f}, {"floors", 1.0f}, {"reflections", 1.0f}, {"wet", 1.0f},
    {"rain3d", 1.0f}, {"mist", 0.5f}, {"relief", 0.0f}, {"ao", 0.0f}, {"bodylight", 1.0f},
    {"fxlight", 1.0f}, {"smooth", 0.75f},
    {"preload", 0.0f},
};
#else
inline constexpr RemasterPresetValue kRemasterPreset[] = {
    {"bloom", 1.6f},     // 1.3 the previews'; 1.6 with the neons' (2026-10-20)
    {"water", 0.6f},     // 0.35 before the Fresnel (2026-10-20)
    {"floors", 1.0f},
    {"reflections", 2.0f},   // the second level (the reader's "go with 9", 2026-10-29)
#if defined(__SWITCH__)
    {"wet", 0.0f},       // the Switch: ~60 ms a frame under rain (Anekbah 138.8 -> 79.4) until it is redone
#else
    {"wet", 1.0f},
#endif
    {"rain3d", 1.0f},
    {"mist", 0.5f},      // the reader's, from a sheet of 0, 0.5 and 1 (2026-10-21)
    {"relief", 2.0f},    // 2 once the pack's generated normal maps came
    {"ao", 2.0f},        // confirmed in play at 2 (2026-10-21)
    {"bodylight", 1.0f},
    {"fxlight", 1.0f},
#if defined(__SWITCH__)
    {"smooth", 0.0f},    // the Switch: the crowd's section doubles under the remaster (10.6 -> 22 ms, A57)
#else
    {"smooth", 0.75f},   // "do it by default" (2026-10-22)
#endif
    // (the Switch's chained Jaunpur loads crashed with it, 2026-11-26: its
    // threads were never joined before hbloader loaded the next program
    // into the same process - `hostthread::drainDetached` - not the preload)
    {"preload", 15.0f},  // 25 until the measurement of 2026-10-26
};
#endif
// ...and THE UPSCALE under the preset, a platform's (not the preset's
// look): the Switch's GPU draws Anekbah's street in 92.8 ms at its own 720p,
// 53.5 from 853x480 brought up by FSR - 2.0 gains nothing more there (the CPU
// is the wall). Elsewhere 1, as before. A flag or key beats it.
#if defined(__SWITCH__)
inline constexpr float kPresetUpscale = 1.5f;
#else
inline constexpr float kPresetUpscale = 1.0f;
#endif
inline float remasterPresetValue(const char* key) {
    for (const auto& p : kRemasterPreset)
        if (std::string(p.key) == key) return p.value;
    return 0.0f;
}

inline void applyMaxEnhancements(Settings& s) {
    const auto take = [](int& v, int top, Settings::Source& src) {
        if (src == Settings::Source::Default) { v = top; src = Settings::Source::Ini; }
    };
    // The same for the one enhancement that is a switch rather than a level.
    // It goes through a `take` of its own rather than an `if` so that every
    // key in this section is covered by ONE shape - which is the invariant
    // `verify.py: enhance all` counts.
    const auto takeFlag = [](bool& v, int top, Settings::Source& src) {
        if (src == Settings::Source::Default) { v = top != 0; src = Settings::Source::Ini; }
    };
    take(s.antiAliasing,  kMaxAntiAliasing,  s.antiAliasingSource);
    take(s.textureFilter, kMaxTextureFilter, s.textureFilterSource);
    take(s.anisotropy,    kMaxAnisotropy,    s.anisotropySource);
    take(s.shadowQuality, kAllShadowQuality, s.shadowQualitySource);
    take(s.lighting,      allLighting(s),    s.lightingSource);   // (the renderer key read first)
    // NOT `s.supersample`: the one enhancement asked for by name only (above).
    take(s.uiScaling,     kMaxUiScaling,     s.uiScalingSource);
    take(s.textScaling,   kMaxTextScaling,   s.textScalingSource);
    takeFlag(s.unlimitedDrawDistance, kAllUnlimitedDraw, s.unlimitedDrawSource);
    takeFlag(s.radarAlways, kMaxRadar, s.radarSource);
    take(s.frameRate,     kAllFrameRate,     s.frameRateSource);
    takeFlag(s.smoothAnimation, kMaxAnimation, s.smoothAnimationSource);
}

// Resolve the three sources in order.  Either may be absent.
Settings resolveSettings(const OptionsFile& ini,
                         const std::optional<SettingsBlock>& save);

const char* sourceName(Settings::Source s);

}  // namespace omk
