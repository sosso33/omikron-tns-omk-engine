// SPDX-License-Identifier: GPL-3.0-or-later
// THE GXM BUILD'S ANSWER TO SDL2's GL HALF (`todo/gxm.md` G0). The SDK's
// libSDL2 is built on vitaGL: its video driver's table names
// `SDL_vitagles_vgl.c`'s context functions, so linking SDL's video pulls
// in vitaGL's names even though the GXM build never asks SDL for a GL window
// (SDL's video is started for its input only, `playgpu_gxm.cpp`). These
// satisfy the linker; reaching one is a bug, and says so. The message box
// (`SDL_vitamessagebox.c`) draws with GL too: OMK shows none.
#include <cstdio>
#include <cstdlib>

namespace {
[[noreturn]] void reached(const char* name) {
    std::fprintf(stderr, "gxm: %s reached - SDL asked for a GL window in the libgxm build\n", name);
    std::abort();
}
}  // namespace

extern "C" {
int vglInitExtended(int, int, int, int, int) { reached("vglInitExtended"); }
void* vglGetProcAddress(const char*) { return nullptr; }
void vglSwapBuffers(unsigned char) { reached("vglSwapBuffers"); }
int eglSwapInterval(void*, int) { return 0; }
void glClear(unsigned) { reached("glClear"); }
void glClearColor(float, float, float, float) { reached("glClearColor"); }
void glFinish() {}
}
