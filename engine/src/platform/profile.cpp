// SPDX-License-Identifier: GPL-3.0-or-later
// The profiler's probes - see profile.h.
#include "platform/profile.h"

#if OMK_PROFILE

#include "platform/datafs.h"
#include "platform/threads.h"
#include "platform/sync.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>
#include <unordered_map>
#include <vector>
#if OMK_THREADS
#  include <atomic>
#  include <type_traits>
#endif

// ---- THE MEMORY COUNTERS (step 4) -------------------------------------------
//
// Outside `omk::prof` so `operator new` below can reach them with nothing
// constructed: every one is constant-initialised (it runs before `main`).
namespace omk::prof::mem {

constexpr int kTags = 128;
#if OMK_THREADS
// The widest integer the CPU updates atomically on its own: 64 bits where
// that is lock-free (arm64, x86-64, the Vita's and 3DS's ARM with `ldrexd`),
// 32 on 32-bit PowerPC, which has no 8-byte atomic - GCC then calls
// libatomic, which the Tiger cross-toolchain does not ship, and the link
// failed. Every counter here is LIVE memory, bounded by the address space,
// so 32 bits hold it on a 32-bit CPU.
using CountValue = std::conditional_t<std::atomic<long long>::is_always_lock_free, long long, long>;
using Count = std::atomic<CountValue>;
// THE CATEGORY IS THE MAIN THREAD'S ALONE: a worker's blocks are counted as
// "worker threads" and its scopes swap nothing (`memTagSwap`). It was a
// `thread_local` elsewhere and this on the Vita, whose `thread_local` is one
// copy for every thread; the reader's rule of 2026-12-18 keeps C++'s threading
// inside the thread layer (`platform/sync.h`), and a per-thread slot cannot
// serve an allocator hook every short job's thread calls - so this everywhere.
int t_tag = 0;
const omk::ThreadId g_main = omk::thisThread();   // static init runs on main
#else
using Count = long long;
int t_tag = 0;
#endif
omk::Mutex g_tagLock;
Count g_live[kTags] = {};
Count g_blocks[kTags] = {};
Count g_total{0}, g_peak{0}, g_framePeak{0}, g_totalBlocks{0};
const char* g_names[kTags] = {"untagged"};
int g_count = 1;

inline void raise(Count& peak, long long v) {
#if OMK_THREADS
    CountValue cur = peak.load(std::memory_order_relaxed);
    const CountValue want = static_cast<CountValue>(v);
    while (want > cur && !peak.compare_exchange_weak(cur, want, std::memory_order_relaxed)) {}
#else
    if (v > peak) peak = v;
#endif
}

inline void account(int tag, long long bytes, long blocks) {
    g_live[tag] += bytes;
    g_blocks[tag] += blocks;
    const long long now = (g_total += bytes);
    g_totalBlocks += blocks;
    if (bytes > 0) { raise(g_peak, now); raise(g_framePeak, now); }
}

// The header before every block: its size, its category and the code that
// allocated it (the SITE - `todo/ram-vs-original.md` 1), 32 bytes so the block
// keeps `malloc`'s alignment.
struct Header { std::size_t size; std::uint32_t site; std::uint32_t tag; std::uint32_t magic; };
constexpr std::size_t kHeader = 32;
static_assert(sizeof(Header) <= kHeader, "the header fits its 32 bytes");

// THE SITES: live bytes and blocks per allocating return address, in a FIXED
// open-addressed table - nothing here may allocate, since this runs inside
// `operator new`. A full table files the rest under one overflow entry.
#if defined(macintosh)
// on classic Mac OS the table is in the image's data, inside the very
// partition being measured: 4096 sites, 96 KB
constexpr std::size_t kSites = 1 << 12;
#else
constexpr std::size_t kSites = 1 << 15;
#endif
// A site is a short CALL CHAIN, not one address: the code that calls `new` is
// most often a container's own (`vector::__append`), one level below the code
// that owns the data, and the linker folds identical template code into one
// symbol. Four return addresses, by the frame-pointer chain where the
// platform keeps one (macOS on arm64 and x86-64 does); one elsewhere.
constexpr int kDepth = 4;
struct Site { const void* at[kDepth]; long long bytes; long blocks; };
Site g_sites[kSites] = {};
std::size_t g_sitesUsed = 0;
#if OMK_THREADS
std::atomic_flag g_siteLock = ATOMIC_FLAG_INIT;
struct SiteLock {
    SiteLock() { while (g_siteLock.test_and_set(std::memory_order_acquire)) {} }
    ~SiteLock() { g_siteLock.clear(std::memory_order_release); }
};
#else
struct SiteLock {
    SiteLock() {}     // user-provided: a guard nothing reads is not "unused"
    ~SiteLock() {}
};
#endif

struct Chain { const void* at[kDepth]; };

// -> the site's index in `g_sites` (the header keeps it, so a free finds its
// row without the chain); the last row is the overflow
std::uint32_t siteOf(const Chain& c) {
    std::uintptr_t h = 0;
    for (const void* a : c.at) h = (h ^ reinterpret_cast<std::uintptr_t>(a)) * 0x9E3779B97F4A7C15ull;
    for (std::size_t i = 0; i < kSites - 1; ++i) {
        const std::size_t k = (h + i) & (kSites - 2);       // the last row stays the overflow
        Site& s = g_sites[k];
        bool same = s.at[0] != nullptr;
        for (int d = 0; same && d < kDepth; ++d) same = s.at[d] == c.at[d];
        if (same) return static_cast<std::uint32_t>(k);
        if (!s.at[0]) {
            if (g_sitesUsed + 1 >= kSites / 2) break;      // keep probes short
            for (int d = 0; d < kDepth; ++d) s.at[d] = c.at[d];
            ++g_sitesUsed;
            return static_cast<std::uint32_t>(k);
        }
    }
    return static_cast<std::uint32_t>(kSites - 1);
}

std::uint32_t siteAccount(const Chain& c, long long bytes, long blocks) {
    SiteLock lk;
    const std::uint32_t k = siteOf(c);
    g_sites[k].bytes += bytes;
    g_sites[k].blocks += blocks;
    return k;
}

void siteRelease(std::uint32_t k, long long bytes) {
    if (k >= kSites) return;
    SiteLock lk;
    g_sites[k].bytes -= bytes;
    g_sites[k].blocks -= 1;
}

// The chain: `first` is `operator new`'s own return address; the frames above
// it by the frame pointers, checked to climb the stack, where the platform
// keeps them.
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__x86_64__))
__attribute__((always_inline)) inline Chain chainFrom(const void* first, void* const* fp) {
    Chain c{};
    c.at[0] = first;
    // Up from `counted`'s own frame: each record is {the caller's frame, the
    // return address into it}. Find the record whose return address is
    // `first` - wherever it is, so a tail call from `operator new` into
    // `counted` (no frame of its own) changes nothing - and take the ones
    // above it.
    void* const* f = fp;
    bool found = false;
    int d = 1;
    for (int guard = 0; f && guard < 8 + kDepth && d < kDepth; ++guard) {
        const void* ra = f[1];
        if (found) c.at[d++] = ra;
        else if (ra == first) found = true;
        void* const* up = static_cast<void* const*>(f[0]);
        if (up <= f || reinterpret_cast<std::uintptr_t>(up) - reinterpret_cast<std::uintptr_t>(f) > (1u << 24)) break;
        f = up;
    }
    return c;
}
#else
inline Chain chainFrom(const void* first, void* const*) { Chain c{}; c.at[0] = first; return c; }
#endif
constexpr std::uint32_t kMagic = 0x4F4D4B6Du;   // "OMKm"
// ...and THE HEAP CHECK's: a GUARDED block's magic, the guard after its bytes,
// the live guarded blocks in an open-addressed table malloc'd at the enable
// (nothing here may call `new`), a removed one a tombstone
constexpr std::uint32_t kMagicGuarded = 0x4F4D4B67u;   // "OMKg"
constexpr std::uint64_t kTailGuard = 0x7A11C0DE5AFE7A11ull;
constexpr std::size_t kGuardBytes = 8;
std::atomic<bool> g_guarding{false};
void** g_guarded = nullptr;
std::size_t g_guardedCap = 0;
void* const kTomb = reinterpret_cast<void*>(1);
std::atomic_flag g_guardLock = ATOMIC_FLAG_INIT;
struct GuardLock {
    GuardLock() { while (g_guardLock.test_and_set(std::memory_order_acquire)) {} }
    ~GuardLock() { g_guardLock.clear(std::memory_order_release); }
};
std::size_t guardSlot(const void* p) {
    return static_cast<std::size_t>((reinterpret_cast<std::uintptr_t>(p) >> 4) * 0x9E3779B97F4A7C15ull) & (g_guardedCap - 1);
}
void guardAdd(void* p) {
    GuardLock lk;
    for (std::size_t i = guardSlot(p), n = 0; n < g_guardedCap; i = (i + 1) & (g_guardedCap - 1), ++n)
        if (!g_guarded[i] || g_guarded[i] == kTomb) { g_guarded[i] = p; return; }
}
void guardRemove(void* p) {
    GuardLock lk;
    for (std::size_t i = guardSlot(p), n = 0; n < g_guardedCap && g_guarded[i]; i = (i + 1) & (g_guardedCap - 1), ++n)
        if (g_guarded[i] == p) { g_guarded[i] = kTomb; return; }
}

