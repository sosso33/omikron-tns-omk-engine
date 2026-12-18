// SPDX-License-Identifier: GPL-3.0-or-later
// THE GPU WINDOW, GLES2 - `PlayState::gpu...` for the GLES variant, the
// Vita's (`todo/play-split.md` S5). Each body is the `#if defined(OMK_GLES)`
// arm it replaces, moved unchanged.
#include "platform/events.h"
#include "playframe.h"
#include "playgpu_gles.h"
#include "sdlfront.h"
#include "platform/env.h"
#if OMK_OPENXR
#include "../openxr/xrhost.h"
#endif

#include <algorithm>

// THE SWITCH'S DUAL BUILD (`playgpu_switch.cpp`): these bodies named
// `<name>Gles` there, the plain names choosing between them and the other
// backend's; everywhere else the plain names themselves
#if OMK_GPU_DUAL
#define OMK_GPU_FN(n) n##Gles
#else
#define OMK_GPU_FN(n) n
#endif

// The GLES window - this glue's, not the game's (the gateway: game code holds
// no host handle). One viewer a process, so one window.
static SDL_Window* glWin = nullptr;

namespace omk { void glesSetWindowTarget(Renderer*, unsigned fbo);
                void glesSetOverlayAsLayer(Renderer*, bool on); }

// THE HEADSET'S FRAME (`backends/openxr`, `todo/quest-port.md` §5 step 5):
// with an OpenXR session running, a present pass draws into the headset's
// swapchain image at its size, and the frame is SUBMITTED where the window
// would swap. Without one (every other build, or no runtime) both are the
// window's, as before.
static void presentTarget(omk::Renderer* r, int& ww, int& wh) {
#if OMK_OPENXR
    unsigned fbo = 0;
    int w = 0, h = 0;
    if (omk::xr::frameTarget(fbo, w, h)) {
        omk::glesSetWindowTarget(r, fbo);
        ww = w;
        wh = h;
    }
#else
    (void)r; (void)ww; (void)wh;
#endif
}
static void swapOrSubmit(omk::Renderer* r) {
#if OMK_OPENXR
    if (omk::xr::running()) {
        omk::xr::submit();
        omk::glesSetWindowTarget(r, 0);
        return;
    }
#endif
    omk::glesTimerEnd(r);   // the frame's GPU time measured without the swap's wait
    SDL_GL_SwapWindow(glWin);
}

bool PlayState::OMK_GPU_FN(gpuWindowBuild)() const { return true; }

