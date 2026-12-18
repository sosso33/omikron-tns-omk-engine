// SPDX-License-Identifier: GPL-3.0-or-later
// THE RENDER THREAD's totals (`backends/vita/glrelay_vita.cpp`, `OMK_GL_RELAY=1`),
// for the bench's report (`playbench.cpp`): what the GL calls cost on the
// thread that makes them, and what the game's thread still waited for. Kept
// ever-growing; a reader takes the difference over its own frames. All zero
// where there is no relay (every platform but the Vita, or the relay off).
#pragma once

#include <atomic>
#include <cstdint>

namespace omk {

struct GlRelayTotals {
    std::atomic<bool> on{false};
    std::atomic<std::uint64_t> frames{0};      // swaps made by the render thread
    std::atomic<std::uint64_t> busyUs{0};      // the render thread in its calls...
    std::atomic<std::uint64_t> swapUs{0};      // ...of which in the swap (the display's wait)
    std::atomic<std::uint64_t> waitSwapUs{0};  // the game's thread waiting for the swap before its own
    std::atomic<std::uint64_t> syncs{0};       // calls the game's thread waited for
    std::atomic<std::uint64_t> syncUs{0};      // ...and how long
};

inline GlRelayTotals& glRelay() {
    static GlRelayTotals t;
    return t;
}

}  // namespace omk
