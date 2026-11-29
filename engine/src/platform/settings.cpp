// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/settings.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace omk {
namespace {

// The engine's own section name for the 65 keys.
constexpr const char* kPrefs = "preferences";
// This port's own addition, for the two rows the ini cannot say.
constexpr const char* kOptions = "options";
// And its section for what the original never had (settings.h).
constexpr const char* kEnhancements = "enhancements";
// And the remaster's, for what replaces authored art (settings.h).
constexpr const char* kRemaster = "remaster";
// And this port's own interface: the language of its menu rows.
constexpr const char* kOmk = "omk";
// And what the original planned and never shipped (settings.h).
constexpr const char* kRestored = "restored";

}  // namespace

const char* sourceName(Settings::Source s) {
    switch (s) {
        case Settings::Source::Ini:  return "config";
        case Settings::Source::Save: return "save";
        default:                     return "default";
    }
}

Settings resolveSettings(const OptionsFile& ini,
                         const std::optional<SettingsBlock>& save) {
    Settings s;
    s.v = defaultSettingsBlock();

    // ---- 1. the ini's [Preferences] -------------------------------------
    if (ini.loaded) {
        auto takeInt = [&](const char* sect, const char* key, int& dst,
                           Settings::Source& src) {
            const std::string* raw = ini.find(sect, key);
            if (!raw) return;
            dst = ini.integer(sect, key, dst);
            src = Settings::Source::Ini;
        };
        auto takeBool = [&](const char* sect, const char* key, bool& dst,
                            Settings::Source& src) {
            const std::string* raw = ini.find(sect, key);
            if (!raw) return;
            dst = ini.boolean(sect, key, dst);
            src = Settings::Source::Ini;
        };

        takeInt (kPrefs, "clipdistance",   s.v.clipDistance,      s.clipDistance);
        takeBool(kPrefs, "displaysky",     s.v.sky,               s.sky);
        takeBool(kPrefs, "displayshadows", s.v.shadows,           s.shadows);
        takeInt (kPrefs, "screen_x",       s.v.screenX,           s.screen);
        takeInt (kPrefs, "screen_y",       s.v.screenY,           s.screen);
        if (ini.find(kPrefs, "window")) {
            s.fullscreen = ini.integer(kPrefs, "window", 1) == 0;
            s.fullscreenSource = Settings::Source::Ini;
        }
        takeInt (kPrefs, "MouseSensX",     s.v.mouseSensitivityX, s.mouseSensitivity);
        takeInt (kPrefs, "MouseSensY",     s.v.mouseSensitivityY, s.mouseSensitivity);
        // The three volumes are ATTENUATIONS in the ini (0 full, 100 silent),
        // which is the same sense the header's fields carry - `Music_SetVolume`
        // sums them, and `sub_41F4C0`'s default is 0 for all three.
        takeInt (kPrefs, "music",             s.v.volumeMusic,    s.volumes);
        takeInt (kPrefs, "DialogAttenuation", s.v.volumeDialogue, s.volumes);
        takeInt (kPrefs, "FxAttenuation",     s.v.volumeEffects,  s.volumes);

        // ---- this port's own [Options], for the two rows with no ini key --
        takeInt(kOptions, "streetactivity", s.v.streetActivity, s.streetActivity);
        takeInt(kOptions, "levelofdetail",  s.v.levelOfDetail,  s.levelOfDetail);

        // ---- [Enhancements], off unless written -------------------------
        //
        // `all` is read LAST but applied at the END of the section, so a
        // specific key beats it whatever order the two appear in the file.
        bool wantAll = false;
        if (const std::string* w = ini.find(kEnhancements, "all")) {
            std::string v = *w;
            for (auto& c : v) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            wantAll = v == "max" || v == "1" || v == "on" || v == "yes";
            if (!wantAll && v != "0" && v != "off" && v != "no" && v != "none")
                std::fprintf(stderr, "settings: all = %s is not max|off - ignored\n",
                             w->c_str());
        }
        takeInt(kEnhancements, "antialiasing", s.antiAliasing, s.antiAliasingSource);
        if (const std::string* w = ini.find(kEnhancements, "texturefiltering")) {
            const int m = textureFilterMode(*w);
            if (m >= 0) { s.textureFilter = m; s.textureFilterSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: texturefiltering = %s is not a mode "
                                      "(nearest|bilinear|trilinear) - ignored\n", w->c_str());
        }
        // UNLIMITED DRAW DISTANCE (settings.h). The key is the option's own
        // name under a different section: `clipdistance = 0` here means "no
        // cap", which the menu's five values cannot say. Any other number is
        // a metre distance and belongs under [Preferences], so it is reported
        // rather than half-obeyed.
        if (const std::string* w = ini.find(kEnhancements, "clipdistance")) {
            std::string t = *w;
            for (auto& c : t) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
            while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase(t.begin());
            if (t == "0" || t == "unlimited" || t == "none") {
                s.unlimitedDrawDistance = true;
                s.unlimitedDrawSource = Settings::Source::Ini;
            } else if (t == "capped" || t == "off") {
                s.unlimitedDrawDistance = false;
                s.unlimitedDrawSource = Settings::Source::Ini;
            } else {
                std::fprintf(stderr, "settings: [Enhancements] clipdistance = %s "
                                     "is not 0/unlimited - ignored (a metre distance "
                                     "belongs under [Preferences])\n", w->c_str());
            }
        }
        if (const std::string* w = ini.find(kEnhancements, "uiscaling")) {
            const int m = uiScalingMode(*w);
            if (m >= 0) { s.uiScaling = m; s.uiScalingSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: uiscaling = %s is not a mode "
                                      "(nearest|linear) - ignored\n", w->c_str());
        }
        if (const std::string* w = ini.find(kEnhancements, "textscaling")) {
            const int m = textScalingMode(*w);
            if (m >= 0) { s.textScaling = m; s.textScalingSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: textscaling = %s is not a mode "
                                      "(game|fit) - ignored\n", w->c_str());
        }
        takeInt(kEnhancements, "anisotropy", s.anisotropy, s.anisotropySource);
        takeInt(kEnhancements, "supersampling", s.supersample, s.supersampleSource);
        if (const std::string* w = ini.find(kEnhancements, "lighting")) {
            const int m = lightingMode(*w);
            if (m >= 0) { s.lighting = m; s.lightingSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: lighting = %s is not a mode "
                                      "(pervertex|perpixel) - ignored\n", w->c_str());
        }
        if (const std::string* w = ini.find(kEnhancements, "shadowquality")) {
            const int m = shadowQualityMode(*w);
            if (m >= 0) { s.shadowQuality = m; s.shadowQualitySource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: shadowquality = %s is not a mode "
                                      "(classic|fitted|mapped) - ignored\n", w->c_str());
        }
        if (const std::string* w = ini.find(kEnhancements, "radar")) {
            const int m = radarMode(*w);
            if (m >= 0) { s.radarAlways = m > 0; s.radarSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: radar = %s is not a mode "
                                      "(game|always) - ignored\n", w->c_str());
        }
        if (const std::string* w = ini.find(kEnhancements, "framerate")) {
            const int v = frameRateValue(*w);
            if (v > 0) { s.frameRate = v; s.frameRateSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: framerate = %s is not 30..240 "
                                      "(or game) - ignored\n", w->c_str());
        }
        if (const std::string* w = ini.find(kEnhancements, "animation")) {
            const int m = animationMode(*w);
            if (m >= 0) { s.smoothAnimation = m > 0; s.smoothAnimationSource = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: animation = %s is not a mode "
                                      "(game|smooth) - ignored\n", w->c_str());
        }
        // ...applied LAST, so every specific key above has already claimed its
        // field and `applyMaxEnhancements` leaves it alone. That is what makes
        // `all` a base rather than an override, whatever order the file is in.
        // (the Switch's renderer first: `all` raises the lighting by it - per
        // pixel under deko3d, per vertex under GLES, `allLighting`)
        if (const std::string* w = ini.find(kOmk, "renderer")) {
            if (*w == "gles" || *w == "deko3d") {
                s.renderer = *w;
                s.rendererSource = Settings::Source::Ini;
            } else {
                std::fprintf(stderr, "settings: [OMK] renderer = %s is not gles|deko3d - ignored\n", w->c_str());
            }
        }

        if (wantAll) { s.enhanceAll = true; applyMaxEnhancements(s); }

        // ---- [Remaster], off unless written ------------------------------
        // a PATH (trimmed, its quotes taken off) and a STRENGTH in 0..max -
        // each key once, a value out of range said and ignored
        const auto path = [](const std::string* w, std::string& to, Settings::Source& src) {
            if (!w) return;
            std::string v = *w;
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            if (!v.empty()) { to = v; src = Settings::Source::Ini; }
        };
        const auto strength = [](const std::string* w, const char* key, float max, float& to,
                                 Settings::Source& src) {
            if (!w) return;
            char* end = nullptr;
            const float b = std::strtof(w->c_str(), &end);
            if (end != w->c_str() && b >= 0.0f && b <= max) { to = b; src = Settings::Source::Ini; }
            else std::fprintf(stderr, "settings: %s = %s is not 0..%g - ignored\n", key, w->c_str(),
                              static_cast<double>(max));
        };
        path(ini.find(kRemaster, "texturepack"), s.texturePack, s.texturePackSource);
        path(ini.find(kRemaster, "uipack"), s.uiPack, s.uiPackSource);
        path(ini.find(kRemaster, "fontpack"), s.fontPack, s.fontPackSource);
        path(ini.find(kRemaster, "filmpack"), s.filmPack, s.filmPackSource);
        strength(ini.find(kRemaster, "bloom"), "bloom", 4.0f, s.bloom, s.bloomSource);
        strength(ini.find(kRemaster, "water"), "water", 1.0f, s.water, s.waterSource);
        strength(ini.find(kRemaster, "floors"), "floors", 1.0f, s.floors, s.floorsSource);
        strength(ini.find(kRemaster, "reflections"), "reflections", 2.0f, s.reflections, s.reflectionsSource);
        if (s.reflectionsSource == Settings::Source::Ini) s.reflections = std::round(s.reflections);
        strength(ini.find(kRemaster, "wet"), "wet", 1.0f, s.wet, s.wetSource);
        strength(ini.find(kRemaster, "rain3d"), "rain3d", 1.0f, s.rain3d, s.rain3dSource);
        strength(ini.find(kRemaster, "mist"), "mist", 1.0f, s.mist, s.mistSource);
        strength(ini.find(kRemaster, "upscale"), "upscale", 3.0f, s.upscale, s.upscaleSource);
        strength(ini.find(kRemaster, "preload"), "preload", 100.0f, s.preload, s.preloadSource);
        strength(ini.find(kRemaster, "ao"), "ao", 4.0f, s.ao, s.aoSource);
        strength(ini.find(kRemaster, "relief"), "relief", 4.0f, s.relief, s.reliefSource);
        strength(ini.find(kRemaster, "smooth"), "smooth", 1.0f, s.smooth, s.smoothSource);
        strength(ini.find(kRemaster, "fxlight"), "fxlight", 4.0f, s.fxLight, s.fxLightSource);
        strength(ini.find(kRemaster, "bodylight"), "bodylight", 1.0f, s.bodyLight, s.bodyLightSource);
        path(ini.find(kRemaster, "dir"), s.remasterDir, s.remasterDirSource);
        path(ini.find(kRemaster, "grade"), s.grade, s.gradeSource);
        path(ini.find(kRemaster, "smoothskip"), s.smoothSkip, s.smoothSkipSource);
        if (const std::string* w = ini.find(kRemaster, "mode")) {
            std::string v = *w;
            for (auto& c : v) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            if (v == "remaster" || v == "on" || v == "1") {
                s.remasterOn = true;
                s.remasterModeSource = Settings::Source::Ini;
            } else if (v == "original" || v == "off" || v == "0") {
                s.remasterOn = false;
                s.remasterModeSource = Settings::Source::Ini;
            } else {
                std::fprintf(stderr, "settings: [Remaster] mode = %s is not original|remaster - ignored\n",
                             w->c_str());
            }
        }

        // ---- [OMK], this port's own interface -----------------------------
        if (const std::string* w = ini.find(kOmk, "language")) {
            std::string v = *w;
            for (auto& c : v) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            if (v == "fr" || v == "en") {
                s.language = v;
                s.languageSource = Settings::Source::Ini;
            } else {
                std::fprintf(stderr, "settings: [OMK] language = %s is not fr|en - ignored\n", w->c_str());
            }
        }

        if (const std::string* w = ini.find(kOmk, "resolution")) {
            int rw = 0, rh = 0;
            if (*w == "auto" || *w == "Auto") {
                s.resolutionW = s.resolutionH = 0;
                s.resolutionSource = Settings::Source::Ini;
            } else if (std::sscanf(w->c_str(), "%dx%d", &rw, &rh) == 2 && rw >= 320 && rh >= 240 &&
                       rw <= 1920 && rh <= 1080) {
                s.resolutionW = rw;
                s.resolutionH = rh;
                s.resolutionSource = Settings::Source::Ini;
            } else {
                std::fprintf(stderr, "settings: [OMK] resolution = %s is not auto|WxH - ignored\n", w->c_str());
            }
        }

        takeInt(kRemaster, "dynamicupscale", s.dynamicUpscale, s.dynamicUpscaleSource);
        if (s.dynamicUpscale < 0 || s.dynamicUpscale > 1) {
            std::fprintf(stderr, "settings: [Remaster] dynamicupscale = %d is not 0|1 - ignored\n", s.dynamicUpscale);
            s.dynamicUpscale = 0;
            s.dynamicUpscaleSource = Settings::Source::Default;
        }

        // ---- [Restored], what the original planned and never shipped ------
        takeInt(kRestored, "weather", s.restoredWeather, s.restoredWeatherSource);
        if (s.restoredWeather < 0 || s.restoredWeather > 1) {
            std::fprintf(stderr, "settings: [Restored] weather = %d is not 0|1 - ignored\n", s.restoredWeather);
            s.restoredWeather = 0;
            s.restoredWeatherSource = Settings::Source::Default;
        }
    }

    // ---- 2. the save header, which is later and therefore wins -----------
    if (save) {
        const SettingsBlock& h = *save;
        s.v.version           = h.version;
        s.v.clipDistance      = h.clipDistance;      s.clipDistance = Settings::Source::Save;
        s.v.sky               = h.sky;               s.sky          = Settings::Source::Save;
        s.v.shadows           = h.shadows;           s.shadows      = Settings::Source::Save;
        s.v.screenX           = h.screenX;
        s.v.screenY           = h.screenY;           s.screen       = Settings::Source::Save;
        s.v.streetActivity    = h.streetActivity;    s.streetActivity = Settings::Source::Save;
        s.v.levelOfDetail     = h.levelOfDetail;     s.levelOfDetail  = Settings::Source::Save;
        s.v.mouseSensitivityX = h.mouseSensitivityX;
        s.v.mouseSensitivityY = h.mouseSensitivityY; s.mouseSensitivity = Settings::Source::Save;
        s.v.volumeDialogue    = h.volumeDialogue;
        s.v.volumeMusic       = h.volumeMusic;
        s.v.volumeEffects     = h.volumeEffects;     s.volumes      = Settings::Source::Save;
        s.v.sound3d           = h.sound3d;
        s.v.subtitles         = h.subtitles;
        s.v.fightDifficulty   = h.fightDifficulty;
        s.v.shootDifficulty   = h.shootDifficulty;
        s.v.combatCamera      = h.combatCamera;
        s.v.mouseInverted     = h.mouseInverted;
        s.v.forceFeedback     = h.forceFeedback;
        s.v.keyboard          = h.keyboard;
        s.v.mouse             = h.mouse;
        s.v.joystick          = h.joystick;          s.bindings     = Settings::Source::Save;
    }

    // Clamp the two the engine's own consumers would index with.
    if (s.v.streetActivity < 0) s.v.streetActivity = 0;
    if (s.v.streetActivity > 4) s.v.streetActivity = 4;
    if (s.v.levelOfDetail  < 0) s.v.levelOfDetail  = 0;
    if (s.v.levelOfDetail  > 2) s.v.levelOfDetail  = 2;
    if (s.v.clipDistance   < 1) s.v.clipDistance   = 1;
    s.antiAliasing = msaaSamples(s.antiAliasing);
    if (s.anisotropy < 1)  s.anisotropy = 1;
    if (s.anisotropy > 16) s.anisotropy = 16;
    return s;
}

}  // namespace omk
