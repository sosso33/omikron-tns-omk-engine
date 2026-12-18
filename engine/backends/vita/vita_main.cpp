// SPDX-License-Identifier: GPL-3.0-or-later
// THE GAME'S ENTRY POINT ON THE PS VITA - `todo/vita-port.md` F4.
//
// A Vita title has no command line, and `play.cpp`'s `main` is written for
// one. Rather than thread `#if __vita__` through its argument parsing, the
// Vita build compiles `play.cpp` with `-Dmain=omk_play_main` and this file is
// the real `main`: it sets the platform up and hands `omk_play_main` the
// arguments a desktop user would have typed.
//
//   ux0:data/omk/gamedata/      the game's data tree, copied from the disc
//                               (MESHES/, IAM/, MORPH/, ... directly inside)
//   app0:tables/                the tables compiled into the exe, lifted to
//                               JSON - packaged in the VPK, read-only
//   ux0:data/omk/saves/GAMES    where saves go (the port never writes into
//                               the data tree - CLAUDE.md §1)
//   ux0:data/omk/omk-play-YYYYMMDD-HHMMSS.log / .err   each run's log, dated
//   ux0:data/omk/omk.ini        the config, read when present; OMK's menu writes it
//   ux0:data/omk/args.txt       EXTRA arguments, one per line, when present -
//                               how a device run is given `--area`, `--save`,
//                               `--fps` or `--nofmv` without a rebuild; a
//                               line `OMK_NAME=VALUE` sets that variable
//   ux0:data/omk/remaster/      THE REMASTER, when present: pack/pack.omkp,
//                               grades/, films/ (`scripts/vita-remaster.sh`)
//   ux0:data/omk/bench/plan.txt THE PERFORMANCE SWEEP's plan, when present
//                               (`benchplan.h`; `bench-plan.txt` beside this
//                               file is one to copy): each launch plays its
//                               next line, writes `bench/NN-<tag>.txt` and
//                               closes; with an empty `bench/auto` beside
//                               the plan it starts itself again instead
//
// The frame is the Vita's own 960x544, drawn 1:1. The 3D keeps its proportions - the camera's field of view is
// horizontal and the vertical follows the frame - but the INTERFACE is
// authored at 640x480 and the engine's own I2D scaling (`v * w / 640`,
// `v * h / 480`) stretches it to 16:9. `--res 640x480` in args.txt gives the
// 4:3 frame back, pillarboxed into the screen.
#include "benchplan.h"

#include <psp2/appmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <malloc.h>
#include <new>
#include <string>
#include <vector>

// The newlib heap. The SDK's start-up reserves this whole block with
// `sceKernelAllocMemBlock` BEFORE `main` - and if the system refuses it, there
// is no heap at all: every `new` throws, starting with the first static
// initialiser. 300 MB is refused on a real Vita (a crash dump: `std::map`
// built before `main` -> `operator new` -> `bad_alloc` -> `abort`), while
// Vita3K, which hands out more, grants it. 192 MB is what the
// bench runs with; the M1 measured a 137 MB live heap on a busy street with
// 64-bit pointers, and vitaGL takes its own memory OUTSIDE this block.
extern "C" {
int _newlib_heap_size_user = 192 * 1024 * 1024;
// `play.cpp`'s `main` is one function of ~18800 lines with ~470 locals in a
// single frame; the Vita's default main-thread stack is 256 KiB. 8 MiB leaves
// room for that frame and the recursion below it.
unsigned int sceUserMainThreadStackSize = 8 * 1024 * 1024;
}

int omk_play_main(int argc, char** argv);
extern "C" void omk_vita_redirect(std::FILE* out, std::FILE* err);   // printf_c99.cpp
extern "C" void omk_vita_log_flush();                                // ...and its drain

