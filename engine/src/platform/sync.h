// SPDX-License-Identifier: GPL-3.0-or-later
// A LOCK AND A THREAD ID THAT COST NOTHING WITHOUT THREADS: `std::mutex`,
// `std::lock_guard` and `std::thread::id` where `OMK_THREADS` is on, and empty
// stand-ins where it is off (classic Mac OS, the 3DS - no thread model at all).
// So code that guards shared state writes the guard once, without an
// `#if OMK_THREADS` around every use.
#pragma once

#include "platform/threads.h"   // OMK_THREADS

#if OMK_THREADS && defined(__vita__)
// THE VITA: the kernel's own lightweight mutex and thread id. The standard
// library's sit on the SDK's pthread, which libstdc++ reaches through WEAK
// references only - so it is never linked, `__gthread_active_p` answers 0 and
// `std::mutex` LOCKS NOTHING there (found 2026-12-18: the texture pack's
// archive read by two decode workers at once). Linking pthread whole made the
// game hang at a black screen before its first log line, so the engine keeps
// to the platform's calls, as `sdlfront.h` does for the audio.
#include <psp2/kernel/threadmgr.h>
#include <mutex>   // std::lock_guard, std::unique_lock - templates over any lockable
namespace omk {
class Mutex {
public:
    Mutex() { sceKernelCreateLwMutex(&w_, "omk_mutex", 0, 0, nullptr); }
    ~Mutex() { sceKernelDeleteLwMutex(&w_); }
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;
    void lock() { sceKernelLockLwMutex(&w_, 1, nullptr); }
    bool try_lock() { return sceKernelTryLockLwMutex(&w_, 1) >= 0; }
    void unlock() { sceKernelUnlockLwMutex(&w_, 1); }
private:
    SceKernelLwMutexWork w_;
};
using ScopedLock = std::lock_guard<Mutex>;
struct ThreadId {
    SceUID id = 0;
    bool operator==(const ThreadId& o) const { return id == o.id; }
    bool operator!=(const ThreadId& o) const { return id != o.id; }
};
inline ThreadId thisThread() { return {sceKernelGetThreadId()}; }
}  // namespace omk
#elif OMK_THREADS
#include <mutex>
#include <thread>
namespace omk {
using Mutex = std::mutex;
using ScopedLock = std::lock_guard<std::mutex>;
using ThreadId = std::thread::id;
inline ThreadId thisThread() { return std::this_thread::get_id(); }
}  // namespace omk
#else
namespace omk {
struct Mutex {};
struct ScopedLock {
    explicit ScopedLock(Mutex&) {}
};
// one thread: every id is the same id
struct ThreadId {
    bool operator==(const ThreadId&) const { return true; }
    bool operator!=(const ThreadId&) const { return false; }
};
inline ThreadId thisThread() { return {}; }
}  // namespace omk
#endif

// ---- PER-THREAD STORAGE, without `thread_local` -------------------------
// THE RULE (the reader's, 2026-12-18): no C++ threading outside this layer -
// `threads.h` / `threads_*.cpp`, `hostthread.h` and this file. A
// `thread_local` is one copy for every thread on the Vita (libstdc++'s
// threads are never linked there), so a scratch kept per thread is THIS:
// a slot a thread, found by its id, claimed once. For the threads that live
// as long as the program - the game's, the pool's workers, a renderer's -
// not for short jobs: a 17th thread aborts, said (`verify.py: engine: thread
// layer` keeps std's threading out of the rest of the tree).
// AT NAMESPACE SCOPE, never a function's `static` - nor an `omk::Mutex`: a
// function's static is built at its first call behind libstdc++'s guard,
// which cannot lock on the Vita, so two threads' first calls at once ABORT
// there (`recursive_init_error`; the console, 2026-12-19). The check refuses
// both inside a function.
#include <atomic>
#include <cstdio>
#include <cstdlib>
namespace omk {
#if OMK_THREADS
using UniqueLock = std::unique_lock<Mutex>;   // (<mutex>, above)
#else
struct UniqueLock {
    explicit UniqueLock(Mutex&) {}
    void unlock() {}
    void lock() {}
};
#endif
template <typename T, int N = 16>
class ThreadLocal {
public:
    T& get() {
        const ThreadId me = thisThread();
        const int n = used_.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            if (ids_[i] == me) return vals_[i];
        ScopedLock l(m_);
        const int k = used_.load(std::memory_order_relaxed);
        for (int i = n; i < k; ++i)
            if (ids_[i] == me) return vals_[i];
        if (k >= N) {
            std::fprintf(stderr, "omk::ThreadLocal: more than %d threads ask for their own copy - a short-lived "
                                 "thread's scratch belongs on its stack (platform/sync.h)\n", N);
            std::abort();
        }
        ids_[k] = me;
        used_.store(k + 1, std::memory_order_release);
        return vals_[k];
    }
private:
    Mutex m_;
    std::atomic<int> used_{0};
    ThreadId ids_[N]{};
    T vals_[N]{};
};
}  // namespace omk
