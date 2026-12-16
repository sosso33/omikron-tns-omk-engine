// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/glcount.h"

#include <algorithm>

namespace omk {

GlCount::Clock glCountClock = nullptr;

GlCount& glCount() {
    static GlCount c;
    return c;
}

void GlCount::start(Clock c) {
    clock_ = c;
    on_ = false;
    inGl_ = inUnder_ = false;
    glUs_ = gxmUs_ = waitUs_ = 0;
    gl_ = gxm_ = wait_ = draws_ = 0;
    if (!c) return;
    constexpr int kReads = 2000;   // ~2 ms on the console: far above the clock's 1 us step
    const std::uint32_t t0 = c();
    for (int i = 1; i < kReads; ++i) c();
    readUs_ = static_cast<double>(c() - t0) / kReads;
    on_ = true;
}

bool GlCount::enter(GlCall k) {
    if (!on_) return false;
    if (k == GlCall::Gl) {
        if (inGl_) return false;
        inGl_ = true;
        glAt_ = clock_();
        return true;
    }
    if (!inGl_ || inUnder_) return false;
    inUnder_ = true;
    underAt_ = clock_();
    return true;
}

void GlCount::leave(GlCall k) {
    const std::uint32_t now = clock_();
    switch (k) {
        case GlCall::Gl:   glUs_ += now - glAt_; ++gl_; inGl_ = false; return;
        case GlCall::Gxm:  gxmUs_ += now - underAt_; ++gxm_; break;
        case GlCall::Wait: waitUs_ += now - underAt_; ++wait_; break;
    }
    inUnder_ = false;
}

// A timed span holds its call and ONE read (the end of the first, the start of
// the second); a GL call's also holds both reads of every call timed under it.
GlCountTotals GlCount::stop() {
    GlCountTotals t;
    if (!on_) return t;
    on_ = false;
    const double under = static_cast<double>(gxm_ + wait_);
    const double gxm = static_cast<double>(gxmUs_) - readUs_ * static_cast<double>(gxm_);
    const double wait = static_cast<double>(waitUs_) - readUs_ * static_cast<double>(wait_);
    const double all = static_cast<double>(glUs_) - readUs_ * (static_cast<double>(gl_) + 2.0 * under);
    constexpr double kMs = 1e-3;
    t.gxmMs = std::max(gxm, 0.0) * kMs;
    t.waitMs = std::max(wait, 0.0) * kMs;
    t.glMs = std::max(all - gxm - wait, 0.0) * kMs;
    t.clockMs = 2.0 * readUs_ * (static_cast<double>(gl_) + under) * kMs;
    t.glCalls = gl_;
    t.gxmCalls = gxm_ + wait_;
    t.draws = draws_;
    return t;
}

}  // namespace omk
