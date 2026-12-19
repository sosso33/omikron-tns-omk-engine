// SPDX-License-Identifier: GPL-3.0-or-later
// THE RENDER THREAD (`todo/vita-port.md` "The render thread", 2026-12-18): the
// GL calls of the game's thread queued and made on a thread of their own, as
// the Rayman 3 port does it (a command buffer handed over at the present;
// 23.1 -> 18.8 ms a frame on its console). The game's thread then goes on to
// the next frame while vitaGL, libgxm and the waits for the GPU and the display
// run beside it - the bench's `GL:` line put those at 1.9 + 4.0 ms of
// Anekbah's frame and 3.0 + 1.4 of Qalisar's.
//
// NOTHING IN THE RENDERER CHANGES: the linker sends every GL name OMK's
// objects and SDL's call here (`-Wl,--wrap`, `glrelay_list.inl`), and each
// wrapper either queues its call - its arguments by value, any memory it reads
// COPIED - or, when it returns something or writes through a pointer, queues
// it and waits for it (the queue before it drained). Every call is made by ONE
// thread, in the order the game made them. vitaGL keeps no thread of its own
// (its THREAD_SAFE check is compiled out).
//
// ON unless `OMK_GL_RELAY=0` (args.txt), and never with `OMK_GL_COUNT` (the
// counter's state is the game thread's). It starts at the FIRST SWAP: the
// boot's setup - SDL's window, vitaGL's init, the programs - is made where it
// always was. Off, a wrapper is the counter's (`glcount_vita.cpp`).
//
// AT MOST ONE FRAME AHEAD: a swap waits until the render thread has made the
// one before it. A frame that reads the GPU back (a readback, the overlay's
// texture memory, `glFinish`) waits for the queue at that call - the same
// picture, the overlap lost for that frame.
#include "platform/env.h"
#include "platform/glcount.h"
#include "platform/glrelay.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <vitaGL.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <tuple>
#include <type_traits>
#include <string_view>
#include <utility>

