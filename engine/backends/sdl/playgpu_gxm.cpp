// SPDX-License-Identifier: GPL-3.0-or-later
// THE GPU WINDOW, LIBGXM - `PlayState::gpu...` for the Vita's native build
// (`todo/gxm.md`, `make vita-gxm`). deko3d's glue in shape
// (`playgpu_deko.cpp`): the renderer sits where Vulkan's does (`vkRen`), the
// world is presented straight from the GPU when nothing is drawn over it, and
// a frame the interface covers is read back, composed on the CPU and
// presented as a surface.
//
// **NO SDL WINDOW.** A window on the Vita's SDL2 is its own framebuffer
// (`SDL_vitaframebuffer`) or vitaGL's: either would take the display the
// renderer's queue owns. SDL's video is started for its input only, as on the
// Switch's deko3d.
#include "playframe.h"
#include "sdlfront.h"
#include "platform/env.h"

#define OMK_GPU_FN(n) n

namespace omk {
Renderer* makeGxmRenderer();
bool gxmPresentWorld(Renderer*, int vy, int vh);
bool gxmPresentSurface(Renderer*, const Surface&);
bool gxmPresentOverlay(Renderer*, const Surface& s, const unsigned char* mask, const float fade[4], int vy, int vh);
void gxmSetVsync(Renderer*, bool on);
std::string gxmReport(Renderer*);
}

bool PlayState::OMK_GPU_FN(gpuWindowBuild)() const { return true; }

void PlayState::OMK_GPU_FN(gpuOpenWindow)() {
    if (forceSoftware) return;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
        std::printf("gxm: SDL video (input only) did not start: %s\n", SDL_GetError());
    omk::Renderer* r = omk::makeGxmRenderer();
    if (texFilter > 0) r->setTextureFilter(texFilter);
    remasterConfigure(*r);   // the remaster's: what the backend takes (G1: nothing yet)
    if (r->init(dispW, dispH)) {
        vkRen = r;
        std::printf("renderer: GXM - libgxm, the Vita's own\n");
        // v-sync off under the performance sweep, as the GLES window's rule
        if (!opt.benchPath.empty() || omk::envFlag("OMK_PRESENT_IMMEDIATE")) {
            omk::gxmSetVsync(r, false);
            std::printf("gxm: v-sync off - the performance sweep or OMK_PRESENT_IMMEDIATE\n");
        }
    } else {
        delete r;
        std::printf("renderer: libgxm did not come up - the software reference\n");
        std::fflush(stdout);
    }
}

void PlayState::OMK_GPU_FN(gpuOpenWorldHarness)() {}

bool PlayState::OMK_GPU_FN(gpuPresentSurface)(const omk::Surface& pic) {
    return vkRen && omk::gxmPresentSurface(vkRen, pic);
}

void PlayState::OMK_GPU_FN(gpuPresentVerify)(bool&) {}
// THE INTERFACE AS AN OVERLAY (`todo/gxm.md` G2, deko3d's glue): a frame the
// soft gate keeps on the GPU - a HUD, a subtitle, a conversation - is the
// world presented as it is with the CPU's frame blended over it, its world
// pixels the key, instead of a readback and a CPU composite
void PlayState::OMK_GPU_FN(gpuPresentOverlay)(bool& presentedWorld) {
    if (!overlayFrame || !vkRen) return;
    static std::vector<std::uint8_t> ovMask, ovMaskRow;
    static std::vector<std::uint64_t> ovMaskBlocks;
    omk::resolveOverlayPlanes(fb.px.data(), fb.w, fb.h, g_ov, ovMask, ovMaskRow, ovMaskBlocks);
    presentedWorld = omk::gxmPresentOverlay(vkRen, fb, ovMask.data(), ovFade, gpuVy, gpuVh);
    static bool refusedTold = false;
    if (!presentedWorld && !refusedTold) {
        refusedTold = true;
        std::printf("gxm: the overlay REFUSED at frame %ld (frame %dx%d) - composed on the CPU\n", frameNo, fb.w,
                    fb.h);
    }
}

void PlayState::OMK_GPU_FN(gpuPresentWorld)(bool& presentedWorld) {
    if (vkRen && !presentedWorld) presentedWorld = omk::gxmPresentWorld(vkRen, gpuVy, gpuVh);
}

bool PlayState::OMK_GPU_FN(gpuWorldOnWindow)() {
    return vkRen && world_ == vkRen;
}

void PlayState::OMK_GPU_FN(gpuOverlayDecision)(const char*& keep) {
    static const bool noOverlay = omk::envFlag("OMK_NO_OVERLAY");
    overlayFrame = softGate && !noOverlay && !verifyGpuPresent && gpuWorldOnWindow();
    if (overlayFrame) {
        static std::string overlayWhy;   // the statistics name the soft gate behind it
        overlayWhy = std::string("overlay (") + keep + ")";
        keep = overlayWhy.c_str();
    }
}
void PlayState::OMK_GPU_FN(gpuResize)(int, int, bool&) {}   // one screen, one size
bool PlayState::OMK_GPU_FN(gpuDriverRow)(std::vector<std::string>& drivers) {
    if (vkRen) { drivers.push_back("libgxm"); return true; }
    return false;
}
bool PlayState::OMK_GPU_FN(gpuRelinkLighting)(bool, bool) { return false; }
bool PlayState::OMK_GPU_FN(gpuRetarget)(int, int, float, float) { return false; }
void PlayState::OMK_GPU_FN(gpuReportTimings)() {
    if (vkRen) std::printf("frame %ld gxm (mean of 60): %s\n", frameNo, omk::gxmReport(vkRen).c_str());
}
void PlayState::OMK_GPU_FN(gpuSlowFrameReport)() {}
void PlayState::OMK_GPU_FN(gpuFinishReport)() {}
void PlayState::OMK_GPU_FN(gpuVerifyWorldPicture)() {}