void PlayState::OMK_GPU_FN(gpuOpenWindow)() {
    // ---- THE GLES2 WINDOW MODE (`todo/vita-port.md` F1) -------------------
    //
    // The PS Vita's renderer, and any host whose GPU speaks GLES2 / GL 2.1:
    // `-DOMK_GLES` with `backends/gles/glesrender.cpp` linked in. The same
    // shape as Vulkan's mode above - a window that carries a GL context
    // cannot also carry an `SDL_Renderer`, so this decides before the window
    // exists and `front.open` is skipped when it succeeds. What is presented is
    // the COMPOSED frame, the world read back and the interface drawn over it
    // on the CPU (`glesPresentSurface`); presenting the world without the
    // readback is G6. The window is whatever size the host gives - 960x544 on
    // a Vita - and the frame is scaled into it at its own aspect.
    if (!vkRen && !forceSoftware) {
#if defined(OMK_SDL3)
        const bool videoUp = SDL_InitSubSystem(SDL_INIT_VIDEO);   // SDL3: true on success
#else
        const bool videoUp = SDL_InitSubSystem(SDL_INIT_VIDEO) == 0;
#endif
        if (videoUp) {
#if !defined(__APPLE__)
            // GLES 2 where the platform has it (the Vita's vitaGL, Linux,
            // WebGL); macOS's legacy GL 2.1 profile takes no attributes
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
            // ...3 on Android: an OpenXR runtime takes no GLES 2 context
            // (Meta's asks 3.0 and up), and the backend's `#version 100`
            // shaders run unchanged on a 3.x one
#if defined(__ANDROID__)
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
#else
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
#endif
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
            SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
            // A MEASUREMENT RUN'S WINDOW IS HIDDEN. GL needs a window for its
            // context, so `SDL_VIDEODRIVER=dummy` cannot keep this viewer off
            // the screen as it does the software one; a run that never
            // presents (`OMK_NO_GPU_PRESENT`) has no use for it being seen,
            // and a shown one takes the screen and the keyboard - the boot
            // films included - from whoever is at the machine (CLAUDE.md 5).
            // `OMK_HIDDEN_WINDOW=1` hides it WITHOUT turning the GPU present
            // off: what a profile of the path a player takes needs
            // (todo/cpu-vs-original.md) - the readback path is not that path.
            const Uint32 glWinFlags = SDL_WINDOW_OPENGL |
                (omk::envFlag("OMK_NO_GPU_PRESENT") || omk::envFlag("OMK_HIDDEN_WINDOW")
                     ? static_cast<Uint32>(SDL_WINDOW_HIDDEN) : omk::sdlFrontend(front).windowFlags());
#if defined(OMK_SDL3)
            glWin = SDL_CreateWindow("OMK Engine (gles)", dispW, dispH, glWinFlags);
#else
            glWin = SDL_CreateWindow("OMK Engine (gles)", SDL_WINDOWPOS_CENTERED,
                                     SDL_WINDOWPOS_CENTERED, dispW, dispH, glWinFlags);
#endif
        }
        if (glWin && SDL_GL_CreateContext(glWin)) {
            // v-sync, but not under the performance sweep (`--bench`) or
            // `OMK_PRESENT_IMMEDIATE=1` (Vulkan's instrument): a frame's
            // work then ends when the GL takes it, not at the next refresh -
            // the console's frames read 33, 43, 50 ms, the refresh's steps
            const bool unsynced = !opt.benchPath.empty() || omk::envFlag("OMK_PRESENT_IMMEDIATE");
            SDL_GL_SetSwapInterval(unsynced ? 0 : 1);
            if (unsynced) std::printf("gles: v-sync off - the performance sweep or OMK_PRESENT_IMMEDIATE\n");
            omk::Renderer* gr = omk::makeGlesRenderer();
            if (aaSamples > 1) gr->setMultisample(aaSamples);     // the enhancements
            if (texFilter > 0) gr->setTextureFilter(texFilter);
            if (texAniso > 1) gr->setAnisotropy(texAniso);
            if (ssaa > 1) gr->setSupersample(ssaa);
            remasterConfigure(*gr);   // the remaster's (`backends/remaster/`)
            // per-pixel lighting and the mapped shadow: their programs are
            // linked at `init` only when asked, and what it could build is
            // what `drawsPixelLights` / `drawsShadowMap` answer later
            if (lighting > 0 || shadowQuality >= 2)
                omk::glesSetEnhancedLighting(gr, lighting > 0, shadowQuality >= 2);
            // THE HEADSET'S SESSION on this context (step 5), before the
            // renderer: an eye is drawn at the size the runtime asks for, so
            // the world target must hold the frame AND an eye. False keeps the
            // game flat on a target of the frame's size, as before.
            int targetW = dispW, targetH = dispH;
#if OMK_OPENXR
            if (omk::xr::start(dispW, dispH, vr.resScale)) {
                int ew = 0, eh = 0;
                omk::xr::eyeSize(ew, eh);
                targetW = std::max(targetW, ew);
                targetH = std::max(targetH, eh);
            }
#endif
            if (gr->init(targetW, targetH)) {
                glRen = gr;
                omk::sdlFrontend(front).attachWindow(glWin);   // F11 and row 2 act on it
                std::printf("renderer: GLES2 - %s (world target %dx%d)\n", gr->name(), targetW, targetH);
                // G4 (todo/vita-port.md): the tie is ~1 ms of CPU on an M1 and
                // ~50 in a console's city; whether the Vita's 16-bit depth
                // shows the coincident faces without it is to be LOOKED at
                if (noTieFlag) {
                    omk::glesSetDepthTie(gr, false);
                    std::printf("renderer: the depth tie is OFF (--no-tie)\n");
                }
            } else {
                delete gr;
            }
        }
        if (!glRen) {
            if (glWin) { SDL_DestroyWindow(glWin); glWin = nullptr; }
            std::printf("renderer: no GL context (%s) - the software reference\n",
                        SDL_GetError());
        }
    }
}