namespace {

// ---- the queue: one producer (the game's thread), one consumer ----------
constexpr std::size_t kRingBytes = 8u << 20;    // a city's arrival copies ~7 MB of textures through it
constexpr std::size_t kInlineMax = 2u << 20;    // a larger payload is waited for, not copied
constexpr std::size_t kAlign = 16;
constexpr int kTickUs = 20;                     // a waiting side's sleep

using Run = void (*)(unsigned char* body);
struct alignas(16) Rec { Run run; std::uint32_t size; };   // run null: the ring's wrap
static_assert(sizeof(Rec) == kAlign, "a record header is one alignment unit");

unsigned char* g_ring = nullptr;
std::atomic<std::size_t> g_head{0};   // bytes consumed, ever
std::atomic<std::size_t> g_tail{0};   // bytes produced, ever
bool g_on = false;                    // the relay runs (the game's thread's to read)
// THE GAME THREAD's stack, so a wrapper knows its caller: vitaGL CALLS ITS OWN
// GL ENTRIES across its objects (glCopyTexSubImage2D -> glReadPixels...), and
// the linker wraps those references too. A call from any other thread - the
// render thread inside vitaGL, its garbage collector - goes straight through:
// queued, it would be a second producer on the queue and run out of its turn
// (the console's first run, 2026-12-18: a record at an odd address, and the
// picture upside down - an internal viewport made after the frame's)
std::uintptr_t g_mainLo = 0, g_mainHi = 0;
inline bool relayed() {
    if (!g_on) return false;
    const char probe = 0;
    const auto at = reinterpret_cast<std::uintptr_t>(&probe);
    return at >= g_mainLo && at < g_mainHi;
}
bool g_asked = false, g_refused = false;
std::atomic<std::uint32_t> g_swapsDone{0};
std::atomic<std::uint32_t> g_busyUs{0}, g_swapCallUs{0};   // the render thread's: in its calls, in the swap's
std::uint32_t g_swapsQueued = 0;
GLint g_unpackAlign = 4;

// what the log says every 300 frames: the waits the game's thread made
struct Stats { long syncs = 0, fullWaits = 0; std::uint32_t syncUs = 0, swapUs = 0, fullUs = 0; } g_stats;

constexpr std::size_t up(std::size_t n) { return (n + kAlign - 1) & ~(kAlign - 1); }
std::uint32_t nowUs() { return sceKernelGetProcessTimeLow(); }

// room for a record of `n` bytes (its header included) at the ring's tail,
// past its end wrapped to the start -> its body
unsigned char* alloc(std::size_t bodyBytes, Run run) {
    const std::size_t n = up(sizeof(Rec) + bodyBytes);
    std::size_t tail = g_tail.load(std::memory_order_relaxed);
    std::size_t pos = tail % kRingBytes;
    const std::size_t pad = pos + n > kRingBytes ? kRingBytes - pos : 0;
    if (kRingBytes - (tail - g_head.load(std::memory_order_acquire)) < pad + n) {
        const std::uint32_t t0 = nowUs();
        ++g_stats.fullWaits;
        while (kRingBytes - (tail - g_head.load(std::memory_order_acquire)) < pad + n) sceKernelDelayThread(kTickUs);
        g_stats.fullUs += nowUs() - t0;
    }
    if (pad) {
        auto* w = reinterpret_cast<Rec*>(g_ring + pos);
        w->run = nullptr;
        w->size = static_cast<std::uint32_t>(pad);
        tail += pad;
        g_tail.store(tail, std::memory_order_release);
        pos = 0;
    }
    auto* r = reinterpret_cast<Rec*>(g_ring + pos);   // (pos stays a multiple of kAlign: every size is)
    r->run = run;
    r->size = static_cast<std::uint32_t>(n);
    return g_ring + pos + sizeof(Rec);
}
void commit() {
    const std::size_t tail = g_tail.load(std::memory_order_relaxed);
    const auto* r = reinterpret_cast<const Rec*>(g_ring + tail % kRingBytes);
    g_tail.store(tail + r->size, std::memory_order_release);
}

int renderMain(SceSize, void*) {
    for (;;) {
        const std::size_t head = g_head.load(std::memory_order_relaxed);
        if (head == g_tail.load(std::memory_order_acquire)) { sceKernelDelayThread(kTickUs); continue; }
        auto* r = reinterpret_cast<Rec*>(g_ring + head % kRingBytes);
        const std::uint32_t t0 = nowUs();
        if (r->run) r->run(g_ring + head % kRingBytes + sizeof(Rec));
        const std::uint32_t dt = nowUs() - t0;
        g_busyUs.fetch_add(dt, std::memory_order_relaxed);
        omk::glRelay().busyUs.fetch_add(dt, std::memory_order_relaxed);
        g_head.store(head + r->size, std::memory_order_release);
    }
    return 0;
}

// ---- the three ways across --------------------------------------------
template <auto Real, typename... A>
void runAsync(unsigned char* b) {
    auto* t = reinterpret_cast<std::tuple<A...>*>(b);
    std::apply(Real, *t);
    t->~tuple();
}
template <auto Real, typename... A>
void async(A... a) {
    new (alloc(sizeof(std::tuple<A...>), &runAsync<Real, A...>)) std::tuple<A...>(a...);
    commit();
}

template <typename R, typename... A>
struct SyncBox {
    std::tuple<A...> args;
    std::conditional_t<std::is_void_v<R>, char, R> ret{};
    std::atomic<bool> done{false};
};
template <auto Real, typename R, typename... A>
void runSync(unsigned char* b) {
    auto* box = *reinterpret_cast<SyncBox<R, A...>**>(b);
    if constexpr (std::is_void_v<R>) std::apply(Real, box->args);
    else box->ret = std::apply(Real, box->args);
    box->done.store(true, std::memory_order_release);
}
template <auto Real, typename R, typename... A>
R sync(A... a) {
    SyncBox<R, A...> box{std::tuple<A...>(a...)};
    *reinterpret_cast<SyncBox<R, A...>**>(alloc(sizeof(void*), &runSync<Real, R, A...>)) = &box;
    commit();
    const std::uint32_t t0 = nowUs();
    while (!box.done.load(std::memory_order_acquire)) sceKernelDelayThread(kTickUs);
    ++g_stats.syncs;
    g_stats.syncUs += nowUs() - t0;
    omk::glRelay().syncs.fetch_add(1, std::memory_order_relaxed);
    omk::glRelay().syncUs.fetch_add(nowUs() - t0, std::memory_order_relaxed);
    if constexpr (!std::is_void_v<R>) return box.ret;
}

// the queue made to its end, the render thread idle after it
void noop() {}
void drain() { sync<&noop, void>(); }

// a call whose arguments `Args` are followed by `n` bytes copied from `data`:
// `run(args, payload)` on the render thread - or, past `kInlineMax`, the
// queue drained and the call made HERE with the caller's own bytes (the
// render thread idle: one thread at a time in vitaGL all the same)
template <typename Args, void (*Call)(const Args&, const void*)>
void runCopied(unsigned char* b) { Call(*reinterpret_cast<const Args*>(b), b + up(sizeof(Args))); }
template <typename Args, void (*Call)(const Args&, const void*)>
void copied(const Args& args, const void* data, std::size_t n) {
    if (n > kInlineMax) {
        drain();
        Call(args, data);
        return;
    }
    unsigned char* b = alloc(up(sizeof(Args)) + n, &runCopied<Args, Call>);
    std::memcpy(b, &args, sizeof args);
    if (n) std::memcpy(b + up(sizeof(Args)), data, n);
    commit();
}

// ---- off: the counter's own wrapper (`glcount_vita.cpp`) ---------------
struct Timed {
    omk::GlCall kind;
    bool on;
    explicit Timed(omk::GlCall k) : kind(k), on(omk::glCount().enter(k)) {}
    ~Timed() { if (on) omk::glCount().leave(kind); }
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;
};
template <typename F, typename... A>
auto direct(bool draw, F f, A... a) {
    if (!omk::glCount().on()) return f(a...);
    if (draw) omk::glCount().draw();
    const Timed t(omk::GlCall::Gl);
    return f(a...);
}

void start() {
    g_asked = true;
    // ON BY DEFAULT (the reader, 2026-12-19: the remaster's effects will load the
    // game thread more than the original mode the first bench measured);
    // `OMK_GL_RELAY=0` keeps the calls on the game's thread
    if (const char* e = omk::envStr("OMK_GL_RELAY"); e && *e == '0') return;
    if (omk::envOn("OMK_GL_COUNT")) {
        g_refused = true;
        std::printf("gl relay: refused - OMK_GL_COUNT times the calls on the game's thread\n");
        return;
    }
    {
        SceKernelThreadInfo info{};
        info.size = sizeof info;
        if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &info) < 0 || !info.stack) {
            std::printf("gl relay: the game thread's stack not read - the GL calls stay on it\n");
            return;
        }
        g_mainLo = reinterpret_cast<std::uintptr_t>(info.stack);
        g_mainHi = g_mainLo + static_cast<std::uintptr_t>(info.stackSize);
    }
    g_ring = static_cast<unsigned char*>(::operator new(kRingBytes, std::align_val_t{kAlign}, std::nothrow));
    const SceUID t = g_ring ? sceKernelCreateThread("omk_render", renderMain, 0x10000100, 256 * 1024, 0, 0, nullptr) : -1;
    if (t < 0 || sceKernelStartThread(t, 0, nullptr) < 0) {
        std::printf("gl relay: no render thread (0x%08X) - the GL calls stay on the game's thread\n",
                    static_cast<unsigned>(t));
        return;
    }
    g_on = true;
    omk::glRelay().on = true;
    std::printf("gl relay: ON - the GL calls queued and made on a thread of their own (%u MB queue)\n",
                static_cast<unsigned>(kRingBytes >> 20));
}

