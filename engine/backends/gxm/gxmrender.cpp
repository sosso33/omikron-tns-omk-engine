// SPDX-License-Identifier: GPL-3.0-or-later
// THE GXM BACKEND - the PS Vita's own GPU library, libgxm (`todo/gxm.md`).
//
// The reader's call of 2026-12-19 (*"fais le backend libgxm entier"*), after
// vitaGL's mipmapped compressed textures drew another run's memory on the
// console and its compiler, cache and link crashed in turn. It follows the
// GLES backend decision for decision (`backends/gles/glesrender.cpp` - the
// same vertex, the same shading, the same present), with the Vulkan backend
// (`backends/vulkan/vkrender.cpp`) as the model of a backend that owns its
// memory and its frames, and the Rayman 3 port's libgxm renderer (the
// reader's own, `port/render/gxm/`) for the library's idioms. `PORTING` A2's
// rule holds: a backend receives decisions and turns them into API calls.
//
// **G1, first light:** the original's picture - the scene pass into an
// RGBA8 target, the texture pool, the present (the 565 dither, as GLES's
// lighter pass) of the world and of a CPU-composed `Surface`, `readback`.
// Not yet (each answers "no" through the boundary, so the frontend does what
// it does for a backend without it): the GPU's poses, the depth tie, the
// overlay planes, the texture pack, every remaster pass, MSAA.
//
// What libgxm asks for that GL hid:
//   * MEMORY is the program's: CDRAM for the targets and textures, uncached
//     main memory for the vertex buffers, each mapped for the GPU, cut by a
//     first-fit pool; a block freed waits for the frames that may read it.
//   * SHADERS are Cg, compiled at run time by Sony's libshacccg (the same
//     `ur0:data/libshacccg.suprx` vitaGL loads) and kept as `.gxp` in
//     `ux0:data/omk/gxm/`; a FRAGMENT program is made per blend by the shader
//     patcher, so the three blends are three programs.
//   * NO CLEAR: the depth starts at its background value (force-load off),
//     the colour from a quad.
//   * FRAMES IN FLIGHT: three display buffers in the display queue; a frame's
//     per-frame memory is reused once its notification says the GPU is done.
#include <psp2/common_dialog.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/shacccg.h>

#include "o3de/drawcore.h"
#include "o3de/geom3do.h"
#include "o3de/raster.h"
#include "o3de/renderer.h"
#include "o3de/shimmer.h"
#include "o3de/texpack.h"
#include "o3de/colourgrade.h"
#include "formats/ktx2.h"
#include "platform/env.h"
#include "ui/surface.h"

#include "gxmshaders.inl"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace omk {
namespace {

constexpr int kDisplayW = 960, kDisplayH = 544, kDisplayStride = 960;
constexpr int kBuffers = 3;                         // display buffers, and frames in flight
constexpr unsigned kCdramPool = 64u << 20;          // targets, textures
// vertex buffers, the index sequence, the quads: the most asked, halved
// down to the least while the system refuses (the newlib heap has 192 MB of
// the main memory already, `vita_main.cpp`)
constexpr unsigned kMainPoolMost = 48u << 20, kMainPoolLeast = 12u << 20, kMainHeadroom = 8u << 20;
constexpr unsigned kMaxIndex = 1u << 19;            // the sequence 0, 1, 2... a draw's corners index
constexpr float kFar = 200000.0f;                   // GLES's far plane (`setView`)
constexpr int kOffsetBias = 8;
constexpr bool kCullBack = true;                    // GLES's `kGlesCullBack`: the rasterizer's back face is GL's BACK                      // the dither offsets' bias in their texture (GLES's)
constexpr std::size_t align(std::size_t x, std::size_t a) { return (x + a - 1) & ~(a - 1); }

// ---- the GPU's memory: blocks, mapped, cut first-fit ---------------------
void* memBlock(SceKernelMemBlockType type, unsigned size, int gpuAttr, SceUID* uid) {
    size = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? static_cast<unsigned>(align(size, 256u << 10))
                                                          : static_cast<unsigned>(align(size, 4u << 10));
    *uid = sceKernelAllocMemBlock("omk_gxm", type, size, nullptr);
    if (*uid < 0) {
        std::printf("gxm: a block of %u KB (type 0x%08x) refused: 0x%08x\n", size >> 10,
                    static_cast<unsigned>(type), static_cast<unsigned>(*uid));
        std::fflush(stdout);
        return nullptr;
    }
    void* p = nullptr;
    sceKernelGetMemBlockBase(*uid, &p);
    if (gpuAttr && sceGxmMapMemory(p, size, static_cast<SceGxmMemoryAttribFlags>(gpuAttr)) < 0) {
        sceKernelFreeMemBlock(*uid);
        *uid = -1;
        return nullptr;
    }
    return p;
}

struct Pool {
    unsigned char* base = nullptr;
    unsigned size = 0, used = 0, peak = 0;
    std::vector<std::pair<unsigned, unsigned>> holes;   // offset, size; sorted
    bool init(SceKernelMemBlockType type, unsigned bytes) {
        SceUID uid;
        base = static_cast<unsigned char*>(memBlock(type, bytes, SCE_GXM_MEMORY_ATTRIB_RW, &uid));
        if (!base) return false;
        size = bytes;
        holes = {{0u, bytes}};
        return true;
    }
    // -> the offset, or ~0u
    unsigned alloc(unsigned bytes, unsigned al) {
        for (std::size_t i = 0; i < holes.size(); ++i) {
            auto& h = holes[i];
            const unsigned start = static_cast<unsigned>(align(h.first, al)), pad = start - h.first;
            if (h.second < pad + bytes) continue;
            const unsigned after = h.second - pad - bytes;
            if (pad == 0) {
                h.first += bytes;
                h.second -= bytes;
                if (h.second == 0) holes.erase(holes.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                h.second = pad;
                if (after) holes.insert(holes.begin() + static_cast<std::ptrdiff_t>(i) + 1, {start + bytes, after});
            }
            used += bytes;
            peak = std::max(peak, used);
            return start;
        }
        return ~0u;
    }
    void free(unsigned off, unsigned bytes) {
        used -= bytes;
        auto it = std::lower_bound(holes.begin(), holes.end(), std::make_pair(off, 0u));
        it = holes.insert(it, {off, bytes});
        // the neighbours merged
        if (it + 1 != holes.end() && it->first + it->second == (it + 1)->first) {
            it->second += (it + 1)->second;
            holes.erase(it + 1);
        }
        if (it != holes.begin() && (it - 1)->first + (it - 1)->second == it->first) {
            (it - 1)->second += it->second;
            holes.erase(it);
        }
    }
};
enum PoolId { kCdram = 0, kMain = 1 };
struct Block { int pool = -1; unsigned off = 0, size = 0; };

// ---- the shader compiler (libshacccg) and its cache ------------------------
int g_compiler = -1;   // -1 unknown, 0 absent, 1 loaded
void* shaccAlloc(unsigned int n) { return std::malloc(n); }
bool compilerReady() {
    if (g_compiler >= 0) return g_compiler == 1;
    g_compiler = 0;
    for (const char* path : {"ur0:data/libshacccg.suprx", "ur0:data/external/libshacccg.suprx"}) {
        if (sceKernelLoadStartModule(path, 0, nullptr, 0, nullptr, nullptr) >= 0) {
            g_compiler = 1;
            sceShaccCgSetDefaultAllocator(shaccAlloc, std::free);
            std::printf("gxm: the shader compiler - %s (%s)\n", path, sceShaccCgGetVersionString());
            break;
        }
    }
    if (!g_compiler) std::printf("gxm: no libshacccg.suprx in ur0:data - only cached shaders will build\n");
    return g_compiler == 1;
}
SceShaccCgSourceFile g_source;
SceShaccCgSourceFile* openSource(const char*, const SceShaccCgSourceLocation*, const SceShaccCgCompileOptions*,
                                 const char**) {
    return &g_source;
}
constexpr const char* kCacheDir = "ux0:data/omk/gxm";

// a Cg program for the patcher, from the cache or compiled: its bytes, or empty
std::vector<unsigned char> compileCg(const std::string& src, bool fragment, const char* name) {
    std::uint64_t h = 0xcbf29ce484222325ull ^ (fragment ? 1u : 0u);
    for (const char c : src) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
    char path[96];
    std::snprintf(path, sizeof path, "%s/%016llx.gxp", kCacheDir, static_cast<unsigned long long>(h));
    std::vector<unsigned char> prog;
    if (std::FILE* f = std::fopen(path, "rb")) {
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 64 && n < (1 << 20)) {
            prog.resize(static_cast<std::size_t>(n));
            if (std::fread(prog.data(), 1, prog.size(), f) != prog.size()) prog.clear();
        }
        std::fclose(f);
        if (!prog.empty() && sceGxmProgramCheck(reinterpret_cast<const SceGxmProgram*>(prog.data())) >= 0) return prog;
        prog.clear();
    }
    if (!compilerReady()) return prog;
    g_source.fileName = fragment ? "omk_fragment.cg" : "omk_vertex.cg";
    g_source.text = src.c_str();
    g_source.size = static_cast<SceUInt32>(src.size());
    SceShaccCgCompileOptions opt;
    sceShaccCgInitializeCompileOptions(&opt);
    opt.mainSourceFile = g_source.fileName;
    opt.targetProfile = fragment ? SCE_SHACCCG_PROFILE_FP : SCE_SHACCCG_PROFILE_VP;
    opt.entryFunctionName = "main";
    opt.locale = SCE_SHACCCG_ENGLISH;
    opt.optimizationLevel = 3;
    opt.useFastmath = 1;
    opt.useFastint = 1;
    SceShaccCgCallbackList cb;
    sceShaccCgInitializeCallbackList(&cb, SCE_SHACCCG_TRIVIAL);
    cb.openFile = openSource;
    const SceShaccCgCompileOutput* out = sceShaccCgCompileProgram(&opt, &cb, 0);
    if (out && out->programData && out->programSize > 0) {
        prog.assign(reinterpret_cast<const unsigned char*>(out->programData),
                    reinterpret_cast<const unsigned char*>(out->programData) + out->programSize);
        sceIoMkdir(kCacheDir, 0777);
        char tmp[104];
        std::snprintf(tmp, sizeof tmp, "%s.tmp", path);
        if (std::FILE* f = std::fopen(tmp, "wb")) {
            const bool ok = std::fwrite(prog.data(), 1, prog.size(), f) == prog.size();
            std::fclose(f);
            sceIoRemove(path);
            if (ok) sceIoRename(tmp, path);
            else sceIoRemove(tmp);
        }
        std::printf("gxm: compiled %s (%zu bytes)\n", name, prog.size());
    } else {
        std::fprintf(stderr, "gxm: %s did not compile:\n", name);
        for (int i = 0; out && i < out->diagnosticCount; ++i)
            std::fprintf(stderr, "gxm:   line %u: %.300s\n",
                         out->diagnostics[i].location ? out->diagnostics[i].location->lineNumber : 0u,
                         out->diagnostics[i].message);
    }
    if (out) sceShaccCgDestroyCompileOutput(out);
    return prog;
}

// the GLES vertex (`glesrender.cpp`'s `GpuVert`): 9 floats
struct GpuVert { float x, y, z, u, v, r, g, b, phase; };
static_assert(sizeof(GpuVert) == 36, "the scene vertex is 36 bytes");
// ...and a posed body's REST corner (`GpuPoseVert`): its mesh's slot, its normal
struct GpuPoseVert { GpuVert v; float slot; float nx, ny, nz; };
static_assert(sizeof(GpuPoseVert) == 52, "the posed vertex is 52 bytes");
constexpr int kPoseSlots = 32;        // `uPose[128]`: four rows a slot (GLES's)
constexpr int kVertexLights = 8;      // `uLight[16]`: two a light (GLES's on the Vita)
constexpr float kTieLoserPhase = 8192.0f;   // a baked tie loser's phase moved down by it (GLES's)

// THE SGX's SWIZZLE (vitaGL's `SwizzleTexData1x1`, `todo/gxm.md` G4): in
// BLOCKS, the bits of x and y interleaved inside the square of the smaller
// side, the squares laid one after another along the longer. Done HERE, on the
// CPU, synchronously: vitaGL copied a pack's levels with `sceGxmTransferCopy`,
// queued, from temporary buffers - the mips the console drew from other
// textures' memory (`vita-port.md` "the mips").
std::uint32_t part1By1(std::uint32_t x) {
    x &= 0x0000ffffu;
    x = (x ^ (x << 8)) & 0x00ff00ffu;
    x = (x ^ (x << 4)) & 0x0f0f0f0fu;
    x = (x ^ (x << 2)) & 0x33333333u;
    x = (x ^ (x << 1)) & 0x55555555u;
    return x;
}
void swizzleBlocks(unsigned char* dst, const unsigned char* src, std::uint32_t bw, std::uint32_t bh, std::uint32_t bytes) {
    const std::uint32_t tile = std::min(bw, bh);
    const std::uint32_t xMask = 0xAAAAAAAAu | ~(tile * tile - 1u), yMask = 0x55555555u | ~(tile * tile - 1u);
    std::uint32_t yT = 0;
    for (std::uint32_t y = 0; y < bh; ++y) {
        std::uint32_t xT = 0;
        const unsigned char* row = src + static_cast<std::size_t>(y) * bw * bytes;
        for (std::uint32_t x = 0; x < bw; ++x) {
            std::memcpy(dst + static_cast<std::size_t>(xT + yT) * bytes, row + static_cast<std::size_t>(x) * bytes, bytes);
            xT = (xT - xMask) & xMask;
        }
        yT = (yT - yMask) & yMask;
    }
    (void)part1By1;
}

struct DisplayData { void* addr; };
bool g_vsync = true;
void displayCallback(const void* data) {
    const auto* d = static_cast<const DisplayData*>(data);
    SceDisplayFrameBuf fb{};
    fb.size = sizeof fb;
    fb.base = d->addr;
    fb.pitch = kDisplayStride;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width = kDisplayW;
    fb.height = kDisplayH;
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (g_vsync) sceDisplayWaitVblankStart();
}
void* patcherAlloc(void*, SceSize n) { return std::malloc(n); }
void patcherFree(void*, void* p) { std::free(p); }

SceGxmBlendFactor gxmFactor(BlendFactor f) {
    switch (f) {
    case BlendFactor::Zero: return SCE_GXM_BLEND_FACTOR_ZERO;
    case BlendFactor::OneMinusSrcColor: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case BlendFactor::One: break;
    }
    return SCE_GXM_BLEND_FACTOR_ONE;
}

}  // namespace

