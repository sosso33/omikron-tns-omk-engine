// SPDX-License-Identifier: GPL-3.0-or-later
// THE GPU WINDOW, DEKO3D - `PlayState::gpu...` for the Switch's deko3d build
// (`todo/deko3d.md`, `make switch-deko`). Vulkan's glue in shape: the renderer
// sits where Vulkan's does (`vkRen`), the world is presented straight from
// the GPU when nothing is drawn over it, and a frame the interface covers is
// read back, composed on the CPU and presented as a surface.
//
// **NO SDL WINDOW.** devkitPro's SDL2 makes every window an EGL surface on
// libnx's default `NWindow` - the one deko3d's swapchain must own
// (`todo/deko3d.md` "SDL without a window", read from `libSDL2.a`'s object
// code). So SDL's video is started only for its input and its
// `appletMainLoop`, and the renderer takes the window itself.
#include "playframe.h"
#include "sdlfront.h"
#include "platform/env.h"

#include <chrono>

// THE SWITCH'S DUAL BUILD (`playgpu_switch.cpp`): these bodies named
// `<name>Deko` there, the plain names choosing between them and the other
// backend's; everywhere else the plain names themselves
#if OMK_GPU_DUAL
#define OMK_GPU_FN(n) n##Deko
#else
#define OMK_GPU_FN(n) n
#endif

namespace omk {
Renderer* makeDekoRenderer();
bool dekoPresentWorld(Renderer*, int vy, int vh);
bool dekoPresentSurface(Renderer*, const Surface&);
const char* dekoDeviceName(Renderer*);
void dekoSetSwapInterval(Renderer*, int n);
void dekoTakeCounts(Renderer*, long out[7]);
void dekoTakeCpu(Renderer*, double out[6]);
bool dekoPresentOverlay(Renderer*, const Surface& s, const unsigned char* mask, const float fade[4], int vy, int vh);
std::string dekoTakeLadder(Renderer*);
bool dekoResize(Renderer*, int w, int h);
}

// THE DEVICE CLOSED AT THE PROGRAM'S END. hbloader loads the next program -
// hbmenu, the netloader's next NRO, a sweep's next run - into this SAME
// process, and a deko3d device never destroyed keeps nvservices' transfer
// memory: its pages, inside the heap the next program is given, stay
// locked to it. The reader's console (2026-11-27): the launch after a
// `--bench` run that returned crashed in `dkDeviceCreate` -> `nvInitialize`
// -> `tmemCreate`'s memset (a data abort at 0x752f3f7000, in the heap).
// GLES needs none of this - `SDL_Quit` closes its EGL. The frontend never
// deletes its renderer, so the end of the program does: a static owner,
// destroyed after `main` returns.
namespace {
struct DekoOwner {
    omk::Renderer* r = nullptr;
    ~DekoOwner() {
        if (!r) return;
        delete r;   // `dkDeviceDestroy` -> `nvExit`: the transfer memory back
        r = nullptr;
    }
};
DekoOwner g_deko;
}

bool PlayState::OMK_GPU_FN(gpuWindowBuild)() const { return true; }