// bytes of a `w x h` image in `format` / `type` as GL reads it (rows to the
// unpack alignment, the last row unpadded); 0: a combination not known here
std::size_t imageBytes(GLsizei w, GLsizei h, GLenum format, GLenum type) {
    if (w <= 0 || h <= 0) return 0;
    int bpp = 0;
    if (type == GL_UNSIGNED_BYTE)
        bpp = format == GL_RGBA ? 4 : format == GL_RGB ? 3 : format == GL_LUMINANCE_ALPHA ? 2
            : format == GL_LUMINANCE || format == GL_ALPHA || format == GL_RED ? 1 : 0;
    else if (type == GL_UNSIGNED_SHORT_5_6_5 || type == GL_UNSIGNED_SHORT_4_4_4_4 ||
             type == GL_UNSIGNED_SHORT_5_5_5_1 || type == GL_UNSIGNED_SHORT)
        bpp = 2;
    if (!bpp) return 0;
    const std::size_t row = static_cast<std::size_t>(w) * bpp;
    const std::size_t a = static_cast<std::size_t>(g_unpackAlign > 0 ? g_unpackAlign : 1);
    return ((row + a - 1) / a * a) * static_cast<std::size_t>(h - 1) + row;
}

}  // namespace

// ---- the wrappers -------------------------------------------------------
// `direct(draw, f, a, b)` from ARGS = `(a, b)`: OMK_LIST turns it into `, a, b`
// (and `()` into nothing)
#define OMK_LIST(...) __VA_OPT__(, ) __VA_ARGS__
#define OMK_RELAY(KIND, RET, NAME, PARAMS, ARGS) OMK_RELAY_##KIND(RET, NAME, PARAMS, ARGS)
#define OMK_RELAY_HEAD(RET, NAME, PARAMS)                                                  \
    extern "C" RET __real_##NAME PARAMS;                                                   \
    extern "C" RET __wrap_##NAME PARAMS;                                                   \
    static_assert(std::is_same_v<decltype(__real_##NAME), decltype(NAME)>, #NAME);
#define OMK_RELAY_A(RET, NAME, PARAMS, ARGS)                                               \
    OMK_RELAY_HEAD(RET, NAME, PARAMS)                                                      \
    extern "C" RET __wrap_##NAME PARAMS {                                                  \
        if (!relayed()) return direct(std::string_view(#NAME) == "glDrawArrays", __real_##NAME OMK_LIST ARGS); \
        async<&__real_##NAME> ARGS;                                                        \
    }
#define OMK_RELAY_S(RET, NAME, PARAMS, ARGS)                                               \
    OMK_RELAY_HEAD(RET, NAME, PARAMS)                                                      \
    extern "C" RET __wrap_##NAME PARAMS {                                                  \
        if (!relayed()) return direct(false, __real_##NAME OMK_LIST ARGS);                      \
        return sync<&__real_##NAME, RET> ARGS;                                             \
    }
#define OMK_RELAY_P(RET, NAME, PARAMS, ARGS) OMK_RELAY_HEAD(RET, NAME, PARAMS)
#include "glrelay_list.inl"

// ---- THE CALLS WHOSE MEMORY IS COPIED (`P`) -------------------------------
// Each: off, the plain call; on, its arguments and the bytes it reads queued
// (or, past `kInlineMax` or of a size not known, waited for)
namespace {
struct BufArgs { GLenum target; GLsizei size; GLenum usage; };
void callBufferData(const BufArgs& a, const void* d) { __real_glBufferData(a.target, a.size, d, a.usage); }
struct SubArgs { GLenum target; GLintptr offset; GLsizeiptr size; };
void callBufferSubData(const SubArgs& a, const void* d) { __real_glBufferSubData(a.target, a.offset, a.size, d); }
struct TexArgs { GLenum target; GLint level, internalFormat; GLsizei w, h; GLint border; GLenum format, type; GLint align; };
void callTexImage(const TexArgs& a, const void* d) {
    if (a.align != 4) __real_glPixelStorei(GL_UNPACK_ALIGNMENT, a.align);
    __real_glTexImage2D(a.target, a.level, a.internalFormat, a.w, a.h, a.border, a.format, a.type, d);
    if (a.align != 4) __real_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}
struct TexSubArgs { GLenum target; GLint level, x, y; GLsizei w, h; GLenum format, type; GLint align; };
void callTexSubImage(const TexSubArgs& a, const void* d) {
    if (a.align != 4) __real_glPixelStorei(GL_UNPACK_ALIGNMENT, a.align);
    __real_glTexSubImage2D(a.target, a.level, a.x, a.y, a.w, a.h, a.format, a.type, d);
    if (a.align != 4) __real_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}
struct CompArgs { GLenum target; GLint level; GLenum internalFormat; GLsizei w, h; GLint border; GLsizei size; };
void callCompressed(const CompArgs& a, const void* d) {
    __real_glCompressedTexImage2D(a.target, a.level, a.internalFormat, a.w, a.h, a.border, a.size, d);
}
struct UniArgs { GLint location; GLsizei count; GLboolean transpose; };
void callUniform4fv(const UniArgs& a, const void* d) { __real_glUniform4fv(a.location, a.count, static_cast<const GLfloat*>(d)); }
void callUniformMatrix4fv(const UniArgs& a, const void* d) {
    __real_glUniformMatrix4fv(a.location, a.count, a.transpose, static_cast<const GLfloat*>(d));
}
struct DelArgs { GLsizei n; };
void callDeleteBuffers(const DelArgs& a, const void* d) { __real_glDeleteBuffers(a.n, static_cast<const GLuint*>(d)); }
void callDeleteTextures(const DelArgs& a, const void* d) { __real_glDeleteTextures(a.n, static_cast<const GLuint*>(d)); }
void callDeleteFramebuffers(const DelArgs& a, const void* d) { __real_glDeleteFramebuffers(a.n, static_cast<const GLuint*>(d)); }
void callDeleteRenderbuffers(const DelArgs& a, const void* d) { __real_glDeleteRenderbuffers(a.n, static_cast<const GLuint*>(d)); }
struct WriteArgs { GLenum target; std::size_t offset, size; };
void callBufferWrite(const WriteArgs& a, const void* d) {
    if (void* base = __real_glMapBuffer(a.target, GL_WRITE_ONLY)) {
        std::memcpy(static_cast<unsigned char*>(base) + a.offset, d, a.size);
        __real_glUnmapBuffer(a.target);
    } else {
        __real_glBufferSubData(a.target, static_cast<GLintptr>(a.offset), static_cast<GLsizeiptr>(a.size), d);
    }
}
struct SwapArgs { GLboolean dialog; };
void callSwap(const SwapArgs& a, const void*) {
    const std::uint32_t t0 = nowUs();
    __real_vglSwapBuffers(a.dialog);
    const std::uint32_t dt = nowUs() - t0;
    g_swapCallUs.fetch_add(dt, std::memory_order_relaxed);
    omk::glRelay().swapUs.fetch_add(dt, std::memory_order_relaxed);
    omk::glRelay().frames.fetch_add(1, std::memory_order_relaxed);
    g_swapsDone.fetch_add(1, std::memory_order_release);
}
}  // namespace

extern "C" void __wrap_glBufferData(GLenum target, GLsizei size, const GLvoid* data, GLenum usage) {
    if (!relayed()) return direct(false, __real_glBufferData, target, size, data, usage);
    if (!data || size <= 0) return async<&__real_glBufferData>(target, size, data, usage);   // (null stays null)
    copied<BufArgs, callBufferData>({target, size, usage}, data, static_cast<std::size_t>(size));
}
extern "C" void __wrap_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) {
    if (!relayed()) return direct(false, __real_glBufferSubData, target, offset, size, data);
    if (!data || size <= 0) return;
    copied<SubArgs, callBufferSubData>({target, offset, size}, data, static_cast<std::size_t>(size));
}
extern "C" void __wrap_glTexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height,
                                    GLint border, GLenum format, GLenum type, const GLvoid* data) {
    if (!relayed()) return direct(false, __real_glTexImage2D, target, level, internalFormat, width, height, border, format, type, data);
    if (!data) return async<&__real_glTexImage2D>(target, level, internalFormat, width, height, border, format, type, data);
    const std::size_t n = imageBytes(width, height, format, type);
    if (n == 0) {   // a format not measured here: made in its turn, here
        drain();
        return callTexImage({target, level, internalFormat, width, height, border, format, type, g_unpackAlign}, data);
    }
    copied<TexArgs, callTexImage>({target, level, internalFormat, width, height, border, format, type, g_unpackAlign}, data, n);
}
extern "C" void __wrap_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
                                       GLsizei height, GLenum format, GLenum type, const GLvoid* pixels) {
    if (!relayed()) return direct(false, __real_glTexSubImage2D, target, level, xoffset, yoffset, width, height, format, type, pixels);
    const std::size_t n = imageBytes(width, height, format, type);
    if (n == 0 || !pixels) {
        drain();
        return callTexSubImage({target, level, xoffset, yoffset, width, height, format, type, g_unpackAlign}, pixels);
    }
    copied<TexSubArgs, callTexSubImage>({target, level, xoffset, yoffset, width, height, format, type, g_unpackAlign}, pixels, n);
}
extern "C" void __wrap_glCompressedTexImage2D(GLenum target, GLint level, GLenum internalFormat, GLsizei width,
                                              GLsizei height, GLint border, GLsizei imageSize, const void* data) {
    if (!relayed()) return direct(false, __real_glCompressedTexImage2D, target, level, internalFormat, width, height, border, imageSize, data);
    if (!data || imageSize <= 0)
        return async<&__real_glCompressedTexImage2D>(target, level, internalFormat, width, height, border, imageSize, data);
    copied<CompArgs, callCompressed>({target, level, internalFormat, width, height, border, imageSize}, data,
                                     static_cast<std::size_t>(imageSize));
}
extern "C" void __wrap_glUniform4fv(GLint location, GLsizei count, const GLfloat* value) {
    if (!relayed()) return direct(false, __real_glUniform4fv, location, count, value);
    copied<UniArgs, callUniform4fv>({location, count, GL_FALSE}, value, count > 0 ? 16u * static_cast<std::size_t>(count) : 0);
}
extern "C" void __wrap_glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    if (!relayed()) return direct(false, __real_glUniformMatrix4fv, location, count, transpose, value);
    copied<UniArgs, callUniformMatrix4fv>({location, count, transpose}, value,
                                          count > 0 ? 64u * static_cast<std::size_t>(count) : 0);
}
#define OMK_RELAY_DELETE(NAME, CALL)                                                       \
    extern "C" void __wrap_##NAME(GLsizei n, const GLuint* ids) {                          \
        if (!relayed()) return direct(false, __real_##NAME, n, ids);                            \
        copied<DelArgs, CALL>({n}, ids, n > 0 ? sizeof(GLuint) * static_cast<std::size_t>(n) : 0); \
    }