class GxmRenderer : public Renderer {
public:
    GxmRenderer() { addGeometryListener(&GxmRenderer::geometryGone, this); }
    ~GxmRenderer() override {
        removeGeometryListener(&GxmRenderer::geometryGone, this);
        if (ready_) {
            sceGxmFinish(ctx_);
            sceGxmDisplayQueueFinish();
        }
        // the memory, the context: the process's end gives them back
    }
    bool init(int w, int h) override;
    void setTextures(std::span<const Texture> t) override;
    void begin(const View& v) override;
    void submit(const Draw& d) override;
    void end() override;
    const Surface& readback() override;
    RasterStats stats() const override { return st_; }
    // G6, THE BENCH: the GPU's time where it is waited for (`OMK_GLES_GPU_WAIT=1`,
    // GLES's instrument on the Vita, the same meaning), and the frame's split
    double gpuFrameMs() const override { return gpuMs_; }
    std::string benchNote() const override;
    const char* name() const override { return "gxm"; }
    bool setTextureFilter(int mode) override { filter_ = mode >= 1 ? 1 : 0; return true; }
    // G4: the TEXTURE PACK's replacements, BC1/BC3 with their mip chains
    bool takesPack() const override { return true; }
    // G5: the remaster's
    bool setWater(float strength) override { waterWant_ = strength > 0.0f ? strength : 0.0f; return true; }
    bool drawsWater() const override { return waterWant_ > 0.0f; }
    bool drawWaterScene(const View& v, const View& refl, std::span<const Draw> scene, std::span<const Draw> above,
                        std::span<const Draw> water, float strength, float planeY) override;
    bool setBloom(float strength) override { bloom_ = strength > 0.0f ? strength : 0.0f; return true; }
    bool setGrade(const float* rgb, int n) override;
    bool setBodyTint(bool on) override { tint_ = on && posedVp_; return tint_ || !on; }
    bool drawsBodyTint() const override { return tint_; }
    bool retexture(int filter, int aniso) override;
    unsigned takes() const override {
        return kTakesTextureFilter | kTakesBloom | kTakesGrade | kTakesMist | kTakesWater |
               (posedVp_ ? kTakesBodyTint : 0u);
    }
    // G3: the bodies posed and lit here, the depth tie settled once
    bool posesBodies() const override { return posedVp_ != nullptr; }
    int maxVertexLights() const override { return posedVp_ ? kVertexLights : 0; }
    bool bakeDepthTie(const Geometry* g, std::span<const Draw> order) override;

    bool presentWorld(int vy, int vh);
    bool presentSurface(const Surface& s);
    bool presentOverlay(const Surface& s, const unsigned char* mask, const float fade[4], int vy, int vh);
    void setVsync(bool on) { g_vsync = on; }
    void dialogFrame();
    std::string report();

private:
    // ---- the device
    bool ready_ = false;
    int w_ = 0, h_ = 0;
    SceGxmContext* ctx_ = nullptr;
    SceGxmShaderPatcher* patcher_ = nullptr;
    SceGxmRenderTarget* rt_ = nullptr;
    void* display_[kBuffers] = {};
    SceGxmColorSurface displaySurf_[kBuffers];
    SceGxmSyncObject* sync_[kBuffers] = {};
    unsigned back_ = 0, front_ = kBuffers - 1;
    volatile unsigned int* notify_ = nullptr;
    std::uint64_t frame_ = 0;            // presented frames
    Pool pools_[2];
    struct Garbage { std::uint64_t frame; Block b; };
    std::vector<Garbage> garbage_;
    bool allocBlock(Block& b, unsigned size, unsigned al, int pool) {
        const unsigned off = pools_[pool].alloc(size, al);
        if (off == ~0u) return false;
        b = {pool, off, size};
        return true;
    }
    unsigned char* ptr(const Block& b) const { return pools_[b.pool].base + b.off; }
    void freeLater(Block& b) {
        if (b.pool >= 0) garbage_.push_back({frame_, b});
        b = Block{};
    }
    void collect(std::uint64_t doneBefore) {
        std::size_t j = 0;
        for (const Garbage& g : garbage_) {
            if (g.frame < doneBefore) pools_[g.b.pool].free(g.b.off, g.b.size);
            else garbage_[j++] = g;
        }
        garbage_.resize(j);
    }
    // ---- the world's target: RGBA8, linear (top-left origin), its depth
    Block colourMem_, depthMem_;
    SceGxmColorSurface colourSurf_;
    SceGxmDepthStencilSurface depthSurf_;
    SceGxmTexture colourTex_;            // the same memory, read by the present
    bool inScene_ = false, worldDrawn_ = false;
    int picH_ = 0;
    // ---- programs
    struct Prog { SceGxmShaderPatcherId id = nullptr; const SceGxmProgram* p = nullptr; };
    bool registerCg(const std::string& src, bool fragment, const char* name, Prog& out);
    Prog posedVs_;
    SceGxmVertexProgram* posedVp_ = nullptr;
    const SceGxmProgramParameter *pMvp_ = nullptr, *pTexSize_ = nullptr, *pWave_ = nullptr, *pPose_ = nullptr,
                                 *pLight_ = nullptr, *pLightInfo_ = nullptr, *pLightTint_ = nullptr;
    Prog sceneVs_, quadVs_, presentFs_, copyFs_, clearFs_, overlayFs_;
    // the scene's fragment stages, built when first asked: CUTOUT 1, FOG 2,
    // GREY 4, BLOOM 8, MIST 16 (the remaster's two)
    static constexpr int kSceneVariants = 64;   // ...WATER 32: the surfaces' and the weather's
    Prog sceneFs_[kSceneVariants];
    bool sceneTried_[kSceneVariants] = {};
    const Prog* sceneStage(int variant);
    // the present's: DITHER 1, BLOOM 2, GRADE 4
    Prog presentVar_[8];
    SceGxmFragmentProgram* presentVarFp_[8] = {};
    bool presentTried_[8] = {};
    const SceGxmProgramParameter* uPost_[8] = {};
    SceGxmFragmentProgram* presentProgram(int key);
    // THE REMASTER (G5): the bloom, the grade, the body light, the mist
    float bloom_ = 0.0f;
    bool lightMapNow_ = false;           // a draw this frame bound a light map
    bool tint_ = false;
    float mist_[4] = {0.0f, 0.0f, 400.0f, 0.0f};
    bool mistOn_ = false;
    Block lutMem_;
    SceGxmTexture lutTex_;
    int lutN_ = 0;
    // the glow: two quarter-size RGBA8 images, a render target their size
    static constexpr int kGlowDiv = 4;
    int glowW_ = 0, glowH_ = 0;
    Block glowMem_[2];
    SceGxmColorSurface glowSurf_[2];
    SceGxmTexture glowTex_[2];
    SceGxmRenderTarget* glowRt_ = nullptr;
    Prog glowDownFs_, glowBlurFs_;
    SceGxmFragmentProgram* glowDownFp_ = nullptr;
    SceGxmFragmentProgram* glowBlurFp_ = nullptr;
    const SceGxmProgramParameter *uDownInv_ = nullptr, *uBlurInv_ = nullptr;
    SceGxmTexture colourLinear_;         // the world's picture read LINEAR (the glow's taps)
    bool glowReady_ = false;
    bool makeGlow();
    void glowPasses();
    const SceGxmProgramParameter *uEye_ = nullptr, *pEye_ = nullptr;
    // THE WATER, THE FLOORS, THE WET (G5, GLES's `drawWaterScene`): the
    // reflection's own target, the frame's weather, the WATER variant's state
    float waterWant_ = 0.0f, waterStrength_ = 0.0f, waterY_ = 0.0f;
    bool reflectingNow_ = false, waterNow_ = false, reflHalf_ = false, reflMade_ = false;
    Block reflMem_;
    SceGxmColorSurface reflSurf_;
    SceGxmTexture reflTex_;
    float rain_ = 0.0f, rippleClock_ = 0.0f;
    float dust_[4] = {}, dustColour_[4] = {}, veil_[4] = {}, veilColour_[4] = {};
    float streak_[8 * View::kMaxStreakLights] = {}, streakN_[4] = {};
    const SceGxmProgramParameter *wWaterA_[kSceneVariants] = {}, *wWaterB_[kSceneVariants] = {},
                                 *wReflA_[kSceneVariants] = {}, *wReflBox_[kSceneVariants] = {},
                                 *wDust_[kSceneVariants] = {}, *wDustColour_[kSceneVariants] = {},
                                 *wVeil_[kSceneVariants] = {}, *wVeilColour_[kSceneVariants] = {},
                                 *wStreakN_[kSceneVariants] = {}, *wStreak_[kSceneVariants] = {};
    float eye_[4] = {0, 0, 0, 0};
    SceGxmVertexProgram* sceneVp_ = nullptr;
    SceGxmVertexProgram* quadVp_ = nullptr;
    std::map<std::pair<int, int>, SceGxmFragmentProgram*> sceneFp_;   // (variant, blend)
    SceGxmFragmentProgram* presentFp_ = nullptr;
    SceGxmFragmentProgram* copyFp_ = nullptr;
    SceGxmFragmentProgram* clearFp_ = nullptr;
    SceGxmFragmentProgram* overlayFp_ = nullptr;   // blended (ONE, SRC_ALPHA)
    const SceGxmProgramParameter* uOverlayFade_ = nullptr;
    SceGxmFragmentProgram* sceneFragment(int variant, Blend blend, bool posed);
    const SceGxmProgramParameter *uMvp_ = nullptr, *uTexSize_ = nullptr, *uWave_ = nullptr;
    const SceGxmProgramParameter *uFog_[kSceneVariants] = {}, *uFogColour_[kSceneVariants] = {},
                                 *uMist_[kSceneVariants] = {};
    const SceGxmProgramParameter *uDst_ = nullptr, *uPic_ = nullptr, *uClearColour_ = nullptr;
    // ---- buffers
    Block seqIndex_, quad_;
    struct Vbo { Block b; std::uint64_t rev = ~0ull; std::size_t n = 0; };
    std::unordered_map<const Geometry*, Vbo> vbo_;
    std::vector<GpuVert> up_;
    // a posed body's REST buffer: static per revision, its meshes numbered
    // into slots (`meshOfSlot`)
    struct PoseVbo { Block b; std::uint64_t rev = ~0ull; std::size_t n = 0; std::vector<std::int32_t> meshOfSlot; };
    std::unordered_map<const Geometry*, PoseVbo> poseVbo_;
    std::unordered_map<const Geometry*, Geometry> cpuPosed_;   // a body past `kPoseSlots`, posed here
    std::uint64_t cpuPoseRev_ = 0;
    std::unordered_map<const Geometry*, std::vector<std::uint32_t>> baked_;   // the tie's losers, settled once
    std::vector<float> poseUni_;
    PoseVbo* uploadPosed(const Geometry* g);
    Draw cpuPose(const Draw& d);
    bool vertexBuffer(const Geometry* g, Vbo*& out);
    void dropVbo(const Geometry* g) {
        if (auto it = vbo_.find(g); it != vbo_.end()) {
            freeLater(it->second.b);
            vbo_.erase(it);
        }
    }
    static void geometryGone(void* self, const Geometry* g) {
        auto* r = static_cast<GxmRenderer*>(self);
        r->dropVbo(g);
        if (auto it = r->poseVbo_.find(g); it != r->poseVbo_.end()) {
            r->freeLater(it->second.b);
            r->poseVbo_.erase(it);
        }
        if (auto it = r->cpuPosed_.find(g); it != r->cpuPosed_.end()) {
            r->dropVbo(&it->second);
            r->cpuPosed_.erase(it);
        }
        r->baked_.erase(g);
    }
    // ---- textures (`Texture` -> RGBA8, keyed as GLES keys them)
    struct Tex { SceGxmTexture t; SceGxmTexture em; float w = 1, h = 1; bool ok = false, hasEm = false; };
    struct Uploaded { Block b, emb; Tex t; PixelBuffer keep; bool used = false; };
    std::map<std::tuple<const std::uint8_t*, const std::uint8_t*, int, int>, Uploaded> uploaded_;
    std::vector<Tex> tex_;
    Tex white_, offset_, black_;
    Block whiteMem_, offsetMem_;
    int filter_ = 1;
    bool makeTexture(Block& mem, Tex& out, int w, int h, const unsigned char* rgba, bool repeat, bool linear);
    bool makeBlocks(Block& mem, Tex& out, const PackBlocks& z, bool repeat);
    int packMipLevels_ = 0;   // the most levels a pack texture keeps (`OMK_GXM_PACK_MIPS`)
    // ---- the surface a CPU-composed frame is shown from, a slot a frame in flight
    Block surfMem_[kBuffers];
    int surfW_ = 0, surfH_ = 0;
    // ...and the overlay's two planes, a pair a frame in flight
    Block ovPic_[kBuffers], ovMask_[kBuffers];
    int ovW_ = 0, ovH_ = 0;
    long overlays_ = 0;
    bool overlayRefusedTold_ = false;
    void worldQuad(int vy, int vh);
    // ---- the frame
    View view_;
    float mvp_[16] = {};                 // four rows
    float wave_[32] = {};
    bool fog_ = false;
    float fogStart_ = 0, fogEnd_ = 0, fogColour_[4] = {0, 0, 0, 1};
    bool dither_ = true;
    RasterStats st_;
    Surface fb_;
    std::vector<unsigned char> rgba_;
    long draws_ = 0, frames_ = 0;
    // G6's counters, since the last `benchNote` (the bench's step)
    double gpuMs_ = -1.0;
    bool gpuWait_ = false;
    mutable double noteWaitMs_ = 0.0, noteSubmitMs_ = 0.0, noteGpuMs_ = 0.0;
    mutable long noteFrames_ = 0, noteDraws_ = 0, noteUploadBytes_ = 0, noteGpuFrames_ = 0;
    static double nowMs() { return static_cast<double>(sceKernelGetProcessTimeWide()) / 1000.0; }
    // the frame's last scene's notification, and the display buffer's scene
    void beginWorldScene();
    void endScene(const SceGxmNotification* n);
    void presentQuad(SceGxmFragmentProgram* fp, const SceGxmTexture& pic, int picW, int picH, int texW, int texH,
                     const float dst[4], bool dither, int postKey = -1);
    void finishFrame(bool dialog = false);
    void clearQuad(const float rgba[4]);
};