int workersTag();

#if defined(__3DS__)
// THE 3DS HAS NO FRAME CHAIN to walk (the build omits frame pointers), so a
// refused allocation prints the stack's CODE WORDS instead - every word near
// the top of the stack that is a RETURN ADDRESS into the program: inside
// `__start__` .. `__exidx_start` (devkitARM's 3dsx.ld) with a call - ARM `BL`
// or `BLX`, or Thumb's - just before it. Stale ones from calls already
// returned come too, so read them as candidates, nearest first; the line
// before carries the SITE, which `arm-none-eabi-addr2line -i -f -C -e
// omk_play.elf` resolves through its inline chain (proved in Azahar with a
// forced refusal: the site gave `main` at the very line).
// For a fault too rare to reproduce on demand (once in seventeen runs).
extern "C" char __start__[], __exidx_start[];
__attribute__((noinline)) void printStackCode() {
    volatile int probe = 0;
    const auto* sp = reinterpret_cast<const std::uintptr_t*>(const_cast<int*>(&probe));
    const auto lo = reinterpret_cast<std::uintptr_t>(__start__);
    const auto hi = reinterpret_cast<std::uintptr_t>(__exidx_start);
    std::printf("new: return addresses on the stack (addr2line -i -f -C -e omk_play.elf):");
    int shown = 0;
    for (int i = 0; i < 1024 && shown < 32; ++i) {
        const std::uintptr_t w = sp[i];
        if (w < lo + 4 || w >= hi) continue;
        bool call = false;
        if (w & 1) {                        // Thumb: BL/BLX imm (32-bit) or BLX reg (16-bit)
            const auto* h = reinterpret_cast<const std::uint16_t*>(w - 1);
            call = ((h[-2] & 0xF800u) == 0xF000u && (h[-1] & 0xC000u) == 0xC000u) ||
                   (h[-1] & 0xFF87u) == 0x4780u;
        } else if ((w & 3) == 0) {          // ARM: BL, BLX imm, BLX reg
            const std::uint32_t in = reinterpret_cast<const std::uint32_t*>(w)[-1];
            call = (in & 0x0F000000u) == 0x0B000000u || (in & 0xFE000000u) == 0xFA000000u ||
                   (in & 0x0FFFFFF0u) == 0x012FFF30u;
        }
        if (call) { std::printf(" 0x%lx", static_cast<unsigned long>(w)); ++shown; }
    }
    std::printf("\n");
}
#endif

