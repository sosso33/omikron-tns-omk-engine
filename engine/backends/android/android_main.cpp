// SPDX-License-Identifier: GPL-3.0-or-later
// THE GAME'S ENTRY POINT ON ANDROID / THE META QUEST - `todo/quest-port.md`
// §5 step 4.
//
// The Vita's arrangement (`backends/vita/vita_main.cpp`): `play.cpp` is
// compiled with `-Dmain=omk_play_main`, and this file is what SDLActivity
// calls - `SDL_main` - supplying the arguments a desktop user would type.
// Everything lives in the app's own external folder, the one `adb push` can
// reach without any storage permission:
//
//   /sdcard/Android/data/org.omk.play/files/
//     gamedata/        the game's data tree (MESHES/, IAM/, ...), pushed
//     tables/          the tables lifted out of the exe, pushed
//     saves/GAMES      where saves go (never into the data tree - CLAUDE.md §1)
//     omk.ini          the config, read when present; OMK's menu writes it
//     remaster/        THE REMASTER, when pushed: `pack/` (its ASTC KTX2s),
//                      `ui/`, `films/`, `fonts/`, `grades/` - taken as
//                      `--remaster` (`todo/handoff-quest-port.md` 3)
//     args.txt         EXTRA arguments, one per line, AFTER the defaults (the
//                      viewer keeps the last `--res`, and the last of each
//                      enhancement flag), '#' starts a comment
//     omk-play-YYYYMMDD-HHMMSS.log / .err   each run's output, dated
//
// stdout and stderr go nowhere on Android, so both are piped: every line
// lands in the dated file AND in `adb logcat -s OMK`.
#include <SDL.h>
#include <SDL_main.h>
#include <SDL_system.h>

#include <android/log.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

int omk_play_main(int argc, char** argv);

namespace {

struct Pipe {
    int fd;              // the read end
    std::FILE* file;     // the dated log
    int prio;            // logcat priority
};

void* drain(void* arg) {
    auto* p = static_cast<Pipe*>(arg);
    std::string line;
    char buf[4096];
    for (;;) {
        const ssize_t n = read(p->fd, buf, sizeof buf);
        if (n <= 0) break;
        if (p->file) { std::fwrite(buf, 1, static_cast<size_t>(n), p->file); std::fflush(p->file); }
        for (ssize_t i = 0; i < n; ++i) {
            if (buf[i] == '\n') {
                __android_log_write(p->prio, "OMK", line.c_str());
                line.clear();
            } else {
                line += buf[i];
            }
        }
    }
    return nullptr;
}

// Point `stream`'s descriptor `fd` into a pipe drained to `path` and logcat.
void redirect(int fd, std::FILE* stream, const std::string& path, int prio) {
    int ends[2];
    if (pipe(ends) != 0) return;
    auto* p = new Pipe{ends[0], std::fopen(path.c_str(), "w"), prio};
    std::setvbuf(stream, nullptr, _IOLBF, 0);   // a line at a time, so a crash keeps its tail
    dup2(ends[1], fd);
    close(ends[1]);
    pthread_t t;
    pthread_create(&t, nullptr, drain, p);
    pthread_detach(t);
}

// THE RAW INPUT LOG: every input
// event SDL delivers, one line each, before the game reads any of it - what a
// Quest controller arrives as in a 2D panel is a measurement, not a guess.
// The first 600 events of a run; `[in]` in the log.
int logInput(void*, SDL_Event* e) {
    static int left = 600;
    if (left <= 0) return 1;
    switch (e->type) {
    case SDL_KEYDOWN: case SDL_KEYUP:
        std::printf("[in] key %s scancode %d (%s) sym %d\n", e->type == SDL_KEYDOWN ? "down" : "up",
                    e->key.keysym.scancode, SDL_GetScancodeName(e->key.keysym.scancode), e->key.keysym.sym);
        break;
    case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
        std::printf("[in] pad %d button %d (%s) %s\n", e->cbutton.which, e->cbutton.button,
                    SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(e->cbutton.button)),
                    e->type == SDL_CONTROLLERBUTTONDOWN ? "down" : "up");
        break;
    case SDL_CONTROLLERAXISMOTION:
        if (e->caxis.value > 8000 || e->caxis.value < -8000)
            std::printf("[in] pad %d axis %d value %d\n", e->caxis.which, e->caxis.axis, e->caxis.value);
        else return 1;
        break;
    case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
        std::printf("[in] joy %d button %d %s\n", e->jbutton.which, e->jbutton.button,
                    e->type == SDL_JOYBUTTONDOWN ? "down" : "up");
        break;
    case SDL_JOYAXISMOTION:
        if (e->jaxis.value > 8000 || e->jaxis.value < -8000)
            std::printf("[in] joy %d axis %d value %d\n", e->jaxis.which, e->jaxis.axis, e->jaxis.value);
        else return 1;
        break;
    case SDL_JOYHATMOTION:
        std::printf("[in] joy %d hat %d value %d\n", e->jhat.which, e->jhat.hat, e->jhat.value);
        break;
    case SDL_JOYDEVICEADDED: case SDL_CONTROLLERDEVICEADDED:
        std::printf("[in] %s added %d (%s)\n", e->type == SDL_JOYDEVICEADDED ? "joystick" : "controller",
                    e->jdevice.which, SDL_JoystickNameForIndex(e->jdevice.which));
        break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
        std::printf("[in] mouse button %d %s at %d,%d (touch id %u)\n", e->button.button,
                    e->type == SDL_MOUSEBUTTONDOWN ? "down" : "up", e->button.x, e->button.y, e->button.which);
        break;
    case SDL_MOUSEWHEEL:
        std::printf("[in] wheel %d,%d\n", e->wheel.x, e->wheel.y);
        break;
    case SDL_FINGERDOWN: case SDL_FINGERUP:
        std::printf("[in] finger %s at %.3f,%.3f\n", e->type == SDL_FINGERDOWN ? "down" : "up",
                    e->tfinger.x, e->tfinger.y);
        break;
    default:
        return 1;
    }
    --left;
    return 1;
}