bool GxmRenderer::registerCg(const std::string& src, bool fragment, const char* name, Prog& out) {
    const std::vector<unsigned char> bytes = compileCg(src, fragment, name);
    if (bytes.empty()) return false;
    // the patcher keeps the program's bytes: a copy that lives as long as it
    auto* keep = static_cast<unsigned char*>(std::malloc(bytes.size()));
    std::memcpy(keep, bytes.data(), bytes.size());
    if (sceGxmProgramCheck(reinterpret_cast<const SceGxmProgram*>(keep)) < 0 ||
        sceGxmShaderPatcherRegisterProgram(patcher_, reinterpret_cast<const SceGxmProgram*>(keep), &out.id) < 0) {
        std::fprintf(stderr, "gxm: %s refused by libgxm\n", name);
        std::free(keep);
        return false;
    }
    out.p = sceGxmShaderPatcherGetProgramFromId(out.id);
    return true;
}

bool GxmRenderer::init(int w, int h) {
    w_ = std::min(w, kDisplayW);
    h_ = std::min(h, kDisplayH);
    if (w != kDisplayW || h != kDisplayH)
        std::printf("gxm: a frame of %dx%d on the 960x544 screen - placed top-left\n", w, h);
    // THE SHADER COMPILER FIRST: its `module_start` takes main memory of its
    // own, refused (0x80024302) once the pools below have it
    compilerReady();
    // the library, its context and its rings
    SceGxmInitializeParams ip{};
    ip.displayQueueMaxPendingCount = kBuffers - 1;
    ip.displayQueueCallback = displayCallback;
    ip.displayQueueCallbackDataSize = sizeof(DisplayData);
    ip.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    if (const int e = sceGxmInitialize(&ip); e < 0) {
        std::printf("gxm: sceGxmInitialize failed: 0x%08x\n", static_cast<unsigned>(e));
        return false;
    }
    SceUID uid;
    void* vdm = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE,
                         SCE_GXM_MEMORY_ATTRIB_READ, &uid);
    void* vtx = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4u << 20, SCE_GXM_MEMORY_ATTRIB_READ, &uid);
    void* frg = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 1u << 20, SCE_GXM_MEMORY_ATTRIB_READ, &uid);
    void* usse = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, 0, &uid);
    unsigned usseOff = 0;
    if (!vdm || !vtx || !frg || !usse ||
        sceGxmMapFragmentUsseMemory(usse, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, &usseOff) < 0)
        return false;
    SceGxmContextParams cp{};
    cp.hostMem = std::malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    cp.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    cp.vdmRingBufferMem = vdm;
    cp.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
    cp.vertexRingBufferMem = vtx;
    cp.vertexRingBufferMemSize = 4u << 20;
    cp.fragmentRingBufferMem = frg;
    cp.fragmentRingBufferMemSize = 1u << 20;
    cp.fragmentUsseRingBufferMem = usse;
    cp.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
    cp.fragmentUsseRingBufferOffset = usseOff;
    if (sceGxmCreateContext(&cp, &ctx_) < 0) { std::printf("gxm: no context\n"); return false; }
    // the shader patcher
    {
        constexpr unsigned kBuf = 1u << 20, kUsse = 1u << 20;
        void* buf = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, kBuf, SCE_GXM_MEMORY_ATTRIB_READ, &uid);
        void* vu = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, kUsse, 0, &uid);
        void* fu = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, kUsse, 0, &uid);
        unsigned vo = 0, fo = 0;
        if (!buf || !vu || !fu || sceGxmMapVertexUsseMemory(vu, kUsse, &vo) < 0 ||
            sceGxmMapFragmentUsseMemory(fu, kUsse, &fo) < 0)
            return false;
        SceGxmShaderPatcherParams pp{};
        pp.hostAllocCallback = patcherAlloc;
        pp.hostFreeCallback = patcherFree;
        pp.bufferMem = buf;
        pp.bufferMemSize = kBuf;
        pp.vertexUsseMem = vu;
        pp.vertexUsseMemSize = kUsse;
        pp.vertexUsseOffset = vo;
        pp.fragmentUsseMem = fu;
        pp.fragmentUsseMemSize = kUsse;
        pp.fragmentUsseOffset = fo;
        if (sceGxmShaderPatcherCreate(&pp, &patcher_) < 0) { std::printf("gxm: no shader patcher\n"); return false; }
    }
    // the render target, the display buffers and their sync objects
    SceGxmRenderTargetParams rp{};
    rp.width = static_cast<std::uint16_t>(kDisplayW);
    rp.height = static_cast<std::uint16_t>(kDisplayH);
    rp.scenesPerFrame = 4;
    rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    rp.driverMemBlock = -1;
    if (sceGxmCreateRenderTarget(&rp, &rt_) < 0) { std::printf("gxm: no render target\n"); return false; }
    for (int i = 0; i < kBuffers; ++i) {
        display_[i] = memBlock(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, kDisplayStride * kDisplayH * 4,
                               SCE_GXM_MEMORY_ATTRIB_RW, &uid);
        if (!display_[i] || sceGxmSyncObjectCreate(&sync_[i]) < 0) return false;
        std::memset(display_[i], 0, kDisplayStride * kDisplayH * 4);
        sceGxmColorSurfaceInit(&displaySurf_[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                               SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, kDisplayW,
                               kDisplayH, kDisplayStride, display_[i]);
    }
    // THE POOLS LAST, the main one LEAVING ROOM: the largest the system grants,
    // given back and taken again `kMainHeadroom` smaller - what the render
    // target, the system's modules (the keyboard's) and the films ask later
    // (Vita3K's bench run: the render target refused once the pool had all)
    {
        unsigned got = 0;
        SceUID probe = -1;
        for (unsigned n = kMainPoolMost; n >= kMainPoolLeast && !got; n -= 4u << 20) {
            probe = sceKernelAllocMemBlock("omk_gxm_probe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, n, nullptr);
            if (probe >= 0) got = n;
        }
        if (probe >= 0) sceKernelFreeMemBlock(probe);
        const unsigned want = got > kMainPoolLeast + kMainHeadroom ? got - kMainHeadroom : kMainPoolLeast;
        if (!got || !pools_[kMain].init(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, want) ||
            !pools_[kCdram].init(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, kCdramPool)) {
            std::printf("gxm: the GPU's memory refused\n");
            return false;
        }
    }
    notify_ = sceGxmGetNotificationRegion();
    for (int i = 0; i < kBuffers; ++i) notify_[i] = 0;
    // the world's target: its colour (linear, the present reads it as a
    // texture) and its depth (tiled; cleared by its background, never stored)
    if (!allocBlock(colourMem_, kDisplayStride * kDisplayH * 4, 4096, kCdram)) return false;
    sceGxmColorSurfaceInit(&colourSurf_, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                           SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, kDisplayW, kDisplayH,
                           kDisplayStride, ptr(colourMem_));
    sceGxmTextureInitLinear(&colourTex_, ptr(colourMem_), SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, kDisplayW, kDisplayH, 0);
    sceGxmTextureSetMinFilter(&colourTex_, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&colourTex_, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&colourTex_, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&colourTex_, SCE_GXM_TEXTURE_ADDR_CLAMP);
    {
        const unsigned dw = static_cast<unsigned>(align(kDisplayW, SCE_GXM_TILE_SIZEX)),
                       dh = static_cast<unsigned>(align(kDisplayH, SCE_GXM_TILE_SIZEY));
        if (!allocBlock(depthMem_, dw * dh * 4, SCE_GXM_DEPTHSTENCIL_SURFACE_ALIGNMENT, kCdram)) return false;
        sceGxmDepthStencilSurfaceInit(&depthSurf_, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                      SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, dw, ptr(depthMem_), nullptr);
        sceGxmDepthStencilSurfaceSetBackgroundDepth(&depthSurf_, 1.0f);
        sceGxmDepthStencilSurfaceSetForceLoadMode(&depthSurf_, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
        sceGxmDepthStencilSurfaceSetForceStoreMode(&depthSurf_, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
    }
    // the sequence a draw's corners index (32-bit), and the unit quad
    if (!allocBlock(seqIndex_, kMaxIndex * 4, 256, kMain) || !allocBlock(quad_, 64, 16, kMain)) return false;
    auto* seq = reinterpret_cast<std::uint32_t*>(ptr(seqIndex_));
    for (unsigned i = 0; i < kMaxIndex; ++i) seq[i] = i;
    {
        const float q[8] = {0, 0, 1, 0, 0, 1, 1, 1};
        std::memcpy(ptr(quad_), q, sizeof q);
    }
    // the programs
    for (int i = 0; i < 32; ++i) wave_[i] = static_cast<float>(kShimmerWave[i]) / 255.0f;
    if (!registerCg(gxmsh::kSceneVert, false, "the scene's vertex stage", sceneVs_) ||
        !registerCg(gxmsh::kQuadVert, false, "the quad's vertex stage", quadVs_) ||
        !registerCg(gxmsh::kCopyFrag, true, "the copy", copyFs_) ||
        !registerCg(gxmsh::kClearFrag, true, "the clear", clearFs_) ||
        !registerCg(gxmsh::kOverlayFrag, true, "the overlay", overlayFs_))
        return false;
    // the scene's plain stages now (the rest when first asked), the present's
    for (const int v : {0, 1, 2, 3})
        if (!sceneStage(v)) return false;
    if (!presentProgram(1) || !presentProgram(0)) return false;
    // THE POSING PROGRAM (G3): a body that cannot have it is posed on the CPU
    if (registerCg(gxmsh::kPosedVert, false, "the posing program", posedVs_)) {
        const char* names[6] = {"aPos", "aUV", "aCol", "aPhase", "aSlot", "aNormal"};
        const std::uint16_t offs[6] = {0, 12, 20, 32, 36, 40};
        const std::uint8_t comps[6] = {3, 2, 3, 1, 1, 3};
        SceGxmVertexAttribute a[6];
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            const SceGxmProgramParameter* p = sceGxmProgramFindParameterByName(posedVs_.p, names[i]);
            if (!p) { std::printf("gxm: the posing program has no %s\n", names[i]); ok = false; break; }
            a[i].streamIndex = 0;
            a[i].offset = offs[i];
            a[i].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
            a[i].componentCount = comps[i];
            a[i].regIndex = static_cast<std::uint16_t>(sceGxmProgramParameterGetResourceIndex(p));
        }
        SceGxmVertexStream st;
        st.stride = sizeof(GpuPoseVert);
        st.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
        if (ok && sceGxmShaderPatcherCreateVertexProgram(patcher_, posedVs_.id, a, 6, &st, 1, &posedVp_) < 0)
            posedVp_ = nullptr;
        const auto find = [&](const char* n) { return sceGxmProgramFindParameterByName(posedVs_.p, n); };
        pMvp_ = find("uMvp");
        pTexSize_ = find("uTexSize");
        pWave_ = find("uWave");
        pPose_ = find("uPose");
        pLight_ = find("uLight");
        pLightInfo_ = find("uLightInfo");
        pLightTint_ = find("uLightTint");
        pEye_ = find("uEye");
        if (!pPose_ || !pLightInfo_) posedVp_ = nullptr;
    }
    std::printf("gxm: the bodies posed %s\n", posedVp_ ? "HERE, on the GPU (G3)" : "on the CPU - no posing program");
    uMvp_ = sceGxmProgramFindParameterByName(sceneVs_.p, "uMvp");
    uEye_ = sceGxmProgramFindParameterByName(sceneVs_.p, "uEye");
    uTexSize_ = sceGxmProgramFindParameterByName(sceneVs_.p, "uTexSize");
    uWave_ = sceGxmProgramFindParameterByName(sceneVs_.p, "uWave");
    uDst_ = sceGxmProgramFindParameterByName(quadVs_.p, "uDst");
    uPic_ = sceGxmProgramFindParameterByName(quadVs_.p, "uPic");
    uClearColour_ = sceGxmProgramFindParameterByName(clearFs_.p, "uColour");
    uOverlayFade_ = sceGxmProgramFindParameterByName(overlayFs_.p, "uFade");
    {
        // the scene's vertex: GLES's 36 bytes, a 32-bit index
        const char* names[4] = {"aPos", "aUV", "aCol", "aPhase"};
        const std::uint16_t offs[4] = {0, 12, 20, 32};
        const std::uint8_t comps[4] = {3, 2, 3, 1};
        SceGxmVertexAttribute a[4];
        for (int i = 0; i < 4; ++i) {
            const SceGxmProgramParameter* p = sceGxmProgramFindParameterByName(sceneVs_.p, names[i]);
            if (!p) { std::printf("gxm: the scene's vertex stage has no %s\n", names[i]); return false; }
            a[i].streamIndex = 0;
            a[i].offset = offs[i];
            a[i].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
            a[i].componentCount = comps[i];
            a[i].regIndex = static_cast<std::uint16_t>(sceGxmProgramParameterGetResourceIndex(p));
        }
        SceGxmVertexStream s;
        s.stride = sizeof(GpuVert);
        s.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
        if (sceGxmShaderPatcherCreateVertexProgram(patcher_, sceneVs_.id, a, 4, &s, 1, &sceneVp_) < 0) return false;
        SceGxmVertexAttribute q;
        q.streamIndex = 0;
        q.offset = 0;
        q.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        q.componentCount = 2;
        q.regIndex = static_cast<std::uint16_t>(
            sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(quadVs_.p, "aPos")));
        SceGxmVertexStream qs;
        qs.stride = 8;
        qs.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
        if (sceGxmShaderPatcherCreateVertexProgram(patcher_, quadVs_.id, &q, 1, &qs, 1, &quadVp_) < 0) return false;
        SceGxmBlendInfo none{};
        none.colorMask = SCE_GXM_COLOR_MASK_ALL;
        none.colorFunc = none.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
        none.colorSrc = none.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
        none.colorDst = none.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
        for (auto [fs, fp] : {std::pair{&copyFs_, &copyFp_}, {&clearFs_, &clearFp_}})
            if (sceGxmShaderPatcherCreateFragmentProgram(patcher_, fs->id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                         SCE_GXM_MULTISAMPLE_NONE, &none, quadVs_.p, fp) < 0)
                return false;
        SceGxmBlendInfo ov{};
        ov.colorMask = SCE_GXM_COLOR_MASK_ALL;
        ov.colorFunc = ov.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        ov.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
        ov.colorDst = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        ov.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
        ov.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
        if (sceGxmShaderPatcherCreateFragmentProgram(patcher_, overlayFs_.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                     SCE_GXM_MULTISAMPLE_NONE, &ov, quadVs_.p, &overlayFp_) < 0)
            return false;
    }
    // the white texel a material with no texture binds, and the dither's offsets
    // (`quantise888Dither`'s two a cell: red and blue by 8 over 16, green by 4)
    {
        const unsigned char white[4] = {255, 255, 255, 255};
        if (!makeTexture(whiteMem_, white_, 1, 1, white, true, false)) return false;
        unsigned char px[16 * 4];
        for (int i = 0; i < 16; ++i) {
            const int t = static_cast<int>(kBayer4[i]) - 8;
            px[4 * i] = px[4 * i + 2] = static_cast<unsigned char>(t * 8 / 16 + kOffsetBias);
            px[4 * i + 1] = static_cast<unsigned char>(t * 4 / 16 + kOffsetBias);
            px[4 * i + 3] = 255;
        }
        if (!makeTexture(offsetMem_, offset_, 4, 4, px, true, false)) return false;
        const unsigned char nolight[4] = {0, 0, 0, 255};
        Block bm;
        if (!makeTexture(bm, black_, 1, 1, nolight, true, false)) return false;
    }
    // THE PACK's block formats: the SGX samples BC1 / BC3 (UBC1 / UBC3), so the
    // Vita's pack (`omktexpack.py vita`) is read, not decoded; its mip chain
    // kept whole unless `OMK_GXM_PACK_MIPS=N` says how many levels (1: none)
    texturePack().setCodecs(kCodecBc);
    packMipLevels_ = std::max(1, static_cast<int>(envInt("OMK_GXM_PACK_MIPS", 16)));
    gpuWait_ = envOn("OMK_GLES_GPU_WAIT");
    if (gpuWait_) std::printf("gxm: the GPU waited for each frame (OMK_GLES_GPU_WAIT) - its time measured, the frames serialised\n");
    ready_ = true;
    std::printf("gxm: ready - %dx%d, CDRAM pool %u MB, main pool %u MB, %d buffers\n", w_, h_, kCdramPool >> 20,
                pools_[kMain].size >> 20, kBuffers);
    return true;
}

// A TEXTURE in the CDRAM pool: RGBA8 rows to 8 texels (libgxm's linear stride)
bool GxmRenderer::makeTexture(Block& mem, Tex& out, int w, int h, const unsigned char* rgba, bool repeat,
                              bool linear) {
    const int stride = static_cast<int>(align(static_cast<std::size_t>(w), 8));
    if (!allocBlock(mem, static_cast<unsigned>(stride * h * 4), 256, kCdram) &&
        !allocBlock(mem, static_cast<unsigned>(stride * h * 4), 256, kMain)) {
        std::printf("gxm: no room for a %dx%d texture\n", w, h);
        return false;
    }
    unsigned char* d = ptr(mem);
    for (int y = 0; y < h; ++y) std::memcpy(d + static_cast<std::size_t>(y) * stride * 4, rgba + static_cast<std::size_t>(y) * w * 4, static_cast<std::size_t>(w) * 4);
    sceGxmTextureInitLinear(&out.t, d, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, static_cast<unsigned>(w),
                            static_cast<unsigned>(h), 0);
    const SceGxmTextureFilter f = linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
    sceGxmTextureSetMinFilter(&out.t, f);
    sceGxmTextureSetMagFilter(&out.t, f);
    const SceGxmTextureAddrMode a = repeat ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP;
    sceGxmTextureSetUAddrMode(&out.t, a);
    sceGxmTextureSetVAddrMode(&out.t, a);
    out.w = static_cast<float>(w);
    out.h = static_cast<float>(h);
    out.ok = true;
    return true;
}

// A PACK TEXTURE's blocks (BC1 / BC3), swizzled level by level into one
// chain: false for a format, a size or a chain this does not take (the
// texture then comes as shipped)
bool GxmRenderer::makeBlocks(Block& mem, Tex& out, const PackBlocks& z, bool repeat) {
    SceGxmTextureFormat fmt;
    std::uint32_t bb;
    if (z.vkFormat == kVkBc1RgbaUnorm) { fmt = SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR; bb = 8; }
    else if (z.vkFormat == kVkBc3Unorm) { fmt = SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR; bb = 16; }
    else if (z.vkFormat == kVkBc4Unorm) { fmt = SCE_GXM_TEXTURE_FORMAT_UBC4_RRRR; bb = 8; }   // a light map
    else return false;
    const auto pot = [](int v) { return v >= 4 && !(v & (v - 1)); };
    if (z.levels.empty() || !pot(z.w) || !pot(z.h) || z.w > 4096 || z.h > 4096) return false;
    const int levels = std::max(1, std::min(static_cast<int>(z.levels.size()), packMipLevels_));
    std::size_t total = 0;
    for (int l = 0; l < levels; ++l) {
        const std::uint32_t bw = (std::max(1, z.w >> l) + 3) / 4, bh = (std::max(1, z.h >> l) + 3) / 4;
        if (z.levels[static_cast<std::size_t>(l)].second < static_cast<std::size_t>(bw) * bh * bb ||
            z.levels[static_cast<std::size_t>(l)].first + z.levels[static_cast<std::size_t>(l)].second > z.bytes.size())
            return false;
        total += static_cast<std::size_t>(bw) * bh * bb;
    }
    if (!allocBlock(mem, static_cast<unsigned>(total), 256, kCdram) &&
        !allocBlock(mem, static_cast<unsigned>(total), 256, kMain))
        return false;
    unsigned char* d = ptr(mem);
    for (int l = 0; l < levels; ++l) {
        const std::uint32_t bw = (std::max(1, z.w >> l) + 3) / 4, bh = (std::max(1, z.h >> l) + 3) / 4;
        swizzleBlocks(d, z.bytes.data() + z.levels[static_cast<std::size_t>(l)].first, bw, bh, bb);
        d += static_cast<std::size_t>(bw) * bh * bb;
    }
    sceGxmTextureInitSwizzled(&out.t, ptr(mem), fmt, static_cast<unsigned>(z.w), static_cast<unsigned>(z.h),
                              static_cast<unsigned>(levels > 1 ? levels : 0));
    const SceGxmTextureFilter f = filter_ ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
    sceGxmTextureSetMinFilter(&out.t, f);
    sceGxmTextureSetMagFilter(&out.t, f);
    sceGxmTextureSetMipFilter(&out.t, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);   // the nearest level, bilinear in it
    const SceGxmTextureAddrMode a = repeat ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP;
    sceGxmTextureSetUAddrMode(&out.t, a);
    sceGxmTextureSetVAddrMode(&out.t, a);
    out.ok = true;
    return true;
}

bool GxmRenderer::retexture(int filter, int) {
    filter_ = filter >= 1 ? 1 : 0;
    for (auto& [k, u] : uploaded_) { freeLater(u.b); freeLater(u.emb); }
    uploaded_.clear();
    return true;
}

void GxmRenderer::setTextures(std::span<const Texture> t) {
    for (auto& [k, u] : uploaded_) u.used = false;
    tex_.assign(t.size(), Tex{});
    std::vector<unsigned char> px;
    int fresh = 0, kept = 0, dropped = 0, packed = 0;
    // THE TEXTURE PACK (G4), when one is open and shown: what this pool
    // brings that the GPU does not hold, decoded together on the thread pool
    const bool packOn = texturePack().shown();
    std::vector<PackImage> reps;
    if (packOn) {
        std::vector<const Texture*> toDecode(t.size(), nullptr);
        for (std::size_t i = 0; i < t.size(); ++i)
            if (t[i].hasPixels() && !uploaded_.count(std::make_tuple(t[i].idx.data(), t[i].pal.data(), t[i].width, t[i].height)))
                toDecode[i] = &t[i];
        reps = texturePack().replacements(toDecode, true, false);
    }
    for (std::size_t i = 0; i < t.size(); ++i) {
        const Texture& s = t[i];
        if (!s.hasPixels()) continue;
        const auto key = std::make_tuple(s.idx.data(), s.pal.data(), s.width, s.height);
        if (auto hit = uploaded_.find(key); hit != uploaded_.end()) {
            hit->second.used = true;
            tex_[i] = hit->second.t;
            ++kept;
            continue;
        }
        const bool pot = !(s.width & (s.width - 1)) && !(s.height & (s.height - 1));
        Uploaded u;
        u.keep = s.idx;
        u.used = true;
        PackImage* rep = packOn && i < reps.size() && reps[i].ok ? &reps[i] : nullptr;
        bool made = false;
        if (rep && !rep->colourZ.empty()) made = makeBlocks(u.b, u.t, rep->colourZ, pot);
        else if (rep && !rep->rgba.empty()) made = makeTexture(u.b, u.t, rep->w, rep->h, rep->rgba.data(), pot, filter_ != 0);
        if (made) {
            ++packed;
        } else {
            px.resize(static_cast<std::size_t>(s.width) * s.height * 4);
            s.toRgbaKeyed(px.data());   // alpha the colour key, as every backend uploads it
            if (!makeTexture(u.b, u.t, s.width, s.height, px.data(), pot, filter_ != 0)) continue;
        }
        // ...and its LIGHT MAP (the bloom's, G5): the pack's BC4, or its bytes
        if (rep && !rep->emissiveZ.empty()) {
            Tex e;
            if (makeBlocks(u.emb, e, rep->emissiveZ, pot)) { u.t.em = e.t; u.t.hasEm = true; }
        } else if (rep && !rep->emissive.empty() && rep->ew > 0 && rep->eh > 0) {
            std::vector<unsigned char> l(static_cast<std::size_t>(rep->ew) * rep->eh * 4);
            for (std::size_t k = 0; k < l.size() / 4; ++k) {
                l[4 * k] = l[4 * k + 1] = l[4 * k + 2] = rep->emissive[k];
                l[4 * k + 3] = 255;
            }
            Tex e;
            if (makeTexture(u.emb, e, rep->ew, rep->eh, l.data(), pot, true)) { u.t.em = e.t; u.t.hasEm = true; }
        }
        // the UVs are in the ORIGINAL's texels: its size divides them
        u.t.w = static_cast<float>(s.width);
        u.t.h = static_cast<float>(s.height);
        tex_[i] = u.t;
        uploaded_[key] = u;
        ++fresh;
    }
    for (auto it = uploaded_.begin(); it != uploaded_.end();) {
        if (it->second.used) { ++it; continue; }
        freeLater(it->second.b);
        freeLater(it->second.emb);
        it = uploaded_.erase(it);
        ++dropped;
    }
    std::printf("gxm: texture pool of %zu - %d kept on the GPU, %d uploaded (%d from the pack), %d dropped\n",
                t.size(), kept, fresh, packed, dropped);
}

SceGxmFragmentProgram* GxmRenderer::sceneFragment(int variant, Blend blend, bool posed) {
    const auto key = std::make_pair(variant | (posed ? 64 : 0), static_cast<int>(blend));
    if (auto it = sceneFp_.find(key); it != sceneFp_.end()) return it->second;
    const BlendRule r = blendRule(blend);
    SceGxmBlendInfo b{};
    b.colorMask = SCE_GXM_COLOR_MASK_ALL;
    if (r.blend) {
        b.colorFunc = b.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        b.colorSrc = b.alphaSrc = gxmFactor(r.src);
        b.colorDst = b.alphaDst = gxmFactor(r.dst);
    } else {
        b.colorFunc = b.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
        b.colorSrc = b.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
        b.colorDst = b.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    }
    SceGxmFragmentProgram* fp = nullptr;
    if (!sceneStage(variant)) { sceneFp_[key] = nullptr; return nullptr; }
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher_, sceneFs_[variant].id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                 SCE_GXM_MULTISAMPLE_NONE, &b, posed ? posedVs_.p : sceneVs_.p, &fp) < 0)
        fp = nullptr;
    sceneFp_[key] = fp;
    return fp;
}