__attribute__((noinline)) void* counted(std::size_t n, const void* site) {
    const bool guard = g_guarding.load(std::memory_order_relaxed);
    auto* p = static_cast<unsigned char*>(std::malloc(n + kHeader + (guard ? kGuardBytes : 0)));
    if (!p) {
        // A REFUSED ALLOCATION SAYS ITS SIZE - the Vita's own `operator new`
        // did (vita_main.cpp, a city load dead at 86 MB of 192); this one
        // takes its place in a profiling build, so it says it too - and
        // WHERE (`operator new`'s return address, for addr2line on the ELF)
        std::printf("new: %lu bytes REFUSED at %p - %ld KB live in %ld counted blocks\n",
                    static_cast<unsigned long>(n), site,
                    static_cast<long>(static_cast<long long>(g_total) / 1024),
                    static_cast<long>(static_cast<long long>(g_totalBlocks)));
#if defined(__3DS__)
        printStackCode();
#endif
        throw std::bad_alloc();
    }
#if OMK_THREADS
    const int tag = omk::thisThread() == g_main ? t_tag : workersTag();
#else
    const int tag = t_tag;
#endif
    auto* h = reinterpret_cast<Header*>(p);
    h->size = n;
    h->tag = static_cast<std::uint32_t>(tag);
    h->magic = guard ? kMagicGuarded : kMagic;
    if (guard) {
        std::memcpy(p + kHeader + n, &kTailGuard, kGuardBytes);
        guardAdd(p);
    }
    account(tag, static_cast<long long>(n), 1);
    h->site = siteAccount(chainFrom(site, static_cast<void* const*>(__builtin_frame_address(0))),
                          static_cast<long long>(n), 1);
    return p + kHeader;
}

void uncounted(void* q) {
    if (!q) return;
    auto* p = static_cast<unsigned char*>(q) - kHeader;
    auto* h = reinterpret_cast<Header*>(p);
    if (h->magic == kMagicGuarded) {
        std::uint64_t tail = 0;
        std::memcpy(&tail, p + kHeader + h->size, kGuardBytes);
        if (tail != kTailGuard) {
            std::printf("heap: CORRUPTED at a free - block %p, %lu bytes, its guard after them overwritten "
                        "(0x%016llx), allocated at %p %p %p %p\n", static_cast<void*>(p + kHeader),
                        static_cast<unsigned long>(h->size), static_cast<unsigned long long>(tail),
                        g_sites[h->site].at[0], g_sites[h->site].at[1], g_sites[h->site].at[2], g_sites[h->site].at[3]);
            std::fflush(stdout);
            std::abort();
        }
        guardRemove(p);
        h->magic = kMagic;   // accounted below as any block
    }
    if (h->magic == kMagic && h->tag < static_cast<std::uint32_t>(kTags)) {
        account(static_cast<int>(h->tag), -static_cast<long long>(h->size), -1);
        siteRelease(h->site, static_cast<long long>(h->size));
    }
    h->magic = 0;
    std::free(p);
}

}  // namespace omk::prof::mem

namespace omk::prof {

void heapCheckEnable() {
    using namespace mem;
    if (g_guarding.load()) return;
    g_guardedCap = std::size_t(1) << 22;   // 4M blocks, 32 MB - malloc'd, not `new`
    g_guarded = static_cast<void**>(std::calloc(g_guardedCap, sizeof(void*)));
    if (!g_guarded) { std::printf("heap: the check's table refused - no check\n"); return; }
    g_guarding.store(true);
    std::printf("heap: CHECKED from here - every new block guarded and listed (OMK_HEAP_CHECK)\n");
}

void heapCheck(const char* where) {
    using namespace mem;
    if (!g_guarding.load(std::memory_order_relaxed)) return;
    GuardLock lk;
    static long checks = 0;
    long blocks = 0;
    for (std::size_t i = 0; i < g_guardedCap; ++i) {
        void* q = g_guarded[i];
        if (!q || q == kTomb) continue;
        ++blocks;
        auto* p = static_cast<unsigned char*>(q);
        const auto* h = reinterpret_cast<const Header*>(p);
        std::uint64_t tail = 0;
        const bool head = h->magic == kMagicGuarded && h->site < kSites;
        if (head) std::memcpy(&tail, p + kHeader + h->size, kGuardBytes);
        if (!head || tail != kTailGuard) {
            std::printf("heap: CORRUPTED, found at '%s' (check %ld) - block %p: %s; ", where, checks,
                        static_cast<void*>(p + kHeader),
                        head ? "its guard AFTER its bytes overwritten" : "its HEADER overwritten (the block before ran over)");
            if (head)
                std::printf("%lu bytes, guard 0x%016llx, allocated at %p %p %p %p\n", static_cast<unsigned long>(h->size),
                            static_cast<unsigned long long>(tail), g_sites[h->site].at[0], g_sites[h->site].at[1],
                            g_sites[h->site].at[2], g_sites[h->site].at[3]);
            else
                std::printf("magic 0x%08x, the header's bytes %016llx %016llx\n", h->magic,
                            static_cast<unsigned long long>(reinterpret_cast<const std::uint64_t*>(p)[0]),
                            static_cast<unsigned long long>(reinterpret_cast<const std::uint64_t*>(p)[1]));
            std::fflush(stdout);
            std::abort();
        }
    }
    if (checks < 3 || checks % 600 == 0)
        std::printf("heap: check %ld at '%s' - %ld guarded blocks whole\n", checks, where, blocks);
    ++checks;
}

}  // namespace omk::prof

