// SPDX-License-Identifier: GPL-3.0-or-later
// `platform/glcount.h` on the host (`verify.py: engine: gl count`): a clock
// whose every read costs 3 us, and calls of known length.
#include "platform/glcount.h"

#include <cmath>
#include <cstdio>

namespace {
std::uint32_t g_us = 0;
std::uint32_t clock3() { return g_us += 3; }
int g_bad = 0;
void is(const char* what, bool ok) {
    std::printf("case %s: %s\n", what, ok ? "OK" : "BAD");
    g_bad += ok ? 0 : 1;
}
bool near(double a, double b) { return std::fabs(a - b) < 0.0005; }
using K = omk::GlCall;
// a call of `us` microseconds, `in` inside it
template <class F> void call(K k, std::uint32_t us, F in) {
    const bool t = omk::glCount().enter(k);
    g_us += us;
    in();
    if (t) omk::glCount().leave(k);
}
void call(K k, std::uint32_t us) { call(k, us, [] {}); }
}  // namespace

int main() {
    omk::GlCount& c = omk::glCount();
    c.start(nullptr);
    call(K::Gl, 5);
    is("no clock, nothing counted", !c.on() && c.stop().glCalls == 0);

    // 100 draws: 20 us of the library's own, 7 and 4 under it, a wait of 50
    c.start(clock3);
    for (int i = 0; i < 100; ++i) {
        c.draw();
        call(K::Gl, 20, [] { call(K::Gxm, 7); call(K::Gxm, 4); call(K::Wait, 50); });
        g_us += 1000;   // the port's own work, in no span
    }
    omk::GlCountTotals t = c.stop();
    is("the three shares, the clock off", near(t.glMs, 2.0) && near(t.gxmMs, 1.1) && near(t.waitMs, 5.0));
    is("the calls", t.draws == 100 && t.glCalls == 100 && t.gxmCalls == 300);
    is("the clock's own cost", near(t.clockMs, 2.4));   // 800 reads of 3 us

    c.start(clock3);
    call(K::Gl, 10, [] { call(K::Gl, 10); });   // one library entry inside another
    call(K::Gxm, 9);                            // ...and a call from outside any
    t = c.stop();
    is("a nested entry once, an outside call not", t.glCalls == 1 && near(t.glMs, 0.02) && t.gxmCalls == 0 && near(t.gxmMs, 0.0));

    g_us = 0xFFFFFFFFu - 6010;   // the 2000 calibrating reads, then the wrap inside the call
    c.start(clock3);
    call(K::Gl, 40);
    t = c.stop();
    is("the clock wrapping round", near(t.glMs, 0.04));
    std::printf("failures %d\n", g_bad);
    return g_bad ? 1 : 0;
}