// a scene fragment stage, built the first time it is asked (its `.gxp`
// cached from then on): null where it would not build
const GxmRenderer::Prog* GxmRenderer::sceneStage(int v) {
    if (v < 0 || v >= kSceneVariants) return nullptr;
    if (sceneFs_[v].p) return &sceneFs_[v];
    if (sceneTried_[v]) return nullptr;
    sceneTried_[v] = true;
    std::string defs;
    if (v & 1) defs += "#define CUTOUT 1\n";
    if (v & 2) defs += "#define FOG 1\n";
    if (v & 4) defs += "#define GREY 1\n";
    if (v & 8) defs += "#define BLOOM 1\n";
    if (v & 16) defs += "#define MIST 1\n";
    if (v & 32) defs += "#define WATER 1\n";
    std::string src = defs + gxmsh::kSceneFrag;
    if (v & 32) {
        const auto at = src.find("WATER_GLSL");
        if (at != std::string::npos) src.replace(at, 10, gxmsh::kWaterCg);
    }
    char name[48];
    std::snprintf(name, sizeof name, "the scene's fragment stage %d", v);
    if (!registerCg(src, true, name, sceneFs_[v])) return nullptr;
    if (v & 32) {
        const auto find = [&](const char* n) { return sceGxmProgramFindParameterByName(sceneFs_[v].p, n); };
        wWaterA_[v] = find("uWaterA");
        wWaterB_[v] = find("uWaterB");
        wReflA_[v] = find("uReflA");
        wReflBox_[v] = find("uReflBox");
        wDust_[v] = find("uDust");
        wDustColour_[v] = find("uDustColour");
        wVeil_[v] = find("uVeil");
        wVeilColour_[v] = find("uVeilColour");
        wStreakN_[v] = find("uStreakN");
        wStreak_[v] = find("uStreak");
    }
    uFog_[v] = sceGxmProgramFindParameterByName(sceneFs_[v].p, "uFog");
    uFogColour_[v] = sceGxmProgramFindParameterByName(sceneFs_[v].p, "uFogColour");
    uMist_[v] = sceGxmProgramFindParameterByName(sceneFs_[v].p, "uMist");
    return &sceneFs_[v];
}

