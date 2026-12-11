// SSSVRecomp-NX 2026-12-11 (T05b) — libultra/runtime symbol shim for the
// Runtime target.
//
// The pinned `ultramodern` archive expects symbols that librecomp normally
// provides. The T05b runtime fixture does not link librecomp (no recompiled
// game code and no ROM), so it supplies the same contract here. This is a
// harness boundary, not a production replacement for librecomp:
//   - game-started state and the global exit flag,
//   - the graphics-shutdown semaphore that events.cpp waits on,
//   - the two native-thread hooks (threads.cpp has no __SWITCH__ arm),
//   - run_thread_function, which the fixture never reaches because it submits
//     only graphics tasks.

#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "ultramodern/ultramodern.hpp"

extern "C" void sssvnx_log(const char *format, ...);

std::atomic_bool exited = false;
moodycamel::LightweightSemaphore graphics_shutdown_ready;

namespace {
    std::atomic<bool> g_gameStarted{false};
}

extern "C" void sssvnx_runtime_set_game_started(int value) {
    g_gameStarted.store(value != 0, std::memory_order_release);
}

// Declared by ultramodern/src/threads.cpp. Never called for a graphics-only
// fixture; a non-gfx task is a fixture failure, so abort instead of logging and
// letting the run report PASS.
void run_thread_function(uint8_t *rdram, uint64_t addr, uint64_t sp, uint64_t arg) {
    (void)rdram;
    (void)sp;
    (void)arg;
    sssvnx_log("FAIL: run_thread_function reached (addr=%llu); fixture submits graphics tasks only",
        static_cast<unsigned long long>(addr));
    std::fflush(stdout);
    std::fflush(stderr);
    std::abort();
}

namespace ultramodern {
    bool is_game_started() {
        return g_gameStarted.load(std::memory_order_acquire);
    }

    void quit() {
        exited.store(true, std::memory_order_release);
        graphics_shutdown_ready.signal();
    }

    void set_native_thread_name(const std::string &name) {
        (void)name;
    }

    void set_native_thread_priority(ThreadPriority priority) {
        (void)priority;
    }
}
