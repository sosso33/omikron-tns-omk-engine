// SPDX-License-Identifier: GPL-3.0-or-later
// THE SWITCH'S TWO GPU BACKENDS IN ONE NRO (`todo/deko3d.md` "one NRO, both
// backends", the reader's choice of 2026-11-29): GLES through Mesa
// (`playgpu_gles.cpp`, its bodies built as `...Gles`) and deko3d
// (`playgpu_deko.cpp`, as `...Deko`), the run choosing ONE when the window
// opens - `OMK_RENDERER=gles|deko3d`, else `[OMK] renderer`, else GLES (D5 is
// suspended: GLES stays the default). Fixed for the run: each takes libnx's
// one window its own way (an EGL surface through SDL, or deko3d's
// swapchain), so options row 8 writes the choice for the NEXT start.
#include "playframe.h"
#include "platform/env.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace omk { const char* dekoDeviceName(Renderer*); }

#if OMK_GPU_DUAL
bool PlayState::gpuWindowBuild() const { return gpuDeko ? gpuWindowBuildDeko() : gpuWindowBuildGles(); }
void PlayState::gpuOpenWorldHarness() { gpuDeko ? gpuOpenWorldHarnessDeko() : gpuOpenWorldHarnessGles(); }
bool PlayState::gpuPresentSurface(const omk::Surface& pic) { return gpuDeko ? gpuPresentSurfaceDeko(pic) : gpuPresentSurfaceGles(pic); }
void PlayState::gpuPresentVerify(bool& presentedWorld) { gpuDeko ? gpuPresentVerifyDeko(presentedWorld) : gpuPresentVerifyGles(presentedWorld); }
void PlayState::gpuPresentOverlay(bool& presentedWorld) { gpuDeko ? gpuPresentOverlayDeko(presentedWorld) : gpuPresentOverlayGles(presentedWorld); }
void PlayState::gpuPresentWorld(bool& presentedWorld) { gpuDeko ? gpuPresentWorldDeko(presentedWorld) : gpuPresentWorldGles(presentedWorld); }
bool PlayState::gpuWorldOnWindow() { return gpuDeko ? gpuWorldOnWindowDeko() : gpuWorldOnWindowGles(); }
void PlayState::gpuOverlayDecision(const char*& keep) { gpuDeko ? gpuOverlayDecisionDeko(keep) : gpuOverlayDecisionGles(keep); }
void PlayState::gpuResize(int nw, int nh, bool& ok) { gpuDeko ? gpuResizeDeko(nw, nh, ok) : gpuResizeGles(nw, nh, ok); }
bool PlayState::gpuRelinkLighting(bool perPixel, bool shadowMap) { return gpuDeko ? gpuRelinkLightingDeko(perPixel, shadowMap) : gpuRelinkLightingGles(perPixel, shadowMap); }
bool PlayState::gpuRetarget(int samples, int ss, float up, float ao) { return gpuDeko ? gpuRetargetDeko(samples, ss, up, ao) : gpuRetargetGles(samples, ss, up, ao); }
void PlayState::gpuReportTimings() { gpuDeko ? gpuReportTimingsDeko() : gpuReportTimingsGles(); }
void PlayState::gpuSlowFrameReport() { gpuDeko ? gpuSlowFrameReportDeko() : gpuSlowFrameReportGles(); }
void PlayState::gpuFinishReport() { gpuDeko ? gpuFinishReportDeko() : gpuFinishReportGles(); }
void PlayState::gpuVerifyWorldPicture() { gpuDeko ? gpuVerifyWorldPictureDeko() : gpuVerifyWorldPictureGles(); }

void PlayState::gpuOpenWindow() {
    const char* env = omk::envStr("OMK_RENDERER");
    const std::string want = env && *env ? std::string(env) : settings.renderer;
    gpuDeko = want == "deko3d";
    std::printf("renderer: %s chosen (%s) - one NRO, both backends; options row 8 or [OMK] renderer "
                "changes it for the next start\n", gpuDeko ? "deko3d" : "GLES",
                env && *env ? "OMK_RENDERER" : settings.rendererSource == omk::Settings::Source::Ini
                                                   ? "[OMK] renderer" : "the default");
    if (gpuDeko) gpuOpenWindowDeko();
    else gpuOpenWindowGles();
}

// options row 8: both backends, then the game's own "Rendu logiciel" (the
// caller's); the running one's entry current
bool PlayState::gpuDriverRow(std::vector<std::string>& drivers) {
    drivers.push_back(!gpuDeko && glRen ? std::string("OpenGL - ") + glRen->name() : std::string("OpenGL ES (Mesa)"));
    drivers.push_back(gpuDeko && vkRen ? std::string("deko3d - ") + omk::dekoDeviceName(vkRen) : std::string("deko3d"));
    gpuDriverCur = gpuDeko ? 1 : 0;
    return true;
}
#endif