// The standard's replaceable allocation functions: defined here, they take
// the place of the library's in every program linking the engine - a
// PROFILING build only (`OMK_PROFILE=0` has none of this file).
void* operator new(std::size_t n) { return omk::prof::mem::counted(n, __builtin_return_address(0)); }
void* operator new[](std::size_t n) { return omk::prof::mem::counted(n, __builtin_return_address(0)); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    try { return omk::prof::mem::counted(n, __builtin_return_address(0)); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
    try { return omk::prof::mem::counted(n, __builtin_return_address(0)); } catch (...) { return nullptr; }
}
void operator delete(void* p) noexcept { omk::prof::mem::uncounted(p); }
void operator delete[](void* p) noexcept { omk::prof::mem::uncounted(p); }
void operator delete(void* p, std::size_t) noexcept { omk::prof::mem::uncounted(p); }
void operator delete[](void* p, std::size_t) noexcept { omk::prof::mem::uncounted(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { omk::prof::mem::uncounted(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { omk::prof::mem::uncounted(p); }

namespace omk::prof {

int memTag(const char* name) {
    using namespace mem;
    omk::ScopedLock lk(g_tagLock);
    for (int i = 0; i < g_count; ++i)
        if (g_names[i] == name || std::strcmp(g_names[i], name) == 0) return i;
    if (g_count >= kTags) return 0;              // full: counted as untagged
    g_names[g_count] = name;
    return g_count++;
}

int memTagSwap(int id) {
#if OMK_THREADS
    if (omk::thisThread() != mem::g_main) return id;   // see mem::t_tag
#endif
    const int prev = mem::t_tag;
    mem::t_tag = id;
    return prev;
}

namespace mem {
int workersTag() {
    static const int id = memTag("worker threads");
    return id;
}
}  // namespace mem

// ---- THE GPU MEMORY (step 5) ------------------------------------------------
namespace {
struct GpuRes { int tag; std::uint64_t bytes; };
struct Gpu {
    omk::Mutex lock;
    std::unordered_map<std::uint64_t, GpuRes> res;
    long long live[mem::kTags] = {};
    long count[mem::kTags] = {};
    long long total = 0;
};
Gpu& gpu() {                              // made on first use, never destroyed
    static Gpu* g = new Gpu;
    return *g;
}
}  // namespace

void gpuAlloc(const char* tag, std::uint64_t key, std::uint64_t bytes) {
    const int id = memTag(tag);
    Gpu& g = gpu();
    omk::ScopedLock lk(g.lock);
    auto it = g.res.find(key);
    if (it != g.res.end()) {              // re-specified: the old storage goes
        g.live[it->second.tag] -= static_cast<long long>(it->second.bytes);
        --g.count[it->second.tag];
        g.total -= static_cast<long long>(it->second.bytes);
        it->second = {id, bytes};
    } else {
        g.res.emplace(key, GpuRes{id, bytes});
    }
    g.live[id] += static_cast<long long>(bytes);
    ++g.count[id];
    g.total += static_cast<long long>(bytes);
}

void gpuFree(std::uint64_t key) {
    Gpu& g = gpu();
    omk::ScopedLock lk(g.lock);
    auto it = g.res.find(key);
    if (it == g.res.end()) return;
    g.live[it->second.tag] -= static_cast<long long>(it->second.bytes);
    --g.count[it->second.tag];
    g.total -= static_cast<long long>(it->second.bytes);
    g.res.erase(it);
}

MemTotals memTotals() {
    MemTotals t;
    t.live = mem::g_total;
    t.peak = mem::g_peak;
    t.blocks = static_cast<long>(mem::g_totalBlocks);
    return t;
}

namespace {

constexpr std::size_t kZones = 16384;     // a frame's zones; past it, counted as dropped
constexpr int kDepth = 64;

struct Rec { const char* name; std::uint64_t t0, t1; std::uint16_t depth, kind; };

struct State {
    std::FILE* file = nullptr;
    Clock clock = nullptr;
    std::uint64_t hz = 1;
    std::uint64_t openedAt = 0;
    long frame = 0;
    std::vector<Rec> zones;             // the frame's, in opening order
    int stack[kDepth] = {};             // indices into `zones`; -1 a dropped zone
    int sp = 0;
    std::uint32_t dropped = 0;
    std::unordered_map<const char*, std::uint32_t> names;
    std::vector<unsigned char> out;
    omk::ThreadId owner;
    // the control (step 3)
    std::string base;                   // the capture's path, the three files beside it
    long seenSeq = -1;
    bool paused = false;
    long steps = 0;                     // frames owed while paused
    bool snapOwed = false;
    long snaps = 0;
    std::string told;                   // the last state written
    bool toldPaused = false;            // ...what it said, apart from the frame
    long toldSnaps = -1;
    long toldFrame = -1000000;
    long ctlFrame = -1000000;   // the last frame the control file was looked for
    int tagsWritten = 0;                // TAG chunks already in the capture
    // the windows (step 8)
    double windowSec = 0;               // 0: a FRAME chunk a frame
    bool inWin = false, splitOwed = false;
    std::uint64_t winT0 = 0;            // the first frame's start (ticks)
    long winFirst = 0, winLast = 0;
    std::vector<std::uint32_t> winDurs;
    struct Agg { std::uint64_t total = 0, self = 0; std::uint32_t calls = 0; std::uint16_t kind = 0; };
    std::unordered_map<const char*, Agg> agg;   // by the name's pointer, as `names`
    std::vector<std::int64_t> selfT;    // a frame's self times, per zone (scratch)
    std::vector<int> tree;              // ...and its open zones (scratch)
    long long winPeak = 0;
    std::uint32_t winDropped = 0;
    std::vector<Rec> slow;              // the window's slowest frame, whole
    std::uint64_t slowDur = 0;
    long slowFrame = 0;
    std::uint32_t slowDropped = 0;
    // the A/B
    std::string abName;
    double abSec = 0;
    int abPhase = -1;                   // -1 not started (the switch not offered yet)
    std::uint64_t abT0 = 0;
    bool abMissingTold = false;
    struct Switch { const char* name; AbSet set; void* ctx; };
    std::vector<Switch> switches;
};

State& st() {                            // made on first use, never destroyed
    static State* s = new State;
    return *s;
}

bool g_on = false;

bool mine() {
    return omk::thisThread() == st().owner;   // always, without threads
}

void put8(unsigned v) { st().out.push_back(static_cast<unsigned char>(v)); }
void put16(unsigned v) { put8(v & 0xFF); put8((v >> 8) & 0xFF); }
void put32(std::uint32_t v) { for (int k = 0; k < 4; ++k) put8((v >> (8 * k)) & 0xFF); }
void put64(std::uint64_t v) { for (int k = 0; k < 8; ++k) put8(static_cast<unsigned>((v >> (8 * k)) & 0xFF)); }

std::uint32_t us(std::uint64_t ticks) {
    return static_cast<std::uint32_t>(static_cast<double>(ticks) * 1e6 / static_cast<double>(st().hz));
}

// A chunk's length is patched in once its payload is written.
std::size_t beginChunk(unsigned type) {
    put8(type);
    const std::size_t at = st().out.size();
    put32(0);
    return at;
}
void endChunk(std::size_t at) {
    auto& o = st().out;
    const auto n = static_cast<std::uint32_t>(o.size() - at - 4);
    for (int k = 0; k < 4; ++k) o[at + static_cast<std::size_t>(k)] = static_cast<unsigned char>((n >> (8 * k)) & 0xFF);
}

std::uint32_t nameId(const char* name) {
    auto& s = st();
    const auto it = s.names.find(name);
    if (it != s.names.end()) return it->second;
    const auto id = static_cast<std::uint32_t>(s.names.size());
    s.names.emplace(name, id);
    const std::size_t at = beginChunk(1);
    put32(id);
    for (const char* p = name; *p; ++p) put8(static_cast<unsigned char>(*p));
    endChunk(at);
    return id;
}

}  // namespace

void setClock(Clock c, std::uint64_t hz) {
    st().clock = c;
    st().hz = hz ? hz : 1;
}

std::uint64_t now() { return st().clock ? st().clock() : 0; }

bool open(const std::string& path) {
    close();
    if (!safeOutputPath(path)) return false;
    State& s = st();
    s.file = std::fopen(hostPath(path).c_str(), "wb");
    if (!s.file) return false;
    s.base = path;
    s.seenSeq = -1;
    s.paused = false;
    s.steps = 0;
    s.snapOwed = false;
    s.snaps = 0;
    s.told.clear();
    s.tagsWritten = 0;
    s.inWin = s.splitOwed = false;
    s.abPhase = -1;
    s.abMissingTold = false;
    // a control file from an earlier run is not a command to this one
    if (std::FILE* c = std::fopen(hostPath(path + ".ctl").c_str(), "r")) {
        long q = -1;
        if (std::fscanf(c, "%ld", &q) == 1) s.seenSeq = q;
        std::fclose(c);
    }
    s.owner = omk::thisThread();
    s.zones.reserve(kZones);
    s.names.clear();
    s.out.clear();
    for (const char* m = "OMKPROF1"; *m; ++m) put8(static_cast<unsigned char>(*m));
    put32(1);
    std::fwrite(s.out.data(), 1, s.out.size(), s.file);
    s.out.clear();
    s.openedAt = now();
    s.sp = 0;
    s.zones.clear();
    g_on = true;
    return true;
}

namespace {
// THE SITE TABLE (chunk 6) - live bytes per allocating return address, with
// the runtime address of one known function (`omk::prof::open`) so the reader
// can find the image's slide and name every site (`omkprof.py --sites`).
void writeSites() {
    State& s = st();
    // reserved BEFORE the lock: growing it inside would call `operator new`,
    // which takes the same lock
    std::vector<mem::Site> live;
    live.reserve(mem::kSites);
    {
        mem::SiteLock lk;
        for (const mem::Site& x : mem::g_sites)
            if (x.at[0] && x.bytes > 0) live.push_back(x);
    }
    const std::size_t at = beginChunk(6);
    put64(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(
        reinterpret_cast<const void*>(static_cast<bool (*)(const std::string&)>(&open)))));
    put32(static_cast<std::uint32_t>(live.size()));
    put32(static_cast<std::uint32_t>(mem::kDepth));
    for (const mem::Site& x : live) {
        for (int d = 0; d < mem::kDepth; ++d)
            put64(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(x.at[d])));
        put64(static_cast<std::uint64_t>(x.bytes));
        put32(static_cast<std::uint32_t>(x.blocks));
    }
    endChunk(at);
    std::fwrite(s.out.data(), 1, s.out.size(), s.file);
    s.out.clear();
}
}  // namespace

namespace { void closeWindow(); }

void close() {
    State& s = st();
    if (s.file && g_on) { closeWindow(); writeSites(); }
    g_on = false;
    if (s.file) { std::fclose(s.file); s.file = nullptr; }
}

bool on() { return g_on; }

bool recording() { return g_on && mine(); }

void enter(const char* name) {
    if (!g_on || !mine()) return;
    State& s = st();
    if (s.sp >= kDepth) { ++s.dropped; return; }
    if (s.zones.size() >= kZones) { s.stack[s.sp++] = -1; ++s.dropped; return; }
    s.stack[s.sp++] = static_cast<int>(s.zones.size());
    s.zones.push_back({name, now(), 0, static_cast<std::uint16_t>(s.sp - 1), 0});
}

void leave() {
    if (!g_on || !mine()) return;
    State& s = st();
    if (s.sp <= 0) return;
    const int i = s.stack[--s.sp];
    if (i >= 0) s.zones[static_cast<std::size_t>(i)].t1 = now();
}

void section(const char* name, std::uint64_t t0, std::uint64_t t1) {
    if (!g_on || !mine()) return;
    State& s = st();
    if (s.zones.size() >= kZones) { ++s.dropped; return; }
    s.zones.push_back({name, t0, t1, 0, 1});
}

void beginFrame(long frame) {
    if (!g_on) return;
    mem::g_framePeak = static_cast<long long>(mem::g_total);   // the frame's own peak from here
    State& s = st();
    s.frame = frame;
    s.zones.clear();
    s.sp = 0;
    s.dropped = 0;
    enter("frame");
}

namespace {

std::uint64_t us64(std::uint64_t ticks) {
    return static_cast<std::uint64_t>(static_cast<double>(ticks) * 1e6 / static_cast<double>(st().hz));
}

// A FRAME chunk: the names first, so the reader meets each before a frame
// uses it
void writeFrame(long frame, const std::vector<Rec>& zones, std::uint32_t dropped) {
    State& s = st();
    const std::uint64_t f0 = zones.front().t0, f1 = zones.front().t1;
    std::vector<std::uint32_t> ids;
    ids.reserve(zones.size());
    for (const Rec& z : zones) ids.push_back(nameId(z.name));
    const std::size_t at = beginChunk(2);
    put32(static_cast<std::uint32_t>(frame));
    put64(us(f0 - s.openedAt));
    put32(us(f1 - f0));
    put32(static_cast<std::uint32_t>(zones.size()));
    put32(dropped);
    for (std::size_t k = 0; k < zones.size(); ++k) {
        const Rec& z = zones[k];
        put32(ids[k]);
        put16(z.depth);
        put16(z.kind);
        put32(us(z.t0 - f0));
        put32(us((z.t1 >= z.t0 ? z.t1 : z.t0) - z.t0));
    }
    endChunk(at);
}

// THE MEMORY now, every category that ever held a block; `peak` the frame's
// (or the window's)
void writeMemory(long frame, long long peak) {
    State& s = st();
    const int n = mem::g_count;
    for (; s.tagsWritten < n; ++s.tagsWritten) {
        const std::size_t t = beginChunk(4);
        put32(static_cast<std::uint32_t>(s.tagsWritten));
        for (const char* p = mem::g_names[s.tagsWritten]; *p; ++p) put8(static_cast<unsigned char>(*p));
        endChunk(t);
    }
    const std::size_t m = beginChunk(3);
    put32(static_cast<std::uint32_t>(frame));
    put64(static_cast<std::uint64_t>(static_cast<long long>(mem::g_total)));
    put64(static_cast<std::uint64_t>(peak));
    put32(static_cast<std::uint32_t>(static_cast<long long>(mem::g_totalBlocks)));
    int used = 0;
    for (int i = 0; i < n; ++i)
        if (static_cast<long long>(mem::g_blocks[i]) != 0) ++used;
    put32(static_cast<std::uint32_t>(used));
    for (int i = 0; i < n; ++i) {
        const long long b = mem::g_blocks[i];
        if (b == 0) continue;
        put32(static_cast<std::uint32_t>(i));
        put64(static_cast<std::uint64_t>(static_cast<long long>(mem::g_live[i])));
        put32(static_cast<std::uint32_t>(b));
    }
    endChunk(m);
}

// THE GPU MEMORY now, as the renderers reported it
void writeGpu(long frame) {
    Gpu& g = gpu();
    omk::ScopedLock lk(g.lock);
    const int n = mem::g_count;
    const std::size_t m = beginChunk(5);
    put32(static_cast<std::uint32_t>(frame));
    put64(static_cast<std::uint64_t>(g.total));
    int used = 0;
    for (int i = 0; i < n; ++i) if (g.count[i]) ++used;
    put32(static_cast<std::uint32_t>(used));
    for (int i = 0; i < n; ++i) {
        if (!g.count[i]) continue;
        put32(static_cast<std::uint32_t>(i));
        put64(static_cast<std::uint64_t>(g.live[i]));
        put32(static_cast<std::uint32_t>(g.count[i]));
    }
    endChunk(m);
}

void flushOut() {
    State& s = st();
    std::fwrite(s.out.data(), 1, s.out.size(), s.file);
    std::fflush(s.file);                    // a live reader sees each chunk as it ends
    s.out.clear();
}

// The frame just ended, added to the window: its duration, and per zone its
// total and SELF time (the duration less its children's - `omkprof.tree`'s
// rule, a parent the nearest zone before of one less depth) and a call.
void addToWindow(std::uint64_t f0, std::uint64_t f1) {
    State& s = st();
    if (!s.inWin) {
        s.inWin = true;
        s.winT0 = f0;
        s.winFirst = s.frame;
        s.winDurs.clear();
        s.agg.clear();
        s.winPeak = 0;
        s.winDropped = 0;
        s.slowDur = 0;
    }
    s.winLast = s.frame;
    s.winDurs.push_back(us(f1 - f0));
    s.winDropped += s.dropped;
    s.winPeak = std::max(s.winPeak, static_cast<long long>(mem::g_framePeak));
    const std::size_t n = s.zones.size();
    s.selfT.assign(n, 0);
    s.tree.clear();
    for (std::size_t k = 0; k < n; ++k) {
        const Rec& z = s.zones[k];
        if (z.kind != 0) continue;
        const auto dur = static_cast<std::int64_t>(z.t1 >= z.t0 ? z.t1 - z.t0 : 0);
        s.selfT[k] = dur;
        const std::size_t d = std::min<std::size_t>(z.depth, s.tree.size());
        s.tree.resize(d);
        if (d > 0) s.selfT[static_cast<std::size_t>(s.tree[d - 1])] -= dur;
        s.tree.push_back(static_cast<int>(k));
    }
    for (std::size_t k = 0; k < n; ++k) {
        const Rec& z = s.zones[k];
        State::Agg& a = s.agg[z.name];
        a.kind = z.kind;
        a.total += z.t1 >= z.t0 ? z.t1 - z.t0 : 0;
        if (z.kind == 0) a.self += static_cast<std::uint64_t>(std::max<std::int64_t>(0, s.selfT[k]));
        ++a.calls;
    }
    if (f1 - f0 >= s.slowDur) {
        s.slowDur = f1 - f0;
        s.slowFrame = s.frame;
        s.slow = s.zones;
        s.slowDropped = s.dropped;
    }
}

// The window written: the slowest frame whole, the WINDOW chunk, the memory
// at its end with the window's peak, the GPU's
void closeWindow() {
    State& s = st();
    if (!s.inWin) return;
    s.inWin = false;
    if (!s.slow.empty()) writeFrame(s.slowFrame, s.slow, s.slowDropped);
    std::vector<std::pair<std::uint32_t, const State::Agg*>> rows;
    rows.reserve(s.agg.size());
    for (const auto& [name, a] : s.agg) rows.emplace_back(nameId(name), &a);
    std::uint64_t span = 0;
    for (std::uint32_t d : s.winDurs) span += d;
    const std::size_t at = beginChunk(7);
    put32(static_cast<std::uint32_t>(s.winFirst));
    put32(static_cast<std::uint32_t>(s.winLast));
    put64(us(s.winT0 - s.openedAt));
    put32(static_cast<std::uint32_t>(span));
    put32(static_cast<std::uint32_t>(s.abPhase));
    put32(static_cast<std::uint32_t>(s.winDurs.size()));
    put32(s.winDropped);
    for (std::uint32_t d : s.winDurs) put32(d);
    put32(static_cast<std::uint32_t>(rows.size()));
    for (const auto& [id, a] : rows) {
        put32(id);
        put16(a->kind);
        put16(0);
        put64(us64(a->total));
        put64(us64(a->self));
        put32(a->calls);
    }
    endChunk(at);
    writeMemory(s.winLast, s.winPeak);
    writeGpu(s.winLast);
    flushOut();
}

// THE A/B, between frames: started once its switch is offered, flipped every
// period (the open window ends first, so a window holds one phase)
void abStep(std::uint64_t t) {
    State& s = st();
    if (s.abName.empty()) return;
    const State::Switch* sw = nullptr;
    for (const State::Switch& x : s.switches)
        if (s.abName == x.name) sw = &x;
    if (!sw) {
        if (!s.abMissingTold && s.frame >= 300) {
            s.abMissingTold = true;
            std::printf("profile: no A/B switch '%s' offered here -", s.abName.c_str());
            for (const State::Switch& x : s.switches) std::printf(" %s", x.name);
            std::printf("%s\n", s.switches.empty() ? " none" : "");
        }
        return;
    }
    if (s.abPhase < 0) {
        s.abPhase = 0;
        s.abT0 = s.inWin ? s.winT0 : t;     // the phases on the windows' clock
        const std::size_t at = beginChunk(8);
        put32(static_cast<std::uint32_t>(s.abSec * 1000.0));
        for (const char* p = sw->name; *p; ++p) put8(static_cast<unsigned char>(*p));
        endChunk(at);
        std::printf("profile: A/B '%s' from frame %ld - flipped every %g s\n", sw->name, s.frame, s.abSec);
        return;
    }
    if (static_cast<double>(t - s.abT0) < s.abSec * static_cast<double>(s.hz)) return;
    closeWindow();
    s.abPhase ^= 1;
    s.abT0 = t;
    sw->set(sw->ctx, s.abPhase == 1);
    std::printf("profile: A/B '%s' phase %d from frame %ld\n", sw->name, s.abPhase, s.frame + 1);
}

}  // namespace

void setWindow(double seconds) { st().windowSec = seconds > 0 ? seconds : 0; }

void split() { st().splitOwed = true; }

void setAb(const std::string& name, double seconds) {
    State& s = st();
    s.abName = name;
    s.abSec = seconds > 0 ? seconds : 20;
    s.abPhase = -1;
    // windows of at most 10 s that divide the period, so none straddles a flip
    if (!name.empty() && s.windowSec <= 0) s.windowSec = s.abSec / std::ceil(s.abSec / 10.0);
}

void abSwitch(const char* name, AbSet set, void* ctx) {
    st().switches.push_back({name, set, ctx});
}

void abSwitchGone(void* ctx) {
    auto& w = st().switches;
    w.erase(std::remove_if(w.begin(), w.end(), [ctx](const State::Switch& x) { return x.ctx == ctx; }), w.end());
}

void endFrame() {
    if (!g_on || !mine()) return;
    State& s = st();
    while (s.sp > 0) leave();               // anything left open closes with the frame
    if (s.zones.empty()) return;
    const std::uint64_t f0 = s.zones.front().t0, f1 = s.zones.front().t1;
    if (s.windowSec <= 0 || s.frame < 0) {  // a chunk a frame (and the setup, whole)
        writeFrame(s.frame, s.zones, s.dropped);
        writeMemory(s.frame, static_cast<long long>(mem::g_framePeak));
        writeGpu(s.frame);
        flushOut();
    } else {
        addToWindow(f0, f1);
        if (s.splitOwed || static_cast<double>(f1 - s.winT0) >= s.windowSec * static_cast<double>(s.hz))
            closeWindow();
        s.splitOwed = false;
        abStep(f1);
    }
    s.zones.clear();
}

namespace {

// The game's state for the page. It carries the frame number, so it changed
// EVERY frame and was opened, written and closed every frame - 0.37 ms of each
// captured frame (todo/cpu-vs-original.md tier A). Now at once when anything
// but the frame changes (a pause, a resume, a step, a snapshot) and while
// paused, and while running only once a second for the page's frame counter.
void tellState(long frame) {
    State& s = st();
    char line[96];
    std::snprintf(line, sizeof line, "%s %ld %ld\n", s.paused ? "paused" : "running", frame, s.snaps);
    if (s.told == line) return;
    const bool sameState = s.toldPaused == s.paused && s.toldSnaps == s.snaps;
    if (sameState && !s.paused && frame - s.toldFrame < 30) return;
    s.toldPaused = s.paused; s.toldSnaps = s.snaps; s.toldFrame = frame;
    s.told = line;
    if (std::FILE* f = std::fopen(hostPath(s.base + ".state").c_str(), "w")) {
        std::fputs(line, f);
        std::fclose(f);
    }
}

}  // namespace

Run control(long frame) {
    if (!g_on || !mine()) return Run::Go;
    State& s = st();
    // The control file is looked for every frame while PAUSED (a step must
    // answer at once) and every 30th while running - an open that fails is
    // a File Manager call a frame on a classic Mac (the iBook test machine,
    // from a FAT32 stick), and it would be inside the frame being measured.
    const bool look = s.paused || frame - s.ctlFrame >= 30 || frame < s.ctlFrame;
    if (look) s.ctlFrame = frame;
    if (std::FILE* c = look ? std::fopen(hostPath(s.base + ".ctl").c_str(), "r") : nullptr) {
        long q = -1, n = 1;
        char cmd[32] = {};
        const int got = std::fscanf(c, "%ld %31s %ld", &q, cmd, &n);
        std::fclose(c);
        if (got >= 2 && q != s.seenSeq) {
            s.seenSeq = q;
            const std::string k = cmd;
            if (k == "pause") { s.paused = true; s.steps = 0; s.snapOwed = true; }
            else if (k == "resume") { s.paused = false; s.steps = 0; }
            else if (k == "step") { s.paused = true; s.steps += (got >= 3 && n > 0) ? n : 1; }
            else if (k == "snapshot") s.snapOwed = true;
            std::printf("profile: control %ld - %s\n", q, cmd);
        }
    }
    if (s.paused && s.steps > 0) {
        if (--s.steps == 0) s.snapOwed = true;   // the frame the step comes to rest on
        tellState(frame);
        return Run::Go;
    }
    tellState(frame);
    return s.paused ? Run::Hold : Run::Go;
}

bool snapshotOwed() { return g_on && st().snapOwed; }

void snapshot(long frame, int w, int h, const std::uint16_t* px) {
    State& s = st();
    s.snapOwed = false;
    if (!g_on || w <= 0 || h <= 0 || !px) return;
    ++s.snaps;
    std::vector<unsigned char> out;
    out.reserve(24 + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 2);
    auto p32 = [&](std::uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back(static_cast<unsigned char>((v >> (8 * k)) & 0xFF)); };
    for (const char* m = "OMKSNAP1"; *m; ++m) out.push_back(static_cast<unsigned char>(*m));
    p32(static_cast<std::uint32_t>(w));
    p32(static_cast<std::uint32_t>(h));
    p32(static_cast<std::uint32_t>(frame));
    p32(static_cast<std::uint32_t>(s.snaps));
    for (std::size_t i = 0, n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h); i < n; ++i) {
        out.push_back(static_cast<unsigned char>(px[i] & 0xFF));
        out.push_back(static_cast<unsigned char>(px[i] >> 8));
    }
    // written beside, then renamed over: a reader never sees half a picture
    const std::string tmp = s.base + ".snap.tmp";
    if (std::FILE* f = std::fopen(hostPath(tmp).c_str(), "wb")) {
        std::fwrite(out.data(), 1, out.size(), f);
        std::fclose(f);
        std::remove(hostPath(s.base + ".snap").c_str());
        std::rename(hostPath(tmp).c_str(), hostPath(s.base + ".snap").c_str());
    }
    s.told.clear();                      // the state names the new snapshot
    tellState(frame);
}

}  // namespace omk::prof

#endif  // OMK_PROFILE