// the present's program for `key` (DITHER 1, BLOOM 2, GRADE 4), built once
SceGxmFragmentProgram* GxmRenderer::presentProgram(int key) {
    if (presentVarFp_[key] || presentTried_[key]) return presentVarFp_[key];
    presentTried_[key] = true;
    std::string defs;
    if (key & 1) defs += "#define DITHER 1\n";
    if (key & 2) defs += "#define BLOOM 1\n";
    if (key & 4) defs += "#define GRADE 1\n";
    char name[40];
    std::snprintf(name, sizeof name, "the present %d", key);
    if (!registerCg(defs + gxmsh::kPresentFrag, true, name, presentVar_[key])) return nullptr;
    uPost_[key] = sceGxmProgramFindParameterByName(presentVar_[key].p, "uPost");
    SceGxmBlendInfo none{};
    none.colorMask = SCE_GXM_COLOR_MASK_ALL;
    none.colorFunc = none.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
    none.colorSrc = none.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
    none.colorDst = none.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher_, presentVar_[key].id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                 SCE_GXM_MULTISAMPLE_NONE, &none, quadVs_.p, &presentVarFp_[key]) < 0)
        presentVarFp_[key] = nullptr;
    return presentVarFp_[key];
}

// THE CITY GRADE (`setGrade`): the N*N x N strip (`lutStrip`, GLES's), LINEAR
bool GxmRenderer::setGrade(const float* rgb, int n) {
    if (!rgb || n < 2) { lutN_ = 0; return true; }
    std::vector<unsigned char> strip;
    lutStrip(rgb, n, strip);
    freeLater(lutMem_);
    lutN_ = 0;
    Tex t;
    if (!makeTexture(lutMem_, t, n * n, n, strip.data(), false, true)) return false;
    lutTex_ = t.t;
    lutN_ = n;
    return true;
}