void PlayState::OMK_GPU_FN(gpuOpenWorldHarness)() {}

bool PlayState::OMK_GPU_FN(gpuPresentSurface)(const omk::Surface& pic) {
    if (glRen) {
        int ww = 0, wh = 0;
#if defined(OMK_SDL3)
        SDL_GetWindowSizeInPixels(glWin, &ww, &wh);
#else
        SDL_GL_GetDrawableSize(glWin, &ww, &wh);
#endif
        presentTarget(glRen, ww, wh);
        omk::glesPresentSurface(glRen, pic, ww, wh);
        const auto sw0 = SDL_GetPerformanceCounter();
        swapOrSubmit(glRen);
        glSwapMs += static_cast<double>(SDL_GetPerformanceCounter() - sw0) * 1000.0 /
                    static_cast<double>(SDL_GetPerformanceFrequency());
        return true;
    }
    return false;
}

void PlayState::OMK_GPU_FN(gpuPresentVerify)(bool& presentedWorld) {
    // `OMK_VERIFY_GPU_PRESENT` on the GLES window: present the world
    // directly, read the window back and compare it byte for byte with
    // the CPU frame composed beside it - the Vulkan verify's GLES twin.
    // Only where the window is the frame's own size (1:1).
    if (gpuFrame && verifyGpuPresent && glRen) {
        int ww = 0, wh = 0;
#if defined(OMK_SDL3)
        SDL_GetWindowSizeInPixels(glWin, &ww, &wh);
#else
        SDL_GL_GetDrawableSize(glWin, &ww, &wh);
#endif
        presentTarget(glRen, ww, wh);
        if (ww == fb.w && wh == fb.h &&
            omk::glesPresentWorld(glRen, gpuVy, gpuVh, fb.w, fb.h, ww, wh)) {
            static std::vector<unsigned char> winPic;
            static long compared = 0, differing = 0;
            omk::glesWindowPicture(glRen, ww, wh, winPic);
            // compared in 565: the driver's 565 -> 888 expansion is
            // its own (rounding on a Mac), so an 888 compare reports
            // the driver (todo/vita-port.md, the 113303 differences)
            long diff = 0;
            for (std::size_t i = 0; i < fb.px.size(); ++i) {
                const unsigned char* q = &winPic[4 * i];
                const int r5 = (q[0] * 31 + 127) / 255, g6 = (q[1] * 63 + 127) / 255,
                          b5 = (q[2] * 31 + 127) / 255;
                if (static_cast<std::uint16_t>((r5 << 11) | (g6 << 5) | b5) != fb.px[i]) ++diff;
            }
            ++compared;
            if (diff) ++differing;
            if (diff || compared % 30 == 0)
                std::printf("gles present verify: frame %ld, %ld pixels differ; %ld of %ld frames differed\n",
                            frameNo, diff, differing, compared);
            swapOrSubmit(glRen);
            presentedWorld = true;
        }
    }
}

// `OMK_GLES_WINDUMP=<path>`: the window's own picture, the run's last frame's
static void dumpWindow(omk::Renderer* r, int w, int h) {
    static const char* path = omk::envStr("OMK_GLES_WINDUMP");
    if (!path || !omk::safeOutputPath(path)) return;
    std::vector<unsigned char> pic;
    omk::glesWindowPicture(r, w, h, pic);
    std::ofstream o(path, std::ios::binary);
    o.write(reinterpret_cast<const char*>(pic.data()), static_cast<std::streamsize>(pic.size()));
}