void PlayState::OMK_GPU_FN(gpuOpenWindow)() {
    if (forceSoftware) return;
    // the pads, the applet's events (HOME, sleep, the dock) - no window
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
        std::printf("deko3d: SDL video (input only) did not start: %s\n", SDL_GetError());
    omk::Renderer* r = omk::makeDekoRenderer();
    if (texFilter > 0) r->setTextureFilter(texFilter);
    if (texAniso > 1) r->setAnisotropy(texAniso);
    // THE UPSCALE, NATIVE UNDER THE PRESET (`todo/deko3d.md` D4b, the reader's
    // choice of 2026-11-27): on deko3d EASU over 1280x720 costs ~6.4 ms of GPU,
    // and the street's frame went SLOWER upscaled (original 13.1 ms against
    // 8.5 native, remaster 16.6 against 15.1) - so the preset's 1.5
    // (`kPresetUpscale`, the Switch's for GLES) is not taken here. A value set
    // by hand - `--upscale`, `[Remaster] upscale`, OMK's menu - still is.
    // UNDER PER-PIXEL LIGHTING it is taken (`todo/deko3d.md` "the tiled
    // lights"): the lights are paid a pixel, and Qalisar's neon street went
    // 35.5 -> 28.7 ms of GPU upscaled, at 4 lights a cluster
    if (upscale > 1.0f && upscaleFlag < 0.0f && settings.upscaleSource != omk::Settings::Source::Ini && lighting > 0) {
        std::printf("deko3d: the preset's upscale x%.2f taken - per-pixel lighting is paid a pixel "
                    "(todo/deko3d.md \"the tiled lights\")\n", static_cast<double>(upscale));
    } else if (upscale > 1.0f && upscaleFlag < 0.0f && settings.upscaleSource != omk::Settings::Source::Ini) {
        std::printf("deko3d: the preset's upscale x%.2f not taken - native is faster here (todo/deko3d.md D4b); "
                    "--upscale or [Remaster] upscale sets one\n", static_cast<double>(upscale));
        upscale = 1.0f;
    }
    remasterConfigure(*r);   // the remaster's (`backends/remaster/`): the upscale, before `init`, as Vulkan's and GLES's
    // THE DYNAMIC UPSCALE (`todo/deko3d.md`): the factor above the MOST a
    // frame is brought up; each frame's chosen so the GPU's time stays near
    // `kDynUpscaleBudget` of the frame's period - native where that fits.
    // Its flag, its key, else on where the preset's upscale was taken for
    // per-pixel lighting (the Switch's tier above)
    {
        const bool presetForLights = upscale > 1.0f && upscaleFlag < 0.0f &&
                                     settings.upscaleSource != omk::Settings::Source::Ini && lighting > 0;
        const bool dyn = dynamicUpscaleFlag >= 0 ? dynamicUpscaleFlag != 0
                       : settings.dynamicUpscaleSource == omk::Settings::Source::Ini ? settings.dynamicUpscale != 0
                       : presetForLights;
        constexpr float kDynUpscaleBudget = 0.85f;   // the GPU's share of a frame's period: the CPU's work and the swap beside it
        const int fps = frameRate > 0 ? frameRate : 30;
        // (`OMK_DYN_TARGET=MS`, an INSTRUMENT: the target itself - to watch the
        // factor move where the place's own time sits inside the band)
        const long forced = omk::envInt("OMK_DYN_TARGET", 0);
        const float target = forced > 0 ? static_cast<float>(forced)
                                        : kDynUpscaleBudget * 1000.0f / static_cast<float>(fps);
        if (dyn && upscale > 1.0f && r->setUpscaleDynamic(target))
            std::printf("deko3d: the upscale DYNAMIC - each frame's from x1 to x%.2f, the GPU's time held near %.1f ms "
                        "(%.0f%% of %d fps); [Remaster] dynamicupscale or --dynamic-upscale 0 fixes it\n",
                        static_cast<double>(upscale), static_cast<double>(target),
                        static_cast<double>(kDynUpscaleBudget) * 100.0, fps);
    }
    if (r->init(dispW, dispH)) {
        vkRen = r;
        g_deko.r = r;
        std::printf("renderer: DEKO3D - %s\n", omk::dekoDeviceName(r));
        // v-sync off under the performance sweep, as the GLES window's rule
        // (`playgpu_gles.cpp`): a frame's work then ends when the GPU takes it
        if (!opt.benchPath.empty()) {
            omk::dekoSetSwapInterval(r, 0);
            std::printf("deko3d: v-sync off - the performance sweep\n");
        }
    } else {
        delete r;
        std::printf("renderer: deko3d did not come up - the software reference\n");
    }
}

void PlayState::OMK_GPU_FN(gpuOpenWorldHarness)() {}

bool PlayState::OMK_GPU_FN(gpuPresentSurface)(const omk::Surface& pic) {
    return vkRen && omk::dekoPresentSurface(vkRen, pic);
}