// THE GLOW's images and their render target, made when the bloom first draws
bool GxmRenderer::makeGlow() {
    if (glowReady_) return true;
    glowW_ = std::max(8, kDisplayW / kGlowDiv);
    glowH_ = std::max(8, kDisplayH / kGlowDiv);
    const int stride = static_cast<int>(align(static_cast<std::size_t>(glowW_), 8));
    SceGxmRenderTargetParams rp{};
    rp.width = static_cast<std::uint16_t>(glowW_);
    rp.height = static_cast<std::uint16_t>(glowH_);
    rp.scenesPerFrame = 4;
    rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    rp.driverMemBlock = -1;
    if (sceGxmCreateRenderTarget(&rp, &glowRt_) < 0) { glowRt_ = nullptr; return false; }
    for (int k = 0; k < 2; ++k) {
        if (!allocBlock(glowMem_[k], static_cast<unsigned>(stride * glowH_ * 4), 4096, kCdram)) return false;
        sceGxmColorSurfaceInit(&glowSurf_[k], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                               SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                               static_cast<unsigned>(glowW_), static_cast<unsigned>(glowH_),
                               static_cast<unsigned>(stride), ptr(glowMem_[k]));
        sceGxmTextureInitLinear(&glowTex_[k], ptr(glowMem_[k]), SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                static_cast<unsigned>(glowW_), static_cast<unsigned>(glowH_), 0);
        sceGxmTextureSetMinFilter(&glowTex_[k], SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMagFilter(&glowTex_[k], SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&glowTex_[k], SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&glowTex_[k], SCE_GXM_TEXTURE_ADDR_CLAMP);
    }
    colourLinear_ = colourTex_;
    sceGxmTextureSetMinFilter(&colourLinear_, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&colourLinear_, SCE_GXM_TEXTURE_FILTER_LINEAR);
    if (!registerCg(gxmsh::kGlowDownFrag, true, "the glow's down pass", glowDownFs_) ||
        !registerCg(gxmsh::kGlowBlurFrag, true, "the glow's blur", glowBlurFs_))
        return false;
    uDownInv_ = sceGxmProgramFindParameterByName(glowDownFs_.p, "uSrcInv");
    uBlurInv_ = sceGxmProgramFindParameterByName(glowBlurFs_.p, "uSrcInv");
    SceGxmBlendInfo none{};
    none.colorMask = SCE_GXM_COLOR_MASK_ALL;
    none.colorFunc = none.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
    none.colorSrc = none.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
    none.colorDst = none.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    for (auto [fs, fp] : {std::pair{&glowDownFs_, &glowDownFp_}, {&glowBlurFs_, &glowBlurFp_}})
        if (sceGxmShaderPatcherCreateFragmentProgram(patcher_, fs->id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                     SCE_GXM_MULTISAMPLE_NONE, &none, quadVs_.p, fp) < 0)
            return false;
    glowReady_ = true;
    std::printf("gxm: the bloom's glow - %dx%d, two images\n", glowW_, glowH_);
    return true;
}

// THE GLOW (GLES's `runPost`, modes 0 and 1): the light DOWN to a quarter into
// glow A, BLURRED across into B, then down into A - three scenes before the
// present's, each waiting on the one before
void GxmRenderer::glowPasses() {
    const auto pass = [&](int dst, SceGxmFragmentProgram* fp, const SceGxmProgramParameter* inv,
                          const SceGxmTexture& src, float iw, float ih, float dx, float dy) {
        sceGxmBeginScene(ctx_, SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY | SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY,
                         glowRt_, nullptr, nullptr, nullptr, &glowSurf_[dst], nullptr);
        sceGxmSetViewport(ctx_, 0.5f * glowW_, 0.5f * glowW_, 0.5f * glowH_, -0.5f * glowH_, 0.0f, 1.0f);
        sceGxmSetRegionClip(ctx_, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, static_cast<unsigned>(glowW_ - 1),
                            static_cast<unsigned>(glowH_ - 1));
        sceGxmSetFrontDepthFunc(ctx_, SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetFrontDepthWriteEnable(ctx_, SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetCullMode(ctx_, SCE_GXM_CULL_NONE);
        sceGxmSetVertexProgram(ctx_, quadVp_);
        sceGxmSetFragmentProgram(ctx_, fp);
        void* vu = nullptr;
        sceGxmReserveVertexDefaultUniformBuffer(ctx_, &vu);
        // the source's picture (`w_ x picH_` of the world, or the glow) over the whole glow
        const float dstv[4] = {-1.0f, -1.0f, 2.0f, 2.0f};
        const bool fromWorld = &src == &colourLinear_;
        const float picv[4] = {fromWorld ? static_cast<float>(w_) : static_cast<float>(glowW_),
                               fromWorld ? static_cast<float>(picH_) : static_cast<float>(glowH_),
                               fromWorld ? static_cast<float>(kDisplayW) : static_cast<float>(glowW_),
                               fromWorld ? static_cast<float>(kDisplayH) : static_cast<float>(glowH_)};
        sceGxmSetUniformDataF(vu, uDst_, 0, 4, dstv);
        sceGxmSetUniformDataF(vu, uPic_, 0, 4, picv);
        void* fu = nullptr;
        sceGxmReserveFragmentDefaultUniformBuffer(ctx_, &fu);
        const float invv[4] = {1.0f / iw, 1.0f / ih, dx, dy};
        sceGxmSetUniformDataF(fu, inv, 0, 4, invv);
        sceGxmSetFragmentTexture(ctx_, 0, &src);
        sceGxmSetVertexStream(ctx_, 0, ptr(quad_));
        sceGxmDraw(ctx_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U32, ptr(seqIndex_), 4);
        sceGxmEndScene(ctx_, nullptr, nullptr);
    };
    pass(0, glowDownFp_, uDownInv_, colourLinear_, static_cast<float>(kDisplayW), static_cast<float>(kDisplayH), 0, 0);
    pass(1, glowBlurFp_, uBlurInv_, glowTex_[0], static_cast<float>(glowW_), static_cast<float>(glowH_), 1, 0);
    pass(0, glowBlurFp_, uBlurInv_, glowTex_[1], static_cast<float>(glowW_), static_cast<float>(glowH_), 0, 1);
}

// the world's scene: into the colour target, its depth at 1, a dependency
// the present's scene waits on
void GxmRenderer::beginWorldScene() {
    // (into the reflection's target in the water's first pass; each scene
    // waits on the one before - the reflection the frame reads)
    sceGxmBeginScene(ctx_, SCE_GXM_SCENE_FRAGMENT_SET_DEPENDENCY | SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY, rt_,
                     nullptr, nullptr, nullptr, reflectingNow_ ? &reflSurf_ : &colourSurf_, &depthSurf_);
    inScene_ = true;
    sceGxmSetTwoSidedEnable(ctx_, SCE_GXM_TWO_SIDED_DISABLED);
    sceGxmSetFrontPolygonMode(ctx_, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
}

void GxmRenderer::endScene(const SceGxmNotification* n) {
    if (!inScene_) return;
    sceGxmEndScene(ctx_, nullptr, n);
    inScene_ = false;
}

void GxmRenderer::clearQuad(const float rgba[4]) {
    sceGxmSetVertexProgram(ctx_, quadVp_);
    sceGxmSetFragmentProgram(ctx_, clearFp_);
    sceGxmSetFrontDepthFunc(ctx_, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx_, SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetCullMode(ctx_, SCE_GXM_CULL_NONE);
    void* vu = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(ctx_, &vu);
    const float dst[4] = {-1.0f, -1.0f, 2.0f, 2.0f}, pic[4] = {1, 1, 1, 1};
    sceGxmSetUniformDataF(vu, uDst_, 0, 4, dst);
    sceGxmSetUniformDataF(vu, uPic_, 0, 4, pic);
    void* fu = nullptr;
    sceGxmReserveFragmentDefaultUniformBuffer(ctx_, &fu);
    sceGxmSetUniformDataF(fu, uClearColour_, 0, 4, rgba);
    sceGxmSetVertexStream(ctx_, 0, ptr(quad_));
    sceGxmDraw(ctx_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U32, ptr(seqIndex_), 4);
}

void GxmRenderer::begin(const View& v) {
    if (!ready_) return;
    endScene(nullptr);   // a pass of the same frame before (the water's reflection)
    st_ = RasterStats{};
    view_ = v;
    fog_ = v.fog;
    fogStart_ = v.fogStart;
    fogEnd_ = v.fogEnd;
    for (int i = 0; i < 3; ++i) fogColour_[i] = static_cast<float>(v.fogColour[i]) / 255.0f;
    dither_ = v.dither;
    eye_[0] = v.cam.eye[0]; eye_[1] = v.cam.eye[1]; eye_[2] = v.cam.eye[2];
    mist_[0] = v.mist; mist_[1] = v.mistGround; mist_[2] = v.mistHeight;
    mistOn_ = v.mist > 0.0f;
    if (!reflectingNow_) lightMapNow_ = false;
    // THE WET FLOORS' and THE WEATHER's frame (GLES's `beginPass`)
    rain_ = v.rain;
    rippleClock_ = v.shimmerClock;
    dust_[0] = v.dust; dust_[1] = v.dustDrift[0]; dust_[2] = v.dustDrift[1]; dust_[3] = v.dustScale;
    for (int k = 0; k < 3; ++k) dustColour_[k] = v.dustColour[k];
    veil_[0] = v.veil; veil_[1] = v.veilFall; veil_[2] = v.veilScale; veil_[3] = v.puddles;
    for (int k = 0; k < 3; ++k) veilColour_[k] = v.veilColour[k];
    veilColour_[3] = v.veilGust;
    streakN_[0] = static_cast<float>(std::min<std::size_t>(v.streakLights.size(),
                                                           static_cast<std::size_t>(View::kMaxStreakLights)));
    streakN_[1] = v.streaks;
    for (std::size_t i = 0; i < static_cast<std::size_t>(streakN_[0]); ++i) {
        const auto& l = v.streakLights[i];
        float* o = streak_ + 8 * i;
        for (int k = 0; k < 3; ++k) { o[k] = l.pos[k]; o[4 + k] = l.colour[k]; }
        o[3] = l.radiusA; o[7] = l.intensity;
    }
    // THE VIEW-PROJECTION, GLES's (`setView`) with its depth row folded from
    // GL's -1..1 into libgxm's 0..1: row2' = (row2 + row3) / 2
    RCamera cam = v.cam;
    const int vw = v.letterboxed() ? v.vw : w_, vh = v.letterboxed() ? v.vh : h_;
    cam.w = vw;
    cam.h = vh;
    picH_ = vh;
    float s[3], u[3], f[3], tanH = 0, tanV = 0;
    cameraBasis(cam, s, u, f, tanH, tanV);
    const float n = kNearCut;
    const float A = (kFar + n) / (kFar - n), B = -2.0f * kFar * n / (kFar - n);
    const float* e = cam.eye;
    const float se = s[0] * e[0] + s[1] * e[1] + s[2] * e[2];
    const float ue = u[0] * e[0] + u[1] * e[1] + u[2] * e[2];
    const float fe = f[0] * e[0] + f[1] * e[1] + f[2] * e[2];
    const float r0[4] = {s[0] / tanH, s[1] / tanH, s[2] / tanH, -se / tanH};
    const float r1[4] = {u[0] / tanV, u[1] / tanV, u[2] / tanV, -ue / tanV};
    const float r2[4] = {A * f[0], A * f[1], A * f[2], -A * fe + B};
    const float r3[4] = {f[0], f[1], f[2], -fe};
    for (int k = 0; k < 4; ++k) {
        mvp_[k] = r0[k];
        mvp_[4 + k] = r1[k];
        mvp_[8 + k] = 0.5f * (r2[k] + r3[k]);
        mvp_[12 + k] = r3[k];
    }
    beginWorldScene();
    // the whole target cleared to the scene's colour, then the picture's own
    // rectangle (the letterbox: its top-left `vw x vh`)
    sceGxmSetViewport(ctx_, 0.5f * kDisplayW, 0.5f * kDisplayW, 0.5f * kDisplayH, -0.5f * kDisplayH, 0.0f, 1.0f);
    sceGxmSetRegionClip(ctx_, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, kDisplayW - 1, kDisplayH - 1);
    // (alpha 0: no light in the clear - the glow's source is `rgb * a`)
    const float clear[4] = {v.clearColour[0] / 255.0f, v.clearColour[1] / 255.0f, v.clearColour[2] / 255.0f, 0.0f};
    clearQuad(clear);
    // (the FLOORS' reflection at HALF size, GLES's `reflHalf_`: the picture's
    // rectangle halved, a floor sampling half its pixel's position)
    const int pw = reflectingNow_ && reflHalf_ ? (vw + 1) / 2 : vw, ph = reflectingNow_ && reflHalf_ ? (vh + 1) / 2 : vh;
    sceGxmSetViewport(ctx_, 0.5f * static_cast<float>(pw), 0.5f * static_cast<float>(pw), 0.5f * static_cast<float>(ph),
                      -0.5f * static_cast<float>(ph), 0.0f, 1.0f);
    sceGxmSetRegionClip(ctx_, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, static_cast<unsigned>(pw - 1),
                        static_cast<unsigned>(ph - 1));
    sceGxmSetFrontDepthFunc(ctx_, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetVertexProgram(ctx_, sceneVp_);
    worldDrawn_ = true;
}

void GxmRenderer::submit(const Draw& d) {
    if (!ready_ || !inScene_ || !d.geo || !d.count) return;
    struct Timed {   // the draw's CPU time, into the bench's split
        double t0;
        double& sum;
        ~Timed() { sum += nowMs() - t0; }
    } timed{nowMs(), noteSubmitMs_};
    ++noteDraws_;
    const Geometry* g = d.geo;
    if (g->corners.size() > kMaxIndex) {
        static bool told = false;
        if (!told) std::printf("gxm: a geometry of %zu corners - past the index sequence's %u, not drawn\n",
                               g->corners.size(), kMaxIndex);
        told = true;
        return;
    }
    // A POSED BODY (G3): its rest buffer, or - past `kPoseSlots` meshes, or
    // with no posing program - posed on the CPU into a geometry of its own
    PoseVbo* pv = nullptr;
    if (d.meshPose && d.meshPoses) {
        pv = posedVp_ ? uploadPosed(g) : nullptr;
        if (!pv || pv->meshOfSlot.size() > static_cast<std::size_t>(kPoseSlots)) {
            pv = nullptr;
            g = cpuPose(d).geo;   // the same corners, posed and lit here
        }
    }
    const bool posed = pv != nullptr;
    Vbo* vb = nullptr;
    if (!posed && !vertexBuffer(g, vb)) return;
    // the program: the draw's state written into it, its blend the patcher's
    float fs = 0.0f, fe = 0.0f;
    if (fog_ && !(d.bucketKey & 0x2080u)) {   // the fog's two exclusions (GLES's rule)
        const float k = (d.bucketKey & 0x800u) ? 2.0f : 1.0f;
        fs = fogStart_ * k;
        fe = fogEnd_ * k;
    }
    const std::size_t slot = drawTextureSlot(d);
    const Tex& t = slot < tex_.size() && tex_[slot].ok ? tex_[slot] : white_;
    const bool bloom = bloom_ > 0.0f && t.hasEm;
    const bool mistable = !(d.bucketKey & 0x2080u);
    const bool mist = mistOn_ && mistable && !reflectingNow_;   // (not in the reflection's pass, as GLES)
    // THE WATER variant (G5): a reflecting floor, a water draw, a wet one, the
    // weather in the air, or the reflection's clip
    const bool floorNow = !reflectingNow_ && d.reflect > 0.0f;
    const float waterW = waterNow_ ? waterStrength_ : floorNow ? waterStrength_ * d.reflect : 0.0f;
    const float film = reflectingNow_ ? 0.0f : std::min(d.wet, 1.0f);
    const float dustNow = reflectingNow_ ? 0.0f : dust_[0], veilNow = reflectingNow_ ? 0.0f : veil_[0];
    const bool water = waterWant_ > 0.0f &&
                       (waterW > 0.0f || film > 0.0f || reflectingNow_ || ((dustNow > 0.0f || veilNow > 0.0f) && mistable));
    const int variant = (d.cutout ? 1 : 0) | (fe > fs ? 2 : 0) | (view_.grey ? 4 : 0) | (bloom ? 8 : 0) |
                        (mist ? 16 : 0) | (water ? 32 : 0);
    SceGxmFragmentProgram* fp = sceneFragment(variant, d.blend, posed);
    if (!fp) return;
    sceGxmSetVertexProgram(ctx_, posed ? posedVp_ : sceneVp_);
    sceGxmSetFragmentProgram(ctx_, fp);
    sceGxmSetFrontDepthWriteEnable(ctx_, blendRule(d.blend).depthWrite ? SCE_GXM_DEPTH_WRITE_ENABLED
                                                                       : SCE_GXM_DEPTH_WRITE_DISABLED);
    sceGxmSetFrontDepthFunc(ctx_, SCE_GXM_DEPTH_FUNC_LESS);
    sceGxmSetFragmentTexture(ctx_, 0, &t.t);
    if (bloom) {
        sceGxmSetFragmentTexture(ctx_, 1, &t.em);
        lightMapNow_ = true;
    }
    void* vu = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(ctx_, &vu);
    const float ts[4] = {t.w, t.h, view_.shimmerClock, 0.0f};
    if (posed) {
        sceGxmSetUniformDataF(vu, pMvp_, 0, 16, mvp_);
        sceGxmSetUniformDataF(vu, pTexSize_, 0, 4, ts);
        sceGxmSetUniformDataF(vu, pWave_, 0, 32, wave_);
        // one affine a slot: the mesh's, or the identity for a corner no
        // mesh owns (`applyPose` leaves those at rest)
        const std::size_t slots = pv->meshOfSlot.size();
        poseUni_.assign(slots * 16u, 0.0f);
        for (std::size_t sl = 0; sl < slots; ++sl) {
            const std::int32_t m = pv->meshOfSlot[sl];
            float* o = poseUni_.data() + 16 * sl;
            if (m >= 0 && static_cast<std::size_t>(m) < d.meshPoses)
                std::memcpy(o, d.meshPose + 12 * static_cast<std::size_t>(m), 12 * sizeof(float));
            else { o[0] = 1.0f; o[5] = 1.0f; o[10] = 1.0f; }
        }
        if (slots) sceGxmSetUniformDataF(vu, pPose_, 0, static_cast<unsigned>(poseUni_.size()), poseUni_.data());
        const int n = d.vertexLights ? std::min(d.vertexLightCount, kVertexLights) : 0;
        if (n > 0 && pLight_) sceGxmSetUniformDataF(vu, pLight_, 0, static_cast<unsigned>(8 * n), d.vertexLights);
        const float info[4] = {static_cast<float>(n), d.lightsFromBlack ? 1.0f : 0.0f, d.lightBase, 0.0f};
        sceGxmSetUniformDataF(vu, pLightInfo_, 0, 4, info);
        const float tint[4] = {d.lightTint[0], d.lightTint[1], d.lightTint[2], 1.0f};
        if (pLightTint_) sceGxmSetUniformDataF(vu, pLightTint_, 0, 4, tint);
        if (pEye_) sceGxmSetUniformDataF(vu, pEye_, 0, 4, eye_);
    } else {
        sceGxmSetUniformDataF(vu, uMvp_, 0, 16, mvp_);
        sceGxmSetUniformDataF(vu, uTexSize_, 0, 4, ts);
        sceGxmSetUniformDataF(vu, uWave_, 0, 32, wave_);
        if (uEye_) sceGxmSetUniformDataF(vu, uEye_, 0, 4, eye_);
    }
    if (variant & (2 | 16 | 32)) {
        void* fu = nullptr;
        sceGxmReserveFragmentDefaultUniformBuffer(ctx_, &fu);
        const float fog[4] = {fs, fe, mistable ? 1.0f : 0.0f, 0.0f};
        if (uFog_[variant]) sceGxmSetUniformDataF(fu, uFog_[variant], 0, 4, fog);
        if (uFogColour_[variant]) sceGxmSetUniformDataF(fu, uFogColour_[variant], 0, 4, fogColour_);
        if (uMist_[variant]) sceGxmSetUniformDataF(fu, uMist_[variant], 0, 4, mist_);
        if (variant & 32) {
            const float snow = film > 0.0f && d.snow ? 1.0f : 0.0f, body = film > 0.0f && d.wetBody ? 1.0f : 0.0f;
            const float a[4] = {waterW, film, snow, body};
            const float b[4] = {film > 0.0f ? rain_ : 0.0f, rippleClock_, reflectingNow_ ? 1.0f : 0.0f, waterY_};
            // (a floor samples the half-size reflection: half the scale)
            const float k = floorNow ? 0.5f : 1.0f;
            const float refl[4] = {k / static_cast<float>(kDisplayW), k / static_cast<float>(kDisplayH), 0.0f, 0.0f};
            const float box[4] = {-1e4f, -1e4f, 1e4f, 1e4f};
            const float dust[4] = {dustNow, dust_[1], dust_[2], dust_[3]};
            const float veil[4] = {veilNow, veil_[1], veil_[2], veil_[3]};
            const auto put = [&](const SceGxmProgramParameter* p, unsigned n, const float* v) {
                if (p) sceGxmSetUniformDataF(fu, p, 0, n, v);
            };
            put(wWaterA_[variant], 4, a);
            put(wWaterB_[variant], 4, b);
            put(wReflA_[variant], 4, refl);
            put(wReflBox_[variant], 4, box);
            put(wDust_[variant], 4, dust);
            put(wDustColour_[variant], 4, dustColour_);
            put(wVeil_[variant], 4, veil);
            put(wVeilColour_[variant], 4, veilColour_);
            put(wStreakN_[variant], 4, streakN_);
            if (film > 0.0f && streakN_[0] > 0.0f) put(wStreak_[variant], static_cast<unsigned>(8 * streakN_[0]), streak_);
        }
    }
    if ((variant & 32) && waterW > 0.0f && reflMade_) sceGxmSetFragmentTexture(ctx_, 2, &reflTex_);
    sceGxmSetVertexStream(ctx_, 0, posed ? ptr(pv->b) : ptr(vb->b));
    // THE BACK-FACE CULL, one draw per run of `cornerCull` (GLES's): the
    // software rasterizer's back face is GL's BACK (`kGlesCullBack`), the
    // mirror's X flip swapping it. libgxm reads the winding as GL does, in
    // clip space BEFORE the viewport's Y flip: GL's BACK is its CLOCKWISE.
    // (Seen in Vita3K, 2026-12-19: the screen-space reading - CCW - culled
    // the fronts. `OMK_GXM_CULL_SIGN=-1` turns it round again.)
    static const bool swapCull = omk::envInt("OMK_GXM_CULL_SIGN", 1) < 0;
    const bool haveCull = g->cornerCull.size() == g->corners.size();
    const auto* idx = reinterpret_cast<const std::uint32_t*>(ptr(seqIndex_));
    std::size_t i = d.start;
    const std::size_t e = d.start + d.count;
    while (i < e) {
        const std::uint8_t c = haveCull ? g->cornerCull[i] : 0u;
        std::size_t j = i;
        while (j < e && (haveCull ? g->cornerCull[j] : 0u) == c) ++j;
        // GL_BACK (NDC-clockwise) or, under the mirror's flip, GL_FRONT
        const bool glBack = kCullBack != view_.cam.flipX;
        const bool cullCw = glBack != swapCull;
        sceGxmSetCullMode(ctx_, !c ? SCE_GXM_CULL_NONE : cullCw ? SCE_GXM_CULL_CW : SCE_GXM_CULL_CCW);
        sceGxmDraw(ctx_, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U32, idx + i, static_cast<unsigned>(j - i));
        i = j;
    }
    st_.triangles += static_cast<long>(d.count / 3);
    st_.drawn += static_cast<long>(d.count / 3);
    ++draws_;
}

// THE WATER REFLECTION and THE REFLECTING FLOORS (GLES's `drawWaterScene`):
// the scene through the reflected camera into the reflection's own target
// (half size for the floors), then the frame as usual - its floors and its
// water adding the reflection at their screen position
bool GxmRenderer::drawWaterScene(const View& v, const View& refl, std::span<const Draw> scene,
                                 std::span<const Draw> above, std::span<const Draw> water, float strength,
                                 float planeY) {
    if (!ready_ || waterWant_ <= 0.0f || strength <= 0.0f) return false;
    if (!reflMade_) {
        if (!allocBlock(reflMem_, kDisplayStride * kDisplayH * 4, 4096, kCdram)) return false;
        sceGxmColorSurfaceInit(&reflSurf_, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                               SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, kDisplayW,
                               kDisplayH, kDisplayStride, ptr(reflMem_));
        sceGxmTextureInitLinear(&reflTex_, ptr(reflMem_), SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, kDisplayW, kDisplayH, 0);
        sceGxmTextureSetMinFilter(&reflTex_, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMagFilter(&reflTex_, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&reflTex_, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&reflTex_, SCE_GXM_TEXTURE_ADDR_CLAMP);
        reflMade_ = true;
        std::printf("gxm: the water reflection's target - %dx%d (a REMASTER feature)\n", kDisplayW, kDisplayH);
    }
    reflHalf_ = water.empty();
    reflectingNow_ = true;
    waterY_ = planeY;
    begin(refl);
    for (const auto& d : above) submit(d);
    endScene(nullptr);
    reflectingNow_ = false;
    begin(v);
    waterStrength_ = strength;
    for (const auto& d : scene) submit(d);
    waterNow_ = true;
    for (const auto& d : water) submit(d);
    waterNow_ = false;
    end();
    return true;
}

// ITS VERTICES, again at a new revision: a new buffer (a frame in flight may
// still read the old one, freed when it is done) - the tie's losers marked
bool GxmRenderer::vertexBuffer(const Geometry* g, Vbo*& out) {
    Vbo& vb = vbo_[g];
    g->resident.mark();
    out = &vb;
    if (vb.b.pool >= 0 && vb.rev == g->revision && vb.n == g->corners.size()) return true;
    freeLater(vb.b);
    const unsigned bytes = static_cast<unsigned>(g->corners.size() * sizeof(GpuVert));
    if (!allocBlock(vb.b, bytes, 16, kMain)) {
        collect(frame_ >= kBuffers ? frame_ - kBuffers + 1 : 0);
        if (!allocBlock(vb.b, bytes, 16, kMain)) {
            static bool told = false;
            if (!told) std::printf("gxm: the vertex pool is full - draws skipped\n");
            told = true;
            return false;
        }
    }
    noteUploadBytes_ += static_cast<long>(bytes);
    auto* o = reinterpret_cast<GpuVert*>(ptr(vb.b));
    for (std::size_t k = 0; k < g->corners.size(); ++k) {
        const Corner& c = g->corners[k];
        o[k] = {c.x, c.y, c.z, c.u, c.v, c.r, c.g, c.b, c.phase};
    }
    if (const auto it = baked_.find(g); it != baked_.end())
        for (const std::uint32_t tri : it->second)
            for (std::size_t c = 3u * tri; c < 3u * tri + 3u && c < g->corners.size(); ++c) o[c].phase -= kTieLoserPhase;
    vb.rev = g->revision;
    vb.n = g->corners.size();
    return true;
}

// THE DEPTH TIE, SETTLED ONCE (`renderer.h`, GLES's rule): the losers drawn
// one band back, marked in the buffer at its next upload
bool GxmRenderer::bakeDepthTie(const Geometry* g, std::span<const Draw> order) {
    if (!ready_ || !g || tieOff() || tieBakeOff()) return false;
    const std::vector<std::size_t> losers = bakeTieLosers(*g, order);   // o3de/drawcore.h
    baked_[g] = std::vector<std::uint32_t>(losers.begin(), losers.end());
    if (auto v = vbo_.find(g); v != vbo_.end()) v->second.rev = ~std::uint64_t{0};
    return true;
}

// A POSED BODY's REST buffer: static per revision, each corner its mesh's slot
GxmRenderer::PoseVbo* GxmRenderer::uploadPosed(const Geometry* g) {
    PoseVbo& pv = poseVbo_[g];
    g->resident.mark();
    if (pv.b.pool >= 0 && pv.rev == g->revision && pv.n == g->corners.size()) return &pv;
    if (g->corners.empty() || g->cornerMesh.size() != g->corners.size()) return nullptr;
    freeLater(pv.b);
    pv.meshOfSlot.clear();
    std::unordered_map<std::int32_t, int> slotOf;
    const unsigned bytes = static_cast<unsigned>(g->corners.size() * sizeof(GpuPoseVert));
    if (!allocBlock(pv.b, bytes, 16, kMain)) {
        collect(frame_ >= kBuffers ? frame_ - kBuffers + 1 : 0);
        if (!allocBlock(pv.b, bytes, 16, kMain)) return nullptr;
    }
    auto* v = reinterpret_cast<GpuPoseVert*>(ptr(pv.b));
    for (std::size_t k = 0; k < g->corners.size(); ++k) {
        const std::int32_t m = g->cornerMesh[k];
        auto it = slotOf.find(m);
        if (it == slotOf.end()) {
            it = slotOf.emplace(m, static_cast<int>(pv.meshOfSlot.size())).first;
            pv.meshOfSlot.push_back(m);
        }
        const Corner& c = g->corners[k];
        v[k] = {{c.x, c.y, c.z, c.u, c.v, c.r, c.g, c.b, c.phase}, static_cast<float>(it->second), c.nx, c.ny, c.nz};
    }
    pv.rev = g->revision;
    pv.n = g->corners.size();
    return &pv;
}

// ...or posed and lit on the CPU (`poseGeometry`), into a geometry of its own
Draw GxmRenderer::cpuPose(const Draw& d) {
    Geometry& cp = cpuPosed_[d.geo];
    d.geo->resident.mark();
    poseGeometry(d, cp, PoseParts{true, true, kVertexLights});
    cp.revision = d.geo->revision + (++cpuPoseRev_ << 32);
    Draw c = d;
    c.geo = &cp;
    c.meshPose = nullptr;
    c.meshPoses = 0;
    return c;
}

void GxmRenderer::end() {
    if (!ready_) return;
    endScene(nullptr);
}

// a quad onto the display buffer `back_` - the present and the surface's
void GxmRenderer::presentQuad(SceGxmFragmentProgram* fp, const SceGxmTexture& pic, int picW, int picH, int texW,
                              int texH, const float dst[4], bool dither, int postKey) {
    sceGxmBeginScene(ctx_, SCE_GXM_SCENE_VERTEX_WAIT_FOR_DEPENDENCY, rt_, nullptr, nullptr, sync_[back_],
                     &displaySurf_[back_], nullptr);
    inScene_ = true;
    sceGxmSetViewport(ctx_, 0.5f * kDisplayW, 0.5f * kDisplayW, 0.5f * kDisplayH, -0.5f * kDisplayH, 0.0f, 1.0f);
    sceGxmSetRegionClip(ctx_, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, kDisplayW - 1, kDisplayH - 1);
    const float black[4] = {0, 0, 0, 1};
    clearQuad(black);   // the bands, and whatever the aspect leaves
    sceGxmSetVertexProgram(ctx_, quadVp_);
    sceGxmSetFragmentProgram(ctx_, fp);
    void* vu = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(ctx_, &vu);
    const float picv[4] = {static_cast<float>(picW), static_cast<float>(picH), static_cast<float>(texW),
                           static_cast<float>(texH)};
    sceGxmSetUniformDataF(vu, uDst_, 0, 4, dst);
    sceGxmSetUniformDataF(vu, uPic_, 0, 4, picv);
    sceGxmSetFragmentTexture(ctx_, 0, &pic);
    if (dither) sceGxmSetFragmentTexture(ctx_, 1, &offset_.t);
    // the post pass's own (G5): the city's LUT, the glow, their two numbers
    if (postKey > 0 && (postKey & 6)) {
        if (postKey & 4) sceGxmSetFragmentTexture(ctx_, 2, &lutTex_);
        if (postKey & 2) sceGxmSetFragmentTexture(ctx_, 3, &glowTex_[0]);
        void* fu = nullptr;
        sceGxmReserveFragmentDefaultUniformBuffer(ctx_, &fu);
        const float post[4] = {bloom_, static_cast<float>(lutN_), 0.0f, 0.0f};
        if (uPost_[postKey]) sceGxmSetUniformDataF(fu, uPost_[postKey], 0, 4, post);
    }
    sceGxmSetVertexStream(ctx_, 0, ptr(quad_));
    sceGxmDraw(ctx_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U32, ptr(seqIndex_), 4);
}

// the frame's end: the display buffer's scene closed with the frame's
// notification, the buffer queued, and the slot three frames on waited for
void GxmRenderer::finishFrame(bool dialog) {
    SceGxmNotification n;
    n.address = &notify_[frame_ % kBuffers];
    n.value = static_cast<unsigned>(frame_ + 1);
    endScene(&n);
    if (dialog) {
        // THE SYSTEM'S DIALOG (the keyboard, `vita/ime.cpp`) drawn over the
        // buffer by the system itself, before it is queued
        SceCommonDialogUpdateParam up;
        std::memset(&up, 0, sizeof up);
        up.renderTarget.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
        up.renderTarget.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
        up.renderTarget.width = kDisplayW;
        up.renderTarget.height = kDisplayH;
        up.renderTarget.strideInPixels = kDisplayStride;
        up.renderTarget.colorSurfaceData = display_[back_];
        up.renderTarget.depthSurfaceData = ptr(depthMem_);
        up.displaySyncObject = sync_[back_];
        sceCommonDialogUpdate(&up);
    }
    // THE GPU WAITED FOR (`OMK_GLES_GPU_WAIT=1`, GLES's Vita instrument): the
    // SGX renders a scene once it is ended - the world's just before this
    // present - so the wait is nearly all of the frame's GPU time
    if (gpuWait_) {
        const double t0 = nowMs();
        sceGxmFinish(ctx_);
        gpuMs_ = nowMs() - t0;
        noteGpuMs_ += gpuMs_;
        ++noteGpuFrames_;
    }
    sceGxmPadHeartbeat(&displaySurf_[back_], sync_[back_]);
    DisplayData dd{display_[back_]};
    sceGxmDisplayQueueAddEntry(sync_[front_], sync_[back_], &dd);
    front_ = back_;
    back_ = (back_ + 1) % kBuffers;
    ++frame_;
    ++frames_;
    ++noteFrames_;
    if (frame_ >= kBuffers) {
        SceGxmNotification w;
        w.address = &notify_[frame_ % kBuffers];
        w.value = static_cast<unsigned>(frame_ - kBuffers + 1);
        const double t0 = nowMs();
        sceGxmNotificationWait(&w);   // the frame in flight's slot: the GPU behind
        noteWaitMs_ += nowMs() - t0;
        collect(frame_ - kBuffers + 1);
    }
    worldDrawn_ = false;
}

// a frame of the modal dialog: black, the dialog over it
void GxmRenderer::dialogFrame() {
    if (!ready_) return;
    endScene(nullptr);
    sceGxmBeginScene(ctx_, 0, rt_, nullptr, nullptr, sync_[back_], &displaySurf_[back_], nullptr);
    inScene_ = true;
    sceGxmSetViewport(ctx_, 0.5f * kDisplayW, 0.5f * kDisplayW, 0.5f * kDisplayH, -0.5f * kDisplayH, 0.0f, 1.0f);
    sceGxmSetRegionClip(ctx_, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, kDisplayW - 1, kDisplayH - 1);
    const float black[4] = {0, 0, 0, 1};
    clearQuad(black);
    finishFrame(true);
}

// the world's picture onto the display buffer: its rows at row `vy` of the
// frame, the frame the screen (the Vita's is 960x544 at 1:1)
void GxmRenderer::worldQuad(int vy, int vh) {
    const float rowH = 2.0f / static_cast<float>(kDisplayH);
    const float dst[4] = {-1.0f, 1.0f - rowH * static_cast<float>(vy + vh), 2.0f * w_ / kDisplayW,
                          rowH * static_cast<float>(vh)};
    // the remaster's post pass in the present (G5): the glow made first
    const bool glow = bloom_ > 0.0f && lightMapNow_ && makeGlow();
    if (glow) glowPasses();
    const int key = (dither_ ? 1 : 0) | (glow ? 2 : 0) | (lutN_ > 1 ? 4 : 0);
    SceGxmFragmentProgram* fp = presentProgram(key);
    if (!fp) fp = presentProgram(dither_ ? 1 : 0);
    presentQuad(fp, colourTex_, w_, vh, kDisplayW, kDisplayH, dst, dither_, fp == presentVarFp_[key] ? key : -1);
}

bool GxmRenderer::presentWorld(int vy, int vh) {
    if (!ready_ || vh <= 0 || vh > h_ || vy < 0) return false;
    worldQuad(vy, vh);
    finishFrame();
    return true;
}

// THE INTERFACE OVER THE WORLD (G2): the world presented, then the CPU's
// frame blended over it in the same scene - no readback, no composite
bool GxmRenderer::presentOverlay(const Surface& s, const unsigned char* mask, const float fade[4], int vy, int vh) {
    if (!ready_ || !mask || s.w != w_ || s.h != h_ || vh <= 0 || vh > h_ || vy < 0) return false;
    const int slot = static_cast<int>(frame_ % kBuffers);   // its frame waited for by the last `finishFrame`
    const int stride = static_cast<int>(align(static_cast<std::size_t>(s.w), 8));
    if (s.w != ovW_ || s.h != ovH_) {
        sceGxmFinish(ctx_);
        for (int i = 0; i < kBuffers; ++i)
            for (Block* b : {&ovPic_[i], &ovMask_[i]})
                if (b->pool >= 0) { pools_[b->pool].free(b->off, b->size); *b = Block{}; }
        ovW_ = s.w;
        ovH_ = s.h;
    }
    const unsigned picBytes = static_cast<unsigned>(stride * s.h * 2), maskBytes = static_cast<unsigned>(stride * s.h);
    if ((ovPic_[slot].pool < 0 && !allocBlock(ovPic_[slot], picBytes, 256, kCdram) &&
         !allocBlock(ovPic_[slot], picBytes, 256, kMain)) ||
        (ovMask_[slot].pool < 0 && !allocBlock(ovMask_[slot], maskBytes, 256, kCdram) &&
         !allocBlock(ovMask_[slot], maskBytes, 256, kMain))) {
        if (!overlayRefusedTold_) std::printf("gxm: no room for the overlay's planes - composed on the CPU\n");
        overlayRefusedTold_ = true;
        return false;
    }
    auto* pic = reinterpret_cast<std::uint16_t*>(ptr(ovPic_[slot]));
    unsigned char* m = ptr(ovMask_[slot]);
    if (stride == s.w) {
        std::memcpy(pic, s.px.data(), static_cast<std::size_t>(s.w) * s.h * 2);
        std::memcpy(m, mask, static_cast<std::size_t>(s.w) * s.h);
    } else {
        for (int y = 0; y < s.h; ++y) {
            std::memcpy(pic + static_cast<std::size_t>(y) * stride, s.px.data() + static_cast<std::size_t>(y) * s.w,
                        static_cast<std::size_t>(s.w) * 2);
            std::memcpy(m + static_cast<std::size_t>(y) * stride, mask + static_cast<std::size_t>(y) * s.w,
                        static_cast<std::size_t>(s.w));
        }
    }
    SceGxmTexture tp, tm;
    sceGxmTextureInitLinear(&tp, pic, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, static_cast<unsigned>(s.w),
                            static_cast<unsigned>(s.h), 0);
    sceGxmTextureInitLinear(&tm, m, SCE_GXM_TEXTURE_FORMAT_U8_RRRR, static_cast<unsigned>(s.w),
                            static_cast<unsigned>(s.h), 0);
    for (SceGxmTexture* t : {&tp, &tm}) {
        sceGxmTextureSetMinFilter(t, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(t, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetUAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    }
    worldQuad(vy, vh);
    // ...and the frame over it, the whole frame (the bands included: the
    // planes cover the window)
    sceGxmSetVertexProgram(ctx_, quadVp_);
    sceGxmSetFragmentProgram(ctx_, overlayFp_);
    void* vu = nullptr;
    sceGxmReserveVertexDefaultUniformBuffer(ctx_, &vu);
    const float rowH = 2.0f / static_cast<float>(kDisplayH);
    const float dst[4] = {-1.0f, 1.0f - rowH * static_cast<float>(s.h), 2.0f * s.w / kDisplayW,
                          rowH * static_cast<float>(s.h)};
    const float picv[4] = {static_cast<float>(s.w), static_cast<float>(s.h), static_cast<float>(s.w),
                           static_cast<float>(s.h)};
    sceGxmSetUniformDataF(vu, uDst_, 0, 4, dst);
    sceGxmSetUniformDataF(vu, uPic_, 0, 4, picv);
    void* fu = nullptr;
    sceGxmReserveFragmentDefaultUniformBuffer(ctx_, &fu);
    sceGxmSetUniformDataF(fu, uOverlayFade_, 0, 4, fade);
    sceGxmSetFragmentTexture(ctx_, 0, &tp);
    sceGxmSetFragmentTexture(ctx_, 1, &tm);
    sceGxmSetVertexStream(ctx_, 0, ptr(quad_));
    sceGxmDraw(ctx_, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U32, ptr(seqIndex_), 4);
    finishFrame();
    ++overlays_;
    return true;
}

bool GxmRenderer::presentSurface(const Surface& s) {
    if (!ready_ || s.w <= 0 || s.h <= 0) return false;
    // its slot: the one whose frame the last `finishFrame` waited for
    const int slot = static_cast<int>(frame_ % kBuffers);
    if (s.w != surfW_ || s.h != surfH_) {
        sceGxmFinish(ctx_);
        for (Block& b : surfMem_) if (b.pool >= 0) { pools_[b.pool].free(b.off, b.size); b = Block{}; }
        surfW_ = s.w;
        surfH_ = s.h;
    }
    const int stride = static_cast<int>(align(static_cast<std::size_t>(s.w), 8));
    Block& b = surfMem_[slot];
    if (b.pool < 0 && !allocBlock(b, static_cast<unsigned>(stride * s.h * 2), 256, kCdram) &&
        !allocBlock(b, static_cast<unsigned>(stride * s.h * 2), 256, kMain))
        return false;
    auto* d = reinterpret_cast<std::uint16_t*>(ptr(b));
    for (int y = 0; y < s.h; ++y)
        std::memcpy(d + static_cast<std::size_t>(y) * stride, s.px.data() + static_cast<std::size_t>(y) * s.w,
                    static_cast<std::size_t>(s.w) * 2);
    SceGxmTexture t;
    sceGxmTextureInitLinear(&t, d, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB, static_cast<unsigned>(s.w),
                            static_cast<unsigned>(s.h), 0);
    sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    // fitted to the screen, its aspect kept
    float dw = kDisplayW, dh = kDisplayH;
    const float a = static_cast<float>(s.w) / static_cast<float>(s.h);
    if (dw / dh > a) dw = dh * a; else dh = dw / a;
    const float dst[4] = {-dw / kDisplayW, -dh / kDisplayH, 2.0f * dw / kDisplayW, 2.0f * dh / kDisplayH};
    presentQuad(copyFp_, t, s.w, s.h, s.w, s.h, dst, false);
    finishFrame();
    return true;
}

const Surface& GxmRenderer::readback() {
    if (fb_.w != w_ || fb_.h != h_) fb_ = Surface(w_, h_, 0);
    if (!ready_) return fb_;
    endScene(nullptr);
    sceGxmFinish(ctx_);
    const unsigned char* src = ptr(colourMem_);
    rgba_.resize(static_cast<std::size_t>(w_) * 4);
    for (int y = 0; y < h_; ++y) {
        // (the target's rows top-first already: no flip, unlike GL's)
        std::memcpy(rgba_.data(), src + static_cast<std::size_t>(y) * kDisplayStride * 4, rgba_.size());
        std::uint16_t* dst = fb_.px.data() + static_cast<std::size_t>(y) * w_;
        if (dither_) quantise888DitherRow(rgba_.data(), w_, y, dst);
        else for (int x = 0; x < w_; ++x) dst[x] = rgb565(rgba_[4 * x], rgba_[4 * x + 1], rgba_[4 * x + 2]);
    }
    return fb_;
}

// THE BENCH's line (`Renderer::benchNote`, G6): a frame's mean since the last
// call - the slot's wait (the GPU behind the CPU), the draws' CPU time, the
// vertices uploaded - and the pools
std::string GxmRenderer::benchNote() const {
    const double n = noteFrames_ > 0 ? static_cast<double>(noteFrames_) : 1.0;
    char b[320];
    std::snprintf(b, sizeof b,
                  "libgxm - a frame: %.0f draws, their CPU %.2f ms, the frame in flight waited %.2f ms, %.0f KB of "
                  "vertices uploaded%s; CDRAM %.1f MB, main %.1f of %u MB",
                  static_cast<double>(noteDraws_) / n, noteSubmitMs_ / n, noteWaitMs_ / n,
                  static_cast<double>(noteUploadBytes_) / 1024.0 / n,
                  noteGpuFrames_ ? (" (GPU waited for: " + std::to_string(noteGpuMs_ / static_cast<double>(noteGpuFrames_)).substr(0, 5) + " ms)").c_str() : "",
                  pools_[kCdram].used / 1048576.0, pools_[kMain].used / 1048576.0, pools_[kMain].size >> 20);
    noteWaitMs_ = noteSubmitMs_ = noteGpuMs_ = 0.0;
    noteFrames_ = noteDraws_ = noteUploadBytes_ = noteGpuFrames_ = 0;
    return b;
}

std::string GxmRenderer::report() {
    char b[224];
    std::snprintf(b, sizeof b, "%.1f draws a frame, %ld of %ld frames an overlay; CDRAM %.1f of %u MB, main %.1f of %u MB",
                  frames_ ? static_cast<double>(draws_) / frames_ : 0.0, overlays_, frames_,
                  pools_[kCdram].used / 1048576.0, kCdramPool >> 20, pools_[kMain].used / 1048576.0,
                  pools_[kMain].size >> 20);
    draws_ = frames_ = overlays_ = 0;
    return b;
}

namespace { GxmRenderer* g_active = nullptr; }
Renderer* makeGxmRenderer() { return g_active = new GxmRenderer(); }
void gxmDialogFrame() { if (g_active) g_active->dialogFrame(); }
bool gxmPresentWorld(Renderer* r, int vy, int vh) { return static_cast<GxmRenderer*>(r)->presentWorld(vy, vh); }
bool gxmPresentSurface(Renderer* r, const Surface& s) { return static_cast<GxmRenderer*>(r)->presentSurface(s); }
bool gxmPresentOverlay(Renderer* r, const Surface& s, const unsigned char* mask, const float fade[4], int vy, int vh) {
    return static_cast<GxmRenderer*>(r)->presentOverlay(s, mask, fade, vy, vh);
}
void gxmSetVsync(Renderer* r, bool on) { static_cast<GxmRenderer*>(r)->setVsync(on); }
std::string gxmReport(Renderer* r) { return static_cast<GxmRenderer*>(r)->report(); }

}  // namespace omk
