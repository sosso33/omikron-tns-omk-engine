// SPDX-License-Identifier: GPL-3.0-or-later
// The `OMK_*` switches: the table and the one reader (`env.h`).
#include "platform/env.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace omk {

namespace {

// EVERY SWITCH, in `strcmp` order (the lookup is a binary search, and a
// `static_assert` below refuses an unsorted table). A check named in brackets
// is the `verify.py` check that sets it. "A/B" is a switch that puts back the
// way something was done before, so the two can be laid side by side; a
// "log" prints lines and changes nothing else.
constexpr const char* kSwitches[] = {
    "OMK_ACTIVE_POOL_ONLY",     // A/B: a staged body's program looked up in the active pool alone - the old, wrong lookup (engine: walk-in scene)
    "OMK_AUDIO_DEVICE",         // the world's audio device opened in a --frames run too, which never opens it (engine: sdl3)
    "OMK_BENCH_FIXED",          // =1 the bench's run steps 1/30 s a frame whatever the frame took, on a fixed seed: one pass, replayed (engine: bench replay)
    "OMK_BENCH_SHOTS",          // =<dir> the bench writes each step's last frame there (step-NN-WxH.bin, RGB565)
    "OMK_BENCH_STEPS",          // =2,19,23 the bench runs only those steps (their numbers in the full list), or by name: a|b, `_` for a space
    "OMK_BENCH_VARY",           // =NAME=v1,v2 the bench's steps again under each value of that variable
    "OMK_BLOOM",                // run_vulkan: the remaster's bloom at S (engine: bloom and grade)
    "OMK_BODYLOG",              // log: every staged body's line every frame, culled or not (engine: beat handover)
    "OMK_CAMEYE",               // log: the resolved camera eye every frame (camera travel)
    "OMK_CAMLOG",               // =1 log: transitions, camera requests and moves, scene ops, zone prunes, and the camera as drawn (engine: player move)
    "OMK_CAM_OBSTRUCT_PROBE",   // log: one line a frame from the camera obstruction test, `sub_417070` (engine: camera obstruction)
    "OMK_CLIPLOG",              // log: a frame's clip-distance test against the staged bodies, for hunting a flicker
    "OMK_CPU_MIRROR",           // A/B: the mirror through the CPU read-back fallback instead of the stencil
    "OMK_CPU_MOTION",           // A/B: the moving meshes posed on the CPU on a renderer that poses them (engine: dirty corners)
    "OMK_CPU_PLAYER",           // A/B: the player posed on the CPU on a renderer that poses bodies
    "OMK_CPU_SKY",              // A/B: the sky moved on the CPU on a renderer that moves it
    "OMK_DEKO_CLEAR",           // deko3d: the swapchain image cleared MAGENTA under the present pass (the images reach the screen?) (todo/deko3d.md)
    "OMK_DEKO_CULL_SIGN",       // =-1 deko3d: the back-face cull's sense flipped, if the rooms turn inside out (todo/deko3d.md)
    "OMK_DEKO_EASU_GATHER",     // A/B deko3d: the upscale's EASU through textureGather (the cyan picture) instead of fetched texels (todo/deko3d.md)
    "OMK_DEKO_FSR_AMD",         // A/B deko3d: the upscale through AMD's FSR header (uam) instead of GLES's float transcription (todo/deko3d.md)
    "OMK_DEKO_FULL",            // A/B deko3d: the full scene shader on every draw, not the original's module where it may (todo/deko3d.md)
    "OMK_DEKO_LADDER",          // deko3d: a timestamp at each rung of a frame, each span's GPU ms said every 60 frames; =2 a full barrier before each (todo/deko3d.md)
    "OMK_DEKO_NO_COMPRESS",     // A/B deko3d: the scene's colour, the post-pass's source and the reflection made without hardware compression, as before 2026-11-29 (todo/deko3d.md)
    "OMK_DEKO_POST_PROBE",      // =N deko3d: the post-pass and the reflection taken apart (1 no post-pass, 2 no glow, 3 the reflection's pass empty, 4 the whole post.frag's final pass, 9 cycling; todo/deko3d.md)
    "OMK_DEKO_PRESENT_PROBE",   // =N deko3d: the present pass taken apart (1 a black shader, 2 no dither, 3 no draw, 4 the integer module, 5/6 the texel copied by texelFetch/texture(), 9 cycling; todo/deko3d.md)
    "OMK_DEKO_PROBE",           // =N deko3d: one part of the scene's GPU time taken away (1 trivial shader, 2 no cutout shader, 3 no pixel, 4 one push a draw, 5 a ring of blocks, 6 no draw, 7 no pixel nor state change)
    "OMK_DEKO_SHADOW_FLIP",     // =1 A/B deko3d: the mapped shadow's depth pass drawn Y-negated as the scene's projection is - a false streak (todo/deko3d.md D4d)
    "OMK_DEKO_SLOTS",           // =1..3 deko3d: frames in flight (default 2; 1 one frame at a time, as first light) (todo/deko3d.md)
    "OMK_DEKO_TRACE",           // =N deko3d: the first N presents said step by step, each fence waited for (default 3)
    "OMK_DIRTY_AUDIT",          // GLES: checks the dirty-corner list is complete on every partial upload
    "OMK_EAGER_SOUPS",          // A/B: every collision soup built at the load instead of when first asked (engine: lazy collision)
    "OMK_EVENTS",               // the `@evt` lines beside the prose (`platform/events.h`): machine-readable records for the checks
    "OMK_FADELOG",              // =1 log: the screen fade's terms when they change (engine: fight letterbox)
    "OMK_FEETLOG",              // =<actor> log: that body's lowest drawn corner against the floor, every 30 frames (engine: astaroth floor)
    "OMK_FIGHT_REFUSE",         // the frontend refuses every fight, so a script's wait for event 2 shows (engine: fight park)
    "OMK_FORCE_BC_CODECS",      // =1 GLES takes the pack's BC blocks where the GL names no BPTC (the sanitizers' run)
    "OMK_FRAMES_IN_FLIGHT",     // =2 Vulkan: the next frame recorded while the GPU runs this one; 1 the default (engine: vulkan sync)
    "OMK_GL1",                  // =0: the GL1 build draws with the software reference (engine: gl1 backend)
    "OMK_GL1_COMPOSITE",        // GL1: the interface composed on the CPU instead of drawn as an overlay
    "OMK_GL1_CPU_FOG",          // GL1: the fog per vertex on the CPU, not OpenGL's linear fog on the card (--gl1-cpu-fog)
    "OMK_GL1_FIT_PROBE",        // =<file> GL1: the window fit's pixels read back and compared on the 60th fitted frame, the window written there (engine: gl1 window fit)
    "OMK_GL1_FOG_UNIT",         // GL1 with no colour sum: the fog on ARB_multitexture's second unit, not a second pass (--gl1-fog-unit)
    "OMK_GL1_LOCK_UNLISTED",    // GL1: EXT_compiled_vertex_array taken as offered where the driver exports it unlisted - the M1 (engine: gl1 backend)
    "OMK_GL1_NO_CLIENT",        // GL1 on Mac OS X: GL_APPLE_client_storage left unused for the window's texture
    "OMK_GL1_NO_COLOUR_SUM",    // GL1: the colour sum taken as absent, as on an OpenGL 1.1 driver - the fog on the second unit or in a second pass (engine: gl1 backend)
    "OMK_GL1_NO_FIT",           // GL1: every scaled frame composed on the CPU again, not fitted on the card (todo/handoff-classic-mac.md 3h)
    "OMK_GL1_NO_LOCK",          // GL1: the vertex arrays not locked around each draw call (EXT_compiled_vertex_array; --gl1-no-lock)
    "OMK_GL1_NO_SKIP",          // GL1: the whole-mesh frustum skip off, to show it changes no pixel (engine: gl1 backend)
    "OMK_GL1_OFFSCREEN",        // GL1, the SDL build on Mac OS X: the offscreen target and its readback kept, not the window's own context
    "OMK_GL1_PER_CORNER",       // GL1: every draw submitted corner by corner, not in the original's shape (--gl1-per-corner)
    "OMK_GL1_WINDOW",           // =WxH GL1: the window opened at that size instead of the frame's - the scaled present (engine: gl1 window fit)
    "OMK_GLES_GPU_WAIT",        // =1 GLES: a glFinish before the swap, its wait taken as the frame's GPU time - for a GL with no timer (the Vita)
    "OMK_GLES_GRADE_PRESENT",   // GLES: the city grade in the present pass, as the Vita draws it, not the post pass (engine: gles grade present)
    "OMK_GLES_LADDER",          // GLES on the Switch: GPU timestamps per pass - shadow, reflection, draws, post, present - said every 60 frames; =2 a glFinish before each, the work done rather than taken (todo/deko3d.md)
    "OMK_GLES_LIGHT_CHUNK",     // GLES: the side, game units, a lit batch is cut to for its lights (0: whole; todo/optimization.md step 40)
    "OMK_GLES_LIGHT_SLACK",     // GLES: the lights a sent list may hold beyond a draw's own and be kept (todo/optimization.md step 40)
    "OMK_GLES_NO_HIGHP",        // GLES: the fragment stage taken for one with no highp float - the upscale refused (engine: gles upscale)
    "OMK_GLES_NO_LIGHT_CULL",   // GLES: every lit draw walks all the pass's lights, not those reaching its box (todo/optimization.md step 40)
    "OMK_GLES_NO_STATE_CACHE",  // GLES: the draw-state cache off (engine: gles state cache)
    "OMK_GLES_PACK_MIPS",       // =1 the Vita: a pack texture's own mip chain (off by default: the console drew other textures through its lower levels)
    "OMK_GLES_PARTS",           // =word+word GLES: the frame's parts - special, light (the same picture; the two are the default, =0 the general programs), copy, half (instruments, a wrong one) (engine: gles parts)
    "OMK_GLES_POST_NO_COPY",    // GLES: the post pass reads the world target where it is and writes its own, as the Vita draws it - no copy (engine: gles post no copy)
    "OMK_GLES_WINDUMP",         // =<path> GLES: the window's own picture written on the last frame (engine: gles overlay)
    "OMK_GL_COUNT",             // =1 the Vita's bench: the submit's time split between OMK, vitaGL and libgxm (platform/glcount.h); it slows the frame
    "OMK_GL_FLUSH",             // =N GLES hands its commands to the GPU (glFlush) every N draws - an instrument
    "OMK_GL_RELAY",             // =0 the Vita: the GL calls kept on the game's thread - by default queued and made on a render thread of their own, from the first swap (backends/vita/glrelay_vita.cpp); never with OMK_GL_COUNT
    "OMK_GPU_PRESENT_STATS",    // log: the GPU present's counts every 30 frames (engine: gpu present)
    "OMK_GPU_TIMES",            // Vulkan: the GPU's time per pass (shadow, reflection, scene, post), every 60 frames
    "OMK_GRADE",                // =<file.cube> run_vulkan: the remaster's grade (engine: bloom and grade)
    "OMK_GUNMAN_FEET",          // A/B: a gunman on his shoot clips seated by his FEET on the walkable floor, the old reading (todo/drift-audit.md M6)
    "OMK_GXM_CULL_SIGN",        // =-1 the Vita's libgxm build: the hardware cull turned round (todo/gxm.md "the cull")
    "OMK_GXM_PACK_MIPS",        // =N the Vita's libgxm build: the most mip levels a pack texture keeps, 1 none (default: its whole chain; todo/gxm.md G4)
    "OMK_HEAP_CHECK",           // =1 every new block guarded and listed, the guards read after each frame phase
    "OMK_HIDDEN_WINDOW",        // the GPU window created hidden, the present kept - for profiling (engine: gles overlay)
    "OMK_KOTRACE",              // =1 log: a knocked-out fighter's channel, tick by tick
    "OMK_LBLOG",                // =1 log: which term holds the letterbox bars, when it changes
    "OMK_LOAD_DELAY_MS",        // =<ms> the set-loading job sleeps first - a slow card, desktop only
    "OMK_LOAD_GATE",            // the load gated on the set's arrival on a desktop, as on the Vita
    "OMK_LOOK_ALL",             // every staged actor turns his head to the player
    "OMK_MARKS_MS",             // =<ms> a frame longer than this names its slowest sections (default 150)
    "OMK_MESH_AT",              // =<mesh> log: that mesh's corners as the set's buffer holds them; also keeps moving meshes on the CPU (engine: node rest)
    "OMK_MOVING_GRID",          // A/B: the ground grid rebuilt every moving frame instead of grouped per mesh
    "OMK_NOCLOUD",              // the start menu's cloud left out of a screen render (engine: screen scale)
    "OMK_NOUI",                 // the interface left out of the frame - the HUD, the bars, the fight gauges (engine: fight letterbox)
    "OMK_NO_AMBIENT_CLAMP",     // A/B: a set's ambient floor not clamped (engine: ambient clamp)
    "OMK_NO_BLOCK_FORMATS",     // the pack's KTX2 block files not read - its PNGs uploaded, for comparison (engine: block formats)
    "OMK_NO_BODY_SPLASHES",     // =1 no splashes at the bodies' feet and on their heads in the 3D rain (engine: rain 3d)
    "OMK_NO_CAM_COLLIDE",       // the follow camera's collision with the set off (engine: camera collision)
    "OMK_NO_CULL",              // both faces drawn - the back-face cull off (engine: back-face cull)
    "OMK_NO_DIRTY",             // A/B: whole uploads instead of the dirty corners (engine: dirty corners)
    "OMK_NO_DRIPS",             // =1 no drips off the roofs' edges in the rain (engine: rain 3d)
    "OMK_NO_DUST",              // =1 the restored sand's dust fog left out, its grains and grade kept (engine: rain 3d)
    "OMK_NO_DUST_PASS",         // =1 GLES computes the sand's dust in each draw, not once a pixel from the depth
    "OMK_NO_FX_GATE",           // A/B: every particle drawn, none gated by distance (engine: particle gate)
    "OMK_NO_GEOMETRY_RELEASE",  // GLES: a destroyed geometry's GPU state kept (engine: geometry release)
    "OMK_NO_GPU_CLOUD",         // the menus' cloud stretched on the CPU, not under the interface on the GPU (engine: gpu cloud)
    "OMK_NO_GPU_PRESENT",       // the GPU window hidden and every frame read back - a measurement run (engine: grey bank)
    "OMK_NO_GROUND_GRID",       // A/B: the floor probe as a linear scan instead of through the grid (engine: ground grid)
    "OMK_NO_GUSTS",             // =1 the 3D rain and its veils lean only with the original's wind - no gusts (engine: rain 3d)
    "OMK_NO_HALO",              // =1 the rain's halos left out: the bloom as it is dry (engine: rain 3d)
    "OMK_NO_LEVEL_QUERY",       // =1 the second floor level taken as seen: no occlusion test, its pass whenever in shot (engine: floor levels)
    "OMK_NO_LOAD_GATE",         // the Vita's load gate off
    "OMK_NO_MIRROR",            // a mirror drawn as a flat pane instead of reflecting
    "OMK_NO_NEON",              // the generic loop instead of the NEON one, for comparing
    "OMK_NO_OVERLAY",           // the interface composed on the CPU instead of drawn as an overlay (engine: gles overlay)
    "OMK_NO_PED_LOD",           // A/B: every walker on its largest skeleton
    "OMK_NO_PROGSPIN",          // diagnostic: a scene call's Euler not applied to the body
    "OMK_NO_PUDDLES",           // =1 the wet floors an even film, no puddles (engine: wet floors)
    "OMK_NO_RAIN_STRIPS",       // =1 the 3D rain's drop strips left out of the draw, the rest kept (measuring their GPU cost)
    "OMK_NO_ROOTSPIN",          // diagnostic: a scene clip's root motion not turned by the call's Euler (engine: scene facing)
    "OMK_NO_SET_TWIN",          // the later of two coincident door faces drawn too - the flicker it removes (engine: door twin)
    "OMK_NO_SIDECULL",          // A/B: the staged-body side cull off (engine: unlimited clip)
    "OMK_NO_SPLASHES",          // =1 no splashes where the 3D rain meets the floor (engine: rain 3d)
    "OMK_NO_STREAKS",           // =1 the lights' streaks on the wet floors left out (engine: wet floors)
    "OMK_NO_STREAM",            // GLES: the streamed upload off where it is on by default
    "OMK_NO_SWEEP_GRID",        // A/B: the body and camera sweeps as a linear scan instead of through the grids
    "OMK_NO_TIE",               // the coincident-face depth tie off (engine: sign tie)
    "OMK_NO_TIE_BAKE",          // A/B: the depth tie per frame instead of baked (engine: gles tie bake)
    "OMK_NO_TILES",             // the tiled point lights off: the nearest 60 instead (engine: emitter light)
    "OMK_NO_TILT",              // A/B: a scene clip's pitch and roll not applied, the yaw alone - the old drawing (engine: scene tilt)
    "OMK_NO_VEIL",              // =1 the rain's distant veils left out, the rest of the remaster's rain kept (engine: rain 3d)
    "OMK_NO_WET_BODIES",        // =1 the bodies stay dry in the rain (engine: wet floors)
    "OMK_NO_WET_WALLS",         // =1 the rain wets the floors alone, no wall (engine: wet floors)
    "OMK_NO_ZONE_BAND",         // a trigger zone's height band not tested
    "OMK_PANEL_CHECK",          // 3DS: the bottom-screen panel checks what it draws
    "OMK_PED_LOD_MAX",          // =<n> no walker skeleton past level n (default 3)
    "OMK_PLY",                  // log: the player's posed height span every frame, =<n> every n; keeps him posed on the CPU (engine: player vertical)
    "OMK_POOL_PAD",             // =<n> n spare copies of texture slot 0, to push the pool past 64 (engine: pool past 64)
    "OMK_POOL_TWICE",           // A/B: textures dropped and re-sent on an arrival, the old order
    "OMK_POST_MESSAGE",         // =<msg>@<frame> posts that message on that frame (engine: mirror park)
    "OMK_PRELOAD_DELAY_MS",     // =<n> each preload's job sleeps n ms first, so a walk releases one while it prepares (engine: preload)
    "OMK_PRELOAD_HELD",         // =<n> the preload radius holds at most n sets, not 6 (2 on software) - its cap within a short walk (engine: preload)
    "OMK_PRESENT_CHECK",        // GLES: the row-by-row present compared with the whole one
    "OMK_PRESENT_IMMEDIATE",    // Vulkan: present without v-sync where IMMEDIATE is offered (measuring a frame's GPU cost)
    "OMK_PRESENT_ROWS",         // GLES: the present row by row always - the Vita's path on a desktop
    "OMK_PROGYAW_NEG",          // diagnostic: a scene call's Euler applied with its sign turned
    "OMK_RECORD_FEET",          // A/B: a placement record's body seated by its FEET on the walkable floor, the old reading (todo/drift-audit.md M6)
    "OMK_REFL_UNLIT",           // Vulkan: the water/floor reflection without its own tiled lights, as before (engine: floors)
    "OMK_RENDERER",             // =gles|deko3d the Switch NRO with both GPU backends: the one this run opens, beating [OMK] renderer (todo/deko3d.md)
    "OMK_ROOTSPIN_NEG",         // diagnostic: a scene clip's root delta turned the other way, the body left alone
    "OMK_SHADOWLOG",            // log: the shadows' light, the player's feet and a walker's shadow, periodically (engine: character shadow)
    "OMK_SKIN_FAR",             // every staged body posed, in view or not
    "OMK_SKIP_EFFECT",          // =<n> set-piece effect n left unspawned
    "OMK_STAGE_PROBE",          // log: the staged bodies' placement every frame, every body posed (engine: scene facing)
    "OMK_STICKY_EULER",         // A/B: a scene call's Euler kept across steps - the old, wrong reading (engine: scene facing)
    "OMK_STREAM",               // GLES: the streamed upload on where it is off by default
    "OMK_SWAP_LEVELS",          // =1 the two reflecting floor levels swapped: the frame's from the second quarter (engine: floor levels)
    "OMK_SWIMTRACE",            // log: the swimmer's probes every tick
    "OMK_SWITCH_FAKE_DOCK",     // =N Switch: the operation mode taken as flipped at frame N and back at 2N - the dock's resize tried without docking (todo/deko3d.md D3)
    "OMK_SYNC_SETS",            // A/B: a set loaded on the frame's own thread instead of a job
    "OMK_TEXTURE_MEMORY",       // =<bytes> GL1: the free texture memory to size the textures by (engine: gl1 backend)
    "OMK_TEXTURE_PACK",         // =<dir> run_vulkan / gles_probe: the texture pack (engine: texture pack)
    "OMK_TIE_LOG",              // log: the depth tie's decisions per upload (engine: gles tie bake)
    "OMK_TIE_STATS",            // log: how each large geometry's revisions were answered, every 30 frames (engine: dirty corners)
    "OMK_TILES_LOOSE",          // the tiled lights binned without their box test or cap (engine: emitter light)
    "OMK_TILT_NEG",             // A/B: a scene clip's pitch and roll applied with the opposite sign; the sign as written is read (todo/drift-audit.md M7)
    "OMK_TRACE_ACTOR",          // =<actor> log: that body's placement and pose source every frame (program placement)
    "OMK_TRACE_MOTION",         // log: each moving mesh's motion as it is applied
    "OMK_TRANSIENT_MOTIONS",    // A/B: a scene's mesh motions per tick - the old, wrong reading (engine: node rest)
    "OMK_TUNNEL",               // =1 log: the transition refusals that lost the tunnel's far door
    "OMK_UPLOAD_LOG",           // log: every whole vertex upload, by geometry and size
    "OMK_UPLOAD_PROBE",         // =<an .astc.ktx2> GLES times one 1024 upload in each compressed format named
    "OMK_VERIFY_GPU_CLOUD",     // the GPU cloud's frame checked against the CPU's composition (engine: gpu cloud)
    "OMK_VERIFY_GPU_PRESENT",   // the GPU present's picture checked against the CPU's (engine: gpu present)
    "OMK_VERIFY_GROUND",        // the floor probe through the grid and the scan both, counted (engine: ground grid)
    "OMK_VERIFY_PATCH",         // the full merge beside the in-place one, compared bit for bit (engine: patch index)
    "OMK_VERIFY_SPLIT",         // the two-layer grid against the linear scan every moving frame (engine: split grid)
    "OMK_VK_IMAGE_FAIL",        // =<what> Vulkan: every image of that category refused as out of memory (engine: vulkan images)
    "OMK_VMTRACE",              // log: every instruction a script context executes, with its status
    "OMK_VRLOG",                // =1 log: the VR camera's head and aim (engine: vr modes)
    "OMK_WATER_LEVELS",         // texpack_tool water: every level of horizontal additive area, not the plane alone
    "OMK_WATER_NO_CPU_CLIP",    // =1 the water reflection is handed the whole scene, clipped by its shader alone (engine: water reflection)
    "OMK_WEATHER_SKIP_MS",      // =<ms> the weather's clock jumps that far on frame 1 (engine: weather)
    "OMK_WET_BODY_COVER_AT",    // =N every body under cover from frame N: the drying seen (engine: wet floors)
    "OMK_WET_NO_BLEND",         // =1 the wet floors' open sky is not written into the corners - wet and dry meet at triangle edges (engine: wet floors)
    "OMK_WET_PLANE_EXACT",      // =1 a wet floor reflects only within 4 of the plane, as a listed floor (engine: wet floors)
    "OMK_WET_RUN_BOXES",        // =1 the wet floors' rays through the meshes' boxes, not the grid - the same answers, slower (engine: wet floors)
};
constexpr int kCount = static_cast<int>(sizeof kSwitches / sizeof kSwitches[0]);

constexpr int compare(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}
constexpr bool sorted() {
    for (int i = 1; i < kCount; ++i)
        if (compare(kSwitches[i - 1], kSwitches[i]) >= 0) return false;
    return true;
}
static_assert(sorted(), "env.cpp's switch table must be in strcmp order, without repeats");

// The environment as the first read found it.
struct Snapshot {
    std::string value[kCount];
    bool set[kCount] = {};
    Snapshot() {
        for (int i = 0; i < kCount; ++i)
            if (const char* e = std::getenv(kSwitches[i])) { set[i] = true; value[i] = e; }
    }
};

int indexOf(const char* name) {
    int lo = 0, hi = kCount - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const int c = std::strcmp(name, kSwitches[mid]);
        if (c == 0) return mid;
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return -1;
}

Snapshot& snapshot() {
    static Snapshot snap;
    return snap;
}

}  // namespace

const char* envStr(const char* name) {
    const int i = indexOf(name);
    if (i < 0) {
        std::fprintf(stderr, "env: %s is not in src/platform/env.cpp's table - read uncached\n", name);
        return std::getenv(name);
    }
    const Snapshot& snap = snapshot();
    return snap.set[i] ? snap.value[i].c_str() : nullptr;
}

bool envOverride(const char* name, const char* value) {
    const int i = indexOf(name);
    if (i < 0) return false;
    Snapshot& snap = snapshot();
    snap.set[i] = value != nullptr;
    snap.value[i] = value ? value : "";
    return true;
}

bool envFlag(const char* name) { return envStr(name) != nullptr; }

bool envOn(const char* name) {
    const char* e = envStr(name);
    return e && *e == '1';
}

long envInt(const char* name, long unset) {
    const char* e = envStr(name);
    return e ? std::atol(e) : unset;
}

double envNum(const char* name, double unset) {
    const char* e = envStr(name);
    return e ? std::atof(e) : unset;
}

}  // namespace omk