void PlayState::OMK_GPU_FN(gpuPresentOverlay)(bool& presentedWorld) {
    if (overlayFrame && glRen) {
        // the key resolves into the two planes: C in `fb`, M beside it
        // - only in the BLOCKS a pass touched (`omk::resolveOverlayPlanes`,
        // shared with GL1 and the 3DS); an untouched key pixel stays the key,
        // which the shader reads as "the world" by itself, so M is zero
        // everywhere else and mostly never changes
        static std::vector<std::uint8_t> ovMask, ovMaskRow;
        static std::vector<std::uint64_t> ovMaskBlocks;
        omk::resolveOverlayPlanes(fb.px.data(), fb.w, fb.h, g_ov, ovMask, ovMaskRow, ovMaskBlocks);
        int ww = 0, wh = 0;
#if defined(OMK_SDL3)
        SDL_GetWindowSizeInPixels(glWin, &ww, &wh);
#else
        SDL_GL_GetDrawableSize(glWin, &ww, &wh);
#endif
        presentTarget(glRen, ww, wh);
#if OMK_OPENXR
        // a headset frame whose eyes were drawn: the interface is a LAYER
        // over them (step 6a), not a picture over the world
        const bool asLayer = omk::xr::eyesDrawn();
        omk::glesSetOverlayAsLayer(glRen, asLayer);
#endif
        presentedWorld = omk::glesPresentOverlay(glRen, fb, ovMask.data(), ovMaskRow.data(), ovFade, gpuVy, gpuVh, ww, wh);
#if OMK_OPENXR
        omk::glesSetOverlayAsLayer(glRen, false);
#endif
        if (presentedWorld) {
            if (frames && frameNo + 1 >= frames) dumpWindow(glRen, ww, wh);
            swapOrSubmit(glRen);
        }
    }
}

void PlayState::OMK_GPU_FN(gpuPresentWorld)(bool& presentedWorld) {
    if (!presentedWorld && glRen) {
        int ww = 0, wh = 0;
#if defined(OMK_SDL3)
        SDL_GetWindowSizeInPixels(glWin, &ww, &wh);
#else
        SDL_GL_GetDrawableSize(glWin, &ww, &wh);
#endif
        presentTarget(glRen, ww, wh);
        presentedWorld = omk::glesPresentWorld(glRen, gpuVy, gpuVh, fb.w, fb.h, ww, wh);
        if (presentedWorld) {
            if (frames && frameNo + 1 >= frames) dumpWindow(glRen, ww, wh);
            const auto sw0 = SDL_GetPerformanceCounter();
            swapOrSubmit(glRen);
            glSwapMs += static_cast<double>(SDL_GetPerformanceCounter() - sw0) * 1000.0 /
                        static_cast<double>(SDL_GetPerformanceFrequency());
        }
    }
}

bool PlayState::OMK_GPU_FN(gpuWorldOnWindow)() {
    omk::Renderer& world = *world_;
    bool onVulkan = false;
    if (glRen && &world == glRen) onVulkan = true;
    return onVulkan;
}

void PlayState::OMK_GPU_FN(gpuOverlayDecision)(const char*& keep) {
    omk::Renderer& world = *world_;
    {
        static const bool noOverlay = omk::envFlag("OMK_NO_OVERLAY");
        overlayFrame = softGate && !noOverlay && !verifyGpuPresent &&
                       glRen && &world == glRen;
        if (overlayFrame) {
            // the statistics name the soft gate behind the overlay
            static std::string overlayWhy;
            overlayWhy = std::string("overlay (") + keep + ")";
            keep = overlayWhy.c_str();
        }
    }
}

void PlayState::OMK_GPU_FN(gpuResize)(int, int, bool&) {}
bool PlayState::OMK_GPU_FN(gpuDriverRow)(std::vector<std::string>&) { return false; }
// OMK's options menu: GLES links per-pixel lighting and the mapped shadow into
// its programs, so a change of either RELINKS them (`relinkLighting`)
bool PlayState::OMK_GPU_FN(gpuRelinkLighting)(bool perPixel, bool shadowMap) {
    return glRen && omk::glesRelinkLighting(glRen, perPixel, shadowMap);
}