namespace {
constexpr const char* kRoot   = "ux0:data/omk/gamedata";
constexpr const char* kTables = "app0:tables";
constexpr const char* kSaves  = "ux0:data/omk/saves/GAMES";
constexpr const char* kIni    = "ux0:data/omk/omk.ini";
constexpr const char* kExtra  = "ux0:data/omk/args.txt";
constexpr const char* kRemaster = "ux0:data/omk/remaster";
const std::string     kBench  = "ux0:data/omk/bench";
constexpr const char* kBenchSave = "app0:bench/save-appart.bin";   // the VPK's own: a forced start needs a player record
// WHICH BUILD: CMakeLists.txt's OMK_VITA_TAG (playbench.cpp takes the same)
#ifndef OMK_BUILD_TAG
#  define OMK_BUILD_TAG "default"
#endif
// the sweep's frames a run: settled, then measured (20 s of play at 30 fps)
constexpr int kBenchSettle = 120, kBenchMeasure = 600;

bool exists(const char* path) {
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
}

// Copy every file under `from` that `to` has not got; -> how many were copied.
// `app0:` is read-only and vitaGL writes its cache, so the cache cannot simply
// be pointed at the package.
int seedTree(const std::string& from, const std::string& to) {
    const SceUID d = sceIoDopen(from.c_str());
    if (d < 0) return 0;
    sceIoMkdir(to.c_str(), 0777);
    int copied = 0;
    SceIoDirent e{};
    while (sceIoDread(d, &e) > 0) {
        const std::string src = from + "/" + e.d_name, dst = to + "/" + e.d_name;
        if (SCE_S_ISDIR(e.d_stat.st_mode)) { copied += seedTree(src, dst); continue; }
        if (exists(dst.c_str())) continue;
        std::ifstream in(src, std::ios::binary);
        std::ofstream out(dst, std::ios::binary);
        if (in && out) { out << in.rdbuf(); ++copied; }
    }
    sceIoDclose(d);
    return copied;
}

// the sweep, as `omk_vita_leave` needs it: this launch is a run of the plan,
// and another is left after it
bool g_planned = false, g_again = false;
// the restart by the app itself is ASKED FOR, by this empty file: it has not
// been seen to work on a console, and the first try there ended in a hang
constexpr const char* kBenchAuto = "ux0:data/omk/bench/auto";
}  // namespace

// THE WAY OUT, for every end of the game: the log onto the card, then the
// process. `playsetup_finish.cpp` calls it instead of tearing down.
extern "C" [[noreturn]] void omk_vita_leave(int rc) {
    const bool restart = g_again && exists(kBenchAuto);
    if (restart) std::printf("bench: the next run - starting again\n");
    else if (g_again) std::printf("bench: this run is done - launch the game again for the next\n");
    else if (g_planned) std::printf("bench: the plan is done - the next launch is the game\n");
    std::printf("leaving\n");
    std::fflush(stdout);
    std::fflush(stderr);
    omk_vita_log_flush();          // the log is drained by a thread; the exit must not lose its tail
    sceIoSync("ux0:", 0);          // ...nor a hang after this line, the card's own cache
    if (restart) {
        const int err = sceAppMgrLoadExec("app0:eboot.bin", nullptr, nullptr);
        std::printf("bench: the restart was REFUSED (0x%08x) - launch the game again for the next run\n",
                    static_cast<unsigned>(err));
        std::fflush(stdout);
        omk_vita_log_flush();
    }
    sceKernelExitProcess(rc);
    for (;;) sceKernelDelayThread(1000 * 1000);   // the exit does not return
}

