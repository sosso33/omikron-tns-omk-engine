// SPDX-License-Identifier: GPL-3.0-or-later
// THE TIMED WRAPPERS of `platform/glcount.h` on the Vita: the linker sends
// every call to a name of `glcount_list.inl` here (`-Wl,--wrap=<name>`,
// CMakeLists.txt) - from OMK's objects for the GL ones, from vitaGL's for the
// libgxm ones. A call vitaGL makes to itself is not redirected.
#include "platform/glcount.h"

#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <vitaGL.h>

#include <string_view>
#include <type_traits>

namespace {

std::uint32_t microseconds() { return sceKernelGetProcessTimeLow(); }
[[maybe_unused]] const bool kClockSet = (omk::glCountClock = microseconds, true);

struct Timed {
    omk::GlCall kind;
    bool on;
    explicit Timed(omk::GlCall k) : kind(k), on(omk::glCount().enter(k)) {}
    ~Timed() { if (on) omk::glCount().leave(kind); }
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;
};

constexpr bool isDraw(const char* name) { return std::string_view(name) == "glDrawArrays"; }

}  // namespace

// The GL ones (`Gl`) are the render thread's wrappers (`glrelay_vita.cpp`),
// which time them the same way while the relay is off; here the calls under
// vitaGL and its waits.
#define OMK_COUNTED(KIND, RET, NAME, PARAMS, ARGS) OMK_COUNTED_##KIND(RET, NAME, PARAMS, ARGS)
#define OMK_COUNTED_Gl(RET, NAME, PARAMS, ARGS)
#define OMK_COUNTED_Gxm(RET, NAME, PARAMS, ARGS) OMK_COUNTED_DEF(Gxm, RET, NAME, PARAMS, ARGS)
#define OMK_COUNTED_Wait(RET, NAME, PARAMS, ARGS) OMK_COUNTED_DEF(Wait, RET, NAME, PARAMS, ARGS)
#define OMK_COUNTED_DEF(KIND, RET, NAME, PARAMS, ARGS)                                     \
    extern "C" RET __real_##NAME PARAMS;                                                   \
    extern "C" RET __wrap_##NAME PARAMS;                                                   \
    static_assert(std::is_same_v<decltype(__real_##NAME), decltype(NAME)>, #NAME);         \
    extern "C" RET __wrap_##NAME PARAMS {                                                  \
        if (!omk::glCount().on()) return __real_##NAME ARGS;                               \
        if constexpr (isDraw(#NAME)) omk::glCount().draw();                                \
        const Timed t(omk::GlCall::KIND);                                                  \
        return __real_##NAME ARGS;                                                         \
    }
#include "glcount_list.inl"