// OMK's options menu: MSAA, the supersample and the upscale - the target remade
// (`retarget`); GLES has no ambient occlusion
bool PlayState::OMK_GPU_FN(gpuRetarget)(int samples, int ss, float up, float) {
    return glRen && omk::glesRetarget(glRen, samples, ss, up);
}

void PlayState::OMK_GPU_FN(gpuReportTimings)() {
    if (glRen) {
        {
            // THE LADDER (`OMK_GLES_LADDER=1`): deko3d's split, on GLES
            double l[8];
            omk::glesTakeLadder(glRen, l);
            if (l[6] > 0)
                std::printf("frame %ld gles ladder (GPU ms, mean of %.0f): shadow %.2f, reflection %.2f (%.0f frames), "
                            "the frame's draws %.2f, post-pass %.2f, present and the rest %.2f; total %.2f\n",
                            frameNo, l[6], l[0], l[1], l[7], l[2], l[3], l[4], l[5]);
        }
        double g[4];
        omk::glesTakeTimings(g);
        std::printf("frame %ld gles (ms, mean of 60): glReadPixels %.1f, to-565 %.1f, "
                    "texture upload %.1f, present draw %.1f, swap %.1f; "
                    "%.0f buffer patches a frame (%.0f the depth tie's)\n", frameNo,
                    g[0] / 60.0, g[1] / 60.0, g[2] / 60.0, g[3] / 60.0, glSwapMs / 60.0,
                    omk::glesTakePatches() / 60.0, omk::glesTakeTiePatches() / 60.0);
        {
            // the draw-state cache's work (todo/optimization.md step 17)
            long sc[3];
            omk::glesTakeStateCalls(sc);
            std::printf("frame %ld gles state (a frame, mean of 60): %.0f draws, "
                        "%.0f state calls made, %.0f skipped\n", frameNo,
                        sc[0] / 60.0, sc[1] / 60.0, sc[2] / 60.0);
        }
        {
            double gw[7];
            omk::glesTakeWindow(gw);
            std::printf("frame %ld gles world (a frame, mean of 60): %.1f vertex uploads, "
                        "%.1f of them whole, %.1f streamed, %.0f KB sent, %.1f ms; draws %.1f ms, "
                        "ties %.1f ms\n", frameNo,
                        gw[0] / 60.0, gw[5] / 60.0, gw[6] / 60.0, gw[1] / 60.0, gw[2] / 60.0,
                        gw[3] / 60.0, gw[4] / 60.0);
        }
        std::printf("frame %ld overlay: %ld plane rows re-sent in 60 frames\n", frameNo,
                    omk::glesTakeOverlayRows(glRen));
        glSwapMs = 0.0;
    }
}

void PlayState::OMK_GPU_FN(gpuSlowFrameReport)() {
    if (glRen) std::printf("; %s", omk::glesFrameReport().c_str());
}

void PlayState::OMK_GPU_FN(gpuFinishReport)() {
    // the buffers of geometries that are gone (todo/optimization.md step 26)
    if (glRen) {
        long gs[3];
        omk::glesGeometryStats(glRen, gs);
        std::printf("gles: %ld geometries released over the run, %ld vertex buffers and %ld "
                    "posed buffers held at the end\n", gs[0], gs[1], gs[2]);
        // the per-pixel lights a fragment walks (todo/optimization.md step 40)
        long lc[4];
        omk::glesLightCullStats(glRen, lc);
        if (lc[3] > 0) {
            std::printf("gles: per-pixel lighting - %ld lit GL draws; a lit corner walked %.1f lights of the %.1f "
                        "handed (those reaching its chunk's box)\n", lc[0],
                        static_cast<double>(lc[1]) / static_cast<double>(lc[3]),
                        static_cast<double>(lc[2]) / static_cast<double>(lc[3]));
            omk::event("gles.lightcull", {{"draws", lc[0]}, {"walked", lc[1]}, {"handed", lc[2]}, {"corners", lc[3]}});
        }
    }
}

void PlayState::OMK_GPU_FN(gpuVerifyWorldPicture)() {}