void PlayState::OMK_GPU_FN(gpuPresentVerify)(bool&) {}
// THE INTERFACE AS AN OVERLAY (`todo/deko3d.md` D2, GLES's and GL1's glue): a
// frame the soft gate keeps on the GPU - a HUD, a subtitle, a conversation -
// is the world presented as it is with the CPU's frame laid over it, its world
// pixels the key, instead of a readback and a CPU composite
void PlayState::OMK_GPU_FN(gpuPresentOverlay)(bool& presentedWorld) {
    if (!overlayFrame || !vkRen) return;
    static std::vector<std::uint8_t> ovMask, ovMaskRow;
    static std::vector<std::uint64_t> ovMaskBlocks;
    omk::resolveOverlayPlanes(fb.px.data(), fb.w, fb.h, g_ov, ovMask, ovMaskRow, ovMaskBlocks);
    presentedWorld = omk::dekoPresentOverlay(vkRen, fb, ovMask.data(), ovFade, gpuVy, gpuVh);
    static bool refusedTold = false;
    if (!presentedWorld && !refusedTold) {
        refusedTold = true;
        std::printf("deko3d: the overlay REFUSED at frame %ld (frame %dx%d) - composed on the CPU\n", frameNo,
                    fb.w, fb.h);
    }
}

void PlayState::OMK_GPU_FN(gpuPresentWorld)(bool& presentedWorld) {
    if (vkRen && !presentedWorld) presentedWorld = omk::dekoPresentWorld(vkRen, gpuVy, gpuVh);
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
// THE DOCK's two sizes (D3) and options row 2: the swapchain and every
// image of the frame's size remade between frames (`DekoRenderer::resize`)
void PlayState::OMK_GPU_FN(gpuResize)(int nw, int nh, bool& ok) {
    if (vkRen) ok = omk::dekoResize(vkRen, nw, nh);
}

bool PlayState::OMK_GPU_FN(gpuDriverRow)(std::vector<std::string>& drivers) {
    if (vkRen) { drivers.push_back(std::string("deko3d - ") + omk::dekoDeviceName(vkRen)); return true; }
    return false;
}
bool PlayState::OMK_GPU_FN(gpuRelinkLighting)(bool, bool) { return false; }
bool PlayState::OMK_GPU_FN(gpuRetarget)(int, int, float, float) { return false; }   // no MSAA / supersample / upscale yet
void PlayState::OMK_GPU_FN(gpuReportTimings)() {
    if (!vkRen) return;
    long c[7];
    omk::dekoTakeCounts(vkRen, c);
    if (c[3] > 0)
        std::printf("frame %ld deko3d (a frame, mean of %ld): %.0f draws (%.0f by the original's module, %.0f by "
                    "the whole one, %.0f of bodies posed), %.0f runs of the cull, %.0f vertices; GPU %.2f ms\n",
                    frameNo, c[3], static_cast<double>(c[0]) / c[3], static_cast<double>(c[4]) / c[3],
                    static_cast<double>(c[6]) / c[3], static_cast<double>(c[5]) / c[3],
                    static_cast<double>(c[1]) / c[3], static_cast<double>(c[2]) / c[3], vkRen->gpuFrameMs());
    double cpu[6];
    omk::dekoTakeCpu(vkRen, cpu);
    if (c[3] > 0)
        std::printf("frame %ld deko3d CPU (a frame, mean of %ld): the slot's fence waited %.2f ms; submit %.2f ms, "
                    "of it %.1f vertex uploads (%.0f KB) %.2f ms; %.0f of the frames presented as an overlay\n",
                    frameNo, c[3], cpu[4] / c[3], cpu[3] / c[3], cpu[0] / c[3], cpu[1] / 1024.0 / c[3], cpu[2] / c[3],
                    cpu[5]);
    const std::string ladder = omk::dekoTakeLadder(vkRen);
    if (!ladder.empty()) std::printf("frame %ld deko3d ladder (GPU ms, mean): %s\n", frameNo, ladder.c_str());
}
void PlayState::OMK_GPU_FN(gpuSlowFrameReport)() {}
// ...and closed HERE, at the run's end, while the output still reaches the
// Mac: the static owner alone was not enough (the relaunch after a returning
// `--bench` run crashed the same way), and its destructor ran past the point
// where anything it said could be read. Nothing draws after `finish` asks
// for this report (`playsetup_finish.cpp`); the static owner stays for the
// run that ends another way.
void PlayState::OMK_GPU_FN(gpuFinishReport)() {
    if (!g_deko.r) return;
    const auto t0 = std::chrono::steady_clock::now();
    delete g_deko.r;
    if (world_ == vkRen) world_ = nullptr;
    vkRen = nullptr;
    g_deko.r = nullptr;
    std::printf("deko3d: the device closed at the run's end (%.1f ms) - nvservices' memory given back "
                "before the next program loads into this process\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
}
void PlayState::OMK_GPU_FN(gpuVerifyWorldPicture)() {}