struct Run {
    std::vector<std::string> args;
    int rc = 1;
};

void* play(void* arg) {
    auto* r = static_cast<Run*>(arg);
    std::vector<char*> argv;
    for (auto& a : r->args) argv.push_back(a.data());
    argv.push_back(nullptr);
    r->rc = omk_play_main(static_cast<int>(r->args.size()), argv.data());
    return nullptr;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int SDL_main(int, char**) {
    const char* ext = SDL_AndroidGetExternalStoragePath();   // creates the folder
    const std::string home = ext ? ext : "/sdcard/Android/data/org.omk.play/files";
    mkdir((home + "/saves").c_str(), 0777);

    char stamp[32] = "undated";
    const std::time_t now = std::time(nullptr);
    if (const std::tm* t = std::localtime(&now)) std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", t);
    redirect(STDOUT_FILENO, stdout, home + "/omk-play-" + stamp + ".log", ANDROID_LOG_INFO);
    redirect(STDERR_FILENO, stderr, home + "/omk-play-" + stamp + ".err", ANDROID_LOG_WARN);

    Run run;
    run.args = {"omk-play", home + "/gamedata", home + "/tables",
                "--saves", home + "/saves/GAMES", "--res", "1280x720",
                // THE HEADSET'S ENHANCEMENTS, chosen for VR: what fights the
                // aliasing that CRAWLS as the head moves - 4x MSAA, trilinear
                // with 16x anisotropy - and a smooth interface on the quad.
                // Not the costly ones: per-pixel light, mapped shadows and the
                // unlimited draw distance took the game thread from ~6 to
                // ~13.6 ms of a 13.9 ms frame on a Quest 2. args.txt still wins.
                // NOT `--ui-scaling linear`: over the eyes the interface is
                // drawn over the KEY, and a filtered edge mixes the text with
                // it - a pink border round the letters. Unfiltered, an edge
                // pixel is the text or the key.
                "--aa", "4", "--filter", "trilinear", "--anisotropy", "16",
                "--text-scaling", "fit"};
    // THE REMASTER (`todo/remaster.md`), its folder taken when it was pushed;
    // without it the game is the original's. The Remaster page's Mode row
    // (or the pad's BACK) switches it on the running game and `[Remaster]
    // mode` in omk.ini keeps the choice; args.txt's `--remaster` wins (the last)
    struct stat rs{};
    if (stat((home + "/remaster").c_str(), &rs) == 0 && S_ISDIR(rs.st_mode)) {
        run.args.push_back("--remaster");
        run.args.push_back(home + "/remaster");
    }
    const std::string ini = home + "/omk.ini";
    // always named: read when it is there, and where OMK's options menu writes
    run.args.push_back("--config");
    run.args.push_back(ini);
    if (std::ifstream extra{home + "/args.txt"}) {
        std::string line;
        while (std::getline(extra, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && line[0] != '#') run.args.push_back(line);
        }
    }
    std::printf("run %s\n", stamp);
    for (const auto& a : run.args) std::printf("%s ", a.c_str());
    std::printf("\n");

    SDL_AddEventWatch(logInput, nullptr);

    // The game on a thread with an 8 MiB stack, as the Vita gives it: the
    // SDLThread SDLActivity starts has Java's default, ~1 MiB, and the setup
    // recurses. SDL attaches the new thread to the JVM on its first call.
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
    pthread_t t;
    if (pthread_create(&t, &attr, play, &run) == 0) pthread_join(t, nullptr);
    else play(&run);
    pthread_attr_destroy(&attr);

    std::printf("exit %d\n", run.rc);
    std::fflush(stdout);
    std::fflush(stderr);
    return run.rc;
}
