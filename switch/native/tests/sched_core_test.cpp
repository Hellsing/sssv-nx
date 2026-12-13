/*
 * Host proof of the N06 scheduler accounting against the frozen Recompile
 * oracle: four retraces, zero done messages, fc0 outstanding, then a delayed
 * legitimate completion. The test fails if a task is retired twice, if the
 * counter wraps, or if the transition drain zeroes a live frame.
 */

#include "../src/sched_core.h"

#include <cstdio>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}
}  // namespace

int main() {
    SssvSchedCore core;
    sssv_sched_core_init(&core);

    // Baseline shape: fc0 is submitted and stays outstanding.
    sssv_sched_core_submit(&core);
    Check(core.inflight == 1, "fc0 is in flight after submit");
    Check(core.guest_counter == 1, "D_80152EBC is 1 after submit");

    // Four retraces and zero done messages (the frozen oracle's drain shape).
    for (int i = 0; i < 4; ++i) {
        sssv_sched_core_retrace(&core);
    }
    Check(core.retraces == 4, "four retraces were posted");
    Check(core.completions == 0, "no completion was posted");
    Check(core.inflight == 1, "fc0 is still in flight after four retraces");
    Check(core.guest_counter == 1, "the drain has not yet consumed anything");

    uint32_t retraces = 0;
    uint32_t dones = 0;
    sssv_sched_core_transition_drain(&core, 4, &retraces, &dones);
    Check(retraces == 4 && dones == 0, "drain consumed four retraces and no done");
    Check(core.guest_counter == 1,
          "corrected drain keeps D_80152EBC at 1 with fc0 outstanding");
    Check(core.inflight == 1, "the drain did not retire fc0");

    // Delayed legitimate completion, then the normal thread6 case-2 receive.
    sssv_sched_core_complete(&core);
    Check(core.completions == 1, "one completion was posted");
    Check(core.inflight == 0, "fc0 is retired once");
    Check(core.guest_counter == 1,
          "the counter is decremented on receipt, not on the post");
    sssv_sched_core_receive_done(&core);
    Check(core.guest_counter == 0, "receipt decrements D_80152EBC exactly once");

    // A duplicate completion must be visible and must not underflow.
    sssv_sched_core_complete(&core);
    Check(core.retired_twice == 1, "duplicate done is recorded");
    Check(core.guest_counter == 0, "duplicate done does not wrap the counter");
    Check(core.underflow == 0, "no underflow occurred");

    // Two frames may overlap; both retire once in order.
    sssv_sched_core_submit(&core);
    sssv_sched_core_submit(&core);
    Check(core.guest_counter == 2, "two overlapping frames give counter 2");
    Check(core.max_inflight == 2, "max in-flight tracks two frames");
    sssv_sched_core_complete(&core);
    sssv_sched_core_receive_done(&core);
    Check(core.guest_counter == 1, "first overlapping frame retires");
    sssv_sched_core_complete(&core);
    sssv_sched_core_receive_done(&core);
    Check(core.guest_counter == 0, "second overlapping frame retires");
    Check(core.inflight == 0, "no frame remains in flight");

    // A done message before any submit is rejected.
    sssv_sched_core_complete(&core);
    Check(core.retired_twice == 2, "done with no submit is recorded");
    Check(core.guest_counter == 0, "done with no submit does not decrement");

    // A done behind retraces in the same FIFO: the drain consumes the
    // retraces first, then the done, and subtracts exactly one.
    sssv_sched_core_init(&core);
    sssv_sched_core_submit(&core);
    sssv_sched_core_retrace(&core);
    sssv_sched_core_retrace(&core);
    sssv_sched_core_complete(&core);
    retraces = 0;
    dones = 0;
    sssv_sched_core_transition_drain(&core, 4, &retraces, &dones);
    Check(retraces == 2 && dones == 1, "drain preserves retrace-then-done FIFO order");
    Check(core.guest_counter == 0, "drain subtracts the one done it consumed");
    Check(core.inflight == 0, "FIFO drain retires the frame once");

    // --- production counter rules -----------------------------------------
    // The staged thread6.c calls these exact functions. They use the game's
    // u16 D_80152EBC type, not the model's u32, so a wrap cannot hide here.
    sssv_sched_underflow_reset();
    Check(sssv_sched_counter_submit(0) == 1, "submit counter 0 -> 1");
    Check(sssv_sched_counter_submit(1) == 2, "submit counter 1 -> 2");
    Check(sssv_sched_counter_done(1) == 0, "done counter 1 -> 0");
    Check(sssv_sched_counter_done(0) == 0, "done at 0 does not wrap");
    Check(sssv_sched_underflow_count() == 1, "done underflow is observable");
    Check(sssv_sched_counter_drain(1, 0) == 1, "drain with no done keeps a live frame");
    Check(sssv_sched_counter_drain(1, 1) == 0, "drain subtracts a consumed done");
    Check(sssv_sched_counter_drain(0, 1) == 0, "drain at 0 does not underflow");
    Check(sssv_sched_underflow_count() == 2, "drain underflow is observable");

    // A full u16 counter is the game's real width. The production rule clamps
    // and records the overflow instead of wrapping to 0.
    const uint16_t saturated = sssv_sched_counter_submit(0xFFFFu);
    Check(saturated == 0xFFFFu, "u16 counter does not wrap at 65535");
    Check(sssv_sched_overflow_count() == 1, "counter overflow is observable");
    Check(sssv_sched_counter_done(1) == 0, "counted frame retires after saturation");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
