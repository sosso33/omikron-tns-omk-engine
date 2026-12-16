// SPDX-License-Identifier: GPL-3.0-or-later
// WHERE THE SUBMIT'S TIME GOES: the port's own code, the GL library's, or the
// console's graphics library under it (`todo/vita-port.md`, "The bench").
//
// The Vita's `world begin..end` is all three at once, and only one of them
// would go with vitaGL (the question of 2026-12-16: is a backend written on
// libgxm worth it). The Vita build routes every GL call OMK makes, and every
// libgxm call vitaGL makes to draw, through a timed wrapper (`--wrap`,
// `backends/vita/glcount_vita.cpp`); this is the arithmetic, with no Vita
// call, so it is checked here (`verify.py: engine: gl count`).
//
// A READ OF THE CLOCK IS NOT FREE - about a microsecond on the console, as
// long as many of the calls it times - so its cost is measured first and taken
// off. Off, a wrapper costs one test. The frame's own time is inflated while
// it is on: read the shares of such a run, never its work.
//
// The render thread's only: no lock, and the list carries no call another
// thread makes.
#pragma once

#include <cstdint>

namespace omk {

enum class GlCall { Gl, Gxm, Wait };   // the GL library's entry, a call under it, one that may stand still

struct GlCountTotals {
    double glMs = 0.0;      // in the GL library, the calls under it taken out
    double gxmMs = 0.0;     // in those, the waits apart
    double waitMs = 0.0;    // standing still for the GPU or the display
    double clockMs = 0.0;   // what the clock itself cost, already taken off the three
    long glCalls = 0, gxmCalls = 0, draws = 0;
};

class GlCount {
public:
    using Clock = std::uint32_t (*)();   // microseconds, free to wrap round

    void start(Clock c);                 // measures the clock, zeroes, counts
    GlCountTotals stop();                // since `start`
    bool on() const { return on_; }

    // around one call: `enter` says whether it is timed (a GL call inside
    // another, or a call from outside any GL one, is not)
    bool enter(GlCall k);
    void leave(GlCall k);
    void draw() { ++draws_; }

private:
    Clock clock_ = nullptr;
    bool on_ = false, inGl_ = false, inUnder_ = false;
    double readUs_ = 0.0;                // one read of the clock
    std::uint32_t glAt_ = 0, underAt_ = 0;
    std::uint64_t glUs_ = 0, gxmUs_ = 0, waitUs_ = 0;
    long gl_ = 0, gxm_ = 0, wait_ = 0, draws_ = 0;
};

GlCount& glCount();

// the clock the wrappers read, set by a build that has them; null elsewhere,
// and then there is nothing to count
extern GlCount::Clock glCountClock;

}  // namespace omk