int main(int, char**) {
    // The CPU at its best case, as the bench asks for it: 444 MHz is what the
    // handoff's decision assumed, and the default is 333.
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    sceIoMkdir("ux0:data/omk", 0777);
    sceIoMkdir("ux0:data/omk/saves", 0777);

    // stdout goes nowhere on a device; the log is where a play report starts.
    // NOT freopen: on the Vita it opens the file and newlib keeps writing the
    // standard streams to the TTY regardless (`printf_c99.cpp`), so the
    // redirect is done where every printf already passes. Unbuffered, so a
    // crash cannot take the last lines with it.
    //
    // ONE PAIR A RUN, DATED: `omk-play-YYYYMMDD-HHMMSS.log` / `.err`, so the
    // runs sort by name and a report never overwrites the one before it.
    // The console's local clock.
    char stamp[32] = "undated";
    {
        SceDateTime t{};
        if (sceRtcGetCurrentClockLocalTime(&t) >= 0)
            std::snprintf(stamp, sizeof stamp, "%04u%02u%02u-%02u%02u%02u",
                          static_cast<unsigned>(t.year), static_cast<unsigned>(t.month),
                          static_cast<unsigned>(t.day), static_cast<unsigned>(t.hour),
                          static_cast<unsigned>(t.minute), static_cast<unsigned>(t.second));
    }
    const std::string logPath = std::string("ux0:data/omk/omk-play-") + stamp + ".log";
    const std::string errPath = std::string("ux0:data/omk/omk-play-") + stamp + ".err";
    omk_vita_redirect(std::fopen(logPath.c_str(), "w"), std::fopen(errPath.c_str(), "w"));

    std::vector<std::string> args = {"omk-play", kRoot, kTables,
                                     "--saves", kSaves, "--res", "960x544"};
    // THE REMASTER (`todo/remaster.md` "The Vita's pack"), its folder taken
    // when it is on the card - `pack/` (pack.omkp: the BC1/BC3 textures),
    // `grades/` (the city grades), `films/` (EIDOS.mp4...: H.264, made by
    // `scripts/vita-remaster.sh`); without it the game is the original's. As
    // the Quest's (`android_main.cpp`): SELECT switches it on the running game
    if (SceIoStat rs{}; sceIoGetstat(kRemaster, &rs) >= 0 && SCE_S_ISDIR(rs.st_mode)) {
        args.push_back("--remaster");
        args.push_back(kRemaster);
    }
    // always named: read when it is there, and where OMK's options menu writes
    args.push_back("--config");
    args.push_back(kIni);
    if (std::ifstream extra{kExtra}) {
        std::string line;
        while (std::getline(extra, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            omkvita::EnvWord kv;
            if (line.rfind("OMK_", 0) == 0 && omkvita::envWord(line, kv)) {
                setenv(kv.first.c_str(), kv.second.c_str(), 1);
                std::printf("args.txt: %s=%s\n", kv.first.c_str(), kv.second.c_str());
                continue;
            }
            args.push_back(line);
        }
    }
    // THE PERFORMANCE SWEEP: this launch's line of the plan, if one is left
    const omkvita::BenchPlan plan = omkvita::readPlan(kBench + "/plan.txt");
    const std::string benchState = kBench + "/state-" OMK_BUILD_TAG ".txt";
    const int run = omkvita::nextRun(plan, benchState);
    if (run >= 0) {
        std::vector<omkvita::EnvWord> env;
        char report[96];
        std::snprintf(report, sizeof report, "/%02d-" OMK_BUILD_TAG ".txt:%d:%d", run + 1, kBenchSettle, kBenchMeasure);
        for (const char* a : {"--nofmv", "--save", kBenchSave}) args.push_back(a);
        // one pass, the same frames in every build; the run's line may say otherwise
        setenv("OMK_BENCH_FIXED", "1", 1);
        setenv("OMK_BENCH_STEPS", "original", 1);
        omkvita::splitRun(plan.runs[static_cast<std::size_t>(run)], args, env);
        for (const auto& [name, value] : env) setenv(name.c_str(), value.c_str(), 1);
        args.push_back("--bench");
        args.push_back(kBench + report);
        const bool kept = omkvita::writeNext(plan, benchState, run + 1);
        g_planned = true;
        g_again = kept && run + 1 < static_cast<int>(plan.runs.size());
        // NO `sceKernelPowerLock` here: the first console runs held it, never
        // unlocked, and the console ended unable to start an app or to power
        // off. SDL's event pump ticks the idle timers already
        // (`sceKernelPowerTick`), which is what keeps a run awake.
        std::printf("bench: run %d of %d (build %s)%s: %s\n", run + 1, static_cast<int>(plan.runs.size()), OMK_BUILD_TAG,
                    kept ? "" : " - THE STATE COULD NOT BE WRITTEN, no run after this one",
                    plan.runs[static_cast<std::size_t>(run)].c_str());
        std::printf("bench: clocks - CPU %d MHz, bus %d, GPU %d, GPU crossbar %d\n", scePowerGetArmClockFrequency(),
                    scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
    }
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    std::printf("run %s\n", stamp);
    for (const auto& a : args) std::printf("%s ", a.c_str());
    std::printf("\n");
    std::fflush(stdout);

    // THE SHADERS, PRECOMPILED. vitaGL compiles GLSL at run time
    // with Sony's `libshacccg.suprx`, which only comes extracted from a
    // console. Our vitaGL is built with its shader CACHE and one patch
    // (`scripts/vita-vitagl-patch.py`): a shader found in the cache as
    // `<hash of its source>.gxp` needs no compiler. The VPK carries the cache
    // (`app0:shader_cache`, made by `scripts/vita-shader-cache.sh` in Vita3K)
    // and this copies what is missing into vitaGL's own folder, so a player
    // never needs the compiler; a developer who changed a shader does, once -
    // the miss is compiled and cached as before.
    const int seeded = seedTree("app0:shader_cache", "ux0:data/shader_cache");
    const bool compiler = exists("ur0:data/libshacccg.suprx") ||
                          exists("ur0:data/external/libshacccg.suprx");
    std::printf("shaders: %d precompiled file(s) copied into ux0:data/shader_cache; "
                "the runtime compiler (libshacccg.suprx) is %s\n",
                seeded, compiler ? "present" : "ABSENT - a shader that is not in the cache "
                                               "will fail to link, and the log will say so");

    // what the heap actually holds, first - the line a memory report starts
    // from (`arena` is the newlib block reached so far, not its capacity)
    std::printf("heap: %d MB reserved for newlib, %d bytes in use at main\n",
                _newlib_heap_size_user / (1024 * 1024), mallinfo().uordblks);
    int rc = 1;
    try {
        rc = omk_play_main(static_cast<int>(args.size()), argv.data());
    } catch (const std::bad_alloc&) {
        // out of memory is SAID, not a silent abort: this log is the only
        // report a console run leaves
        std::printf("FATAL: out of memory (std::bad_alloc) - %d bytes in use of the %d MB heap\n",
                    mallinfo().uordblks, _newlib_heap_size_user / (1024 * 1024));
        std::fprintf(stderr, "FATAL: out of memory\n");
    }
    std::fflush(stdout);
    std::fflush(stderr);
    omk_vita_leave(rc);
}


// A REFUSED ALLOCATION SAYS ITS SIZE. A `bad_alloc` can come with 86 MB in use
// of 192 (a console log of the city's load) - one request, not the sum - and
// without this nothing says which. Global `operator new` on the Vita build only -
// and only in a RELEASE build (`OMK_PROFILE=0`): a profiling build has the
// profiler's own (`platform/profile.cpp`), which counts every block by
// category and says the same of a refused one, and two definitions would not
// link.
#include "platform/profile.h"
#include <new>
#if !OMK_PROFILE
void* operator new(std::size_t n) {
    if (void* p = std::malloc(n ? n : 1)) return p;
    const struct mallinfo mi = mallinfo();
    std::printf("new: %u bytes REFUSED - %d in use, %d free in the arena of %d\n",
                static_cast<unsigned>(n), mi.uordblks, mi.fordblks, mi.arena);
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#endif
