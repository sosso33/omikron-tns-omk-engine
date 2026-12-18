// SPDX-License-Identifier: GPL-3.0-or-later
// THE REMASTER, NOT BUILT - the `PlayState::remaster*` methods (and the
// preload's) as empty stubs for every build without OMK_REMASTER: the Vita,
// the classic Mac, the 3DS, the PowerPC Mac, and `make noremaster`. Their
// build files compile every `backends/sdl/*.cpp`, so this file is how they
// link without the remaster; the real methods are `backends/remaster/`.
// The `playvr_off.cpp` pattern (`todo/quest-port.md` §5).
#if !OMK_REMASTER

#include "playstate.h"

#include <cstdio>

// the remaster's options are parsed everywhere (the settings and the command
// line are shared); without it, one that asks for something is SAID
void PlayState::remasterSetup() {
    if (opt.anyRemaster() || settings.anyRemaster())
        std::printf("remaster: not built (a build without OMK_REMASTER) - its options are ignored\n");
}
bool PlayState::remasterBuilt() const { return false; }   // OMK's options offer no Remaster page
bool PlayState::remasterApplyLive(const std::string&, float) { return false; }
bool PlayState::remasterShow(bool, const char*) { return false; }
void PlayState::remasterModeFrame(bool) {}
void PlayState::remasterSlotsFrame(bool) {}
void PlayState::remasterSlotLights(WorldSlot&, bool) {}
bool PlayState::remasterSwitchable() const { return false; }
float PlayState::remasterArmed(const char*) const { return 0.0f; }
float PlayState::remasterRunning(const char*, float v) const { return v; }
float* PlayState::remasterStrength(const std::string&) { return nullptr; }
void PlayState::remasterSwapBodies(bool) {}
void PlayState::remasterFeetLatched(const std::vector<omk::MeshPose>&) {}
void PlayState::remasterPrepareSet(SetLoad&) {}
void PlayState::remasterSmoothModel(CharModel&, const std::string&) {}
void PlayState::remasterSmoothPlayer() {}
bool PlayState::remasterTakePreload(int, const std::string&, int, long) { return false; }
void PlayState::phasePreload() {}
void PlayState::remasterFinish() {}
void PlayState::preloadPin() {}
void PlayState::preloadReleaseAll() {}
void PlayState::remasterSceneViewer() {}
void PlayState::remasterEmitterLights(WorldSlot&) {}
void PlayState::remasterGrade() {}
void PlayState::remasterAliasGrey(const omk::Texture&, const omk::Texture&) {}
void PlayState::remasterConfigure(omk::Renderer&) {}
bool PlayState::remasterOpenFilm(const std::string&, omk::Movie&, const char*) { return false; }
std::string PlayState::remasterFilmMp4(const std::string&) const { return {}; }
void PlayState::remasterViewMist(omk::View& v) { v.mist = 0.0f; v.rain = 0.0f; v.dust = 0.0f; v.veil = 0.0f; v.halo = 0.0f; v.streaks = 0.0f; v.streakLights.clear(); }
// the per-pixel lighting as it always was: no night, no relief, no point lights
int PlayState::remasterViewLights(omk::View& v, bool& fxPix, float& kFxView) {
    fxPix = false;
    kFxView = 0.0f;
    v.setDim = 1.0f;
    v.relief = 0.0f;
    v.points.clear();
    return 0;
}
void PlayState::remasterPointLights(omk::View&, std::vector<std::pair<float, const omk::Light3do*>>&, float, int,
                                    float&) {}
void PlayState::remasterLightsTold(const omk::View&, const std::vector<std::pair<float, const omk::Light3do*>>&,
                                   const float[3]) {}
void PlayState::remasterLitSet(std::vector<omk::Draw>&) {}
bool PlayState::remasterRainTake(const std::vector<omk::WeatherDrop>&, unsigned) { return false; }
void PlayState::remasterRainDraws(std::vector<omk::Draw>&, const omk::View&) {}
void PlayState::remasterPoolRain(std::vector<omk::Texture>&) {}
bool PlayState::remasterWeatherRoofless() const { return false; }
void PlayState::remasterSnowCover(std::vector<omk::Draw>&) {}
void PlayState::remasterWetBodies(std::vector<omk::Draw>&) {}
bool PlayState::remasterDrawReflected(omk::Renderer&, std::span<const omk::Draw>, const omk::View&, bool) { return false; }
void PlayState::bodyTint(const float[3], float out[3]) const { out[0] = out[1] = out[2] = 1.0f; }

#endif  // !OMK_REMASTER