OMK_RELAY_DELETE(glDeleteBuffers, callDeleteBuffers)
OMK_RELAY_DELETE(glDeleteTextures, callDeleteTextures)
OMK_RELAY_DELETE(glDeleteFramebuffers, callDeleteFramebuffers)
OMK_RELAY_DELETE(glDeleteRenderbuffers, callDeleteRenderbuffers)
extern "C" void __wrap_glPixelStorei(GLenum pname, GLint param) {
    // the unpack alignment, kept HERE: a copied image's rows are measured by
    // it (and its call carries it - the render thread's own is left at 4)
    if (pname == GL_UNPACK_ALIGNMENT && (!g_on || relayed())) g_unpackAlign = param;
    if (!relayed()) return direct(false, __real_glPixelStorei, pname, param);
    if (pname != GL_UNPACK_ALIGNMENT) async<&__real_glPixelStorei>(pname, param);
}
extern "C" void __wrap_vglSwapBuffers(GLboolean has_commondialog) {
    if (!g_on) {
        direct(false, __real_vglSwapBuffers, has_commondialog);
        if (!g_asked) start();
        return;
    }
    if (!relayed()) return direct(false, __real_vglSwapBuffers, has_commondialog);
    // one frame ahead at most: the swap before this one made
    const std::uint32_t t0 = nowUs();
    while (g_swapsQueued - g_swapsDone.load(std::memory_order_acquire) >= 1) sceKernelDelayThread(kTickUs);
    g_stats.swapUs += nowUs() - t0;
    omk::glRelay().waitSwapUs.fetch_add(nowUs() - t0, std::memory_order_relaxed);
    ++g_swapsQueued;
    copied<SwapArgs, callSwap>({has_commondialog}, nullptr, 0);
    if (g_swapsQueued % 300 == 0) {
        // the render thread's frame: its calls, the swap's own (the
        // display's wait in it) apart - under 16.7 ms for 60 fps, as the
        // game thread's own work must be
        const double busy = g_busyUs.exchange(0) / 300e3, swap = g_swapCallUs.exchange(0) / 300e3;
        std::printf("gl relay: over 300 frames, a frame - the render thread %.2f ms in its calls (%.2f of them the "
                    "swap's); the game's thread %.2f ms waiting for the swap before, %.1f calls waited for "
                    "(%.2f ms), %.2f ms waiting for room in the queue (%ld times)\n",
                    busy, swap, g_stats.swapUs / 300e3, g_stats.syncs / 300.0, g_stats.syncUs / 300e3,
                    g_stats.fullUs / 300e3, g_stats.fullWaits);
        g_stats = Stats{};
    }
}

// THE SMALL WRITE INTO THE BOUND ARRAY BUFFER (`glesrender.cpp`'s
// `patchArrayBuffer`, the stream's ring): mapped, written and unmapped as one
// call, on the render thread in its turn - its bytes copied here
extern "C" void omkVitaBufferWrite(unsigned target, std::size_t offset, std::size_t size, const void* data) {
    if (!relayed()) {
        if (void* base = __real_glMapBuffer(target, GL_WRITE_ONLY)) {
            std::memcpy(static_cast<unsigned char*>(base) + offset, data, size);
            __real_glUnmapBuffer(target);
        } else {
            __real_glBufferSubData(target, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(size), data);
        }
        return;
    }
    copied<WriteArgs, callBufferWrite>({target, offset, size}, data, size);
}
