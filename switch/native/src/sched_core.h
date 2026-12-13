/*
 * Platform-neutral scheduler accounting core (N06).
 *
 * This is the part of the native scheduler whose ordering can be proven on the
 * host. It deliberately does not own threads or queues. The Horizon scheduler
 * wraps it and the host test drives it through the frozen Recompile oracle:
 *
 *   submit fc0 -> four retraces with zero done messages while fc0 is
 *   outstanding -> func_8012A400 drains those four retraces and clears
 *   D_80152EBC -> a delayed legitimate completion arrives.
 *
 * The two invariants:
 *   * a submitted task is retired exactly once;
 *   * the transition gate's drain subtracts only the done messages it actually
 *     consumed. It does not zero the counter with a frame in flight.
 */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t retraces;
    uint32_t completions;
    uint32_t submissions;
    uint32_t guest_counter;     /* D_80152EBC in the game */
    uint32_t max_inflight;
    uint32_t pending_retraces;
    uint32_t pending_dones;
    int inflight;
    int retired_twice;
    int underflow;
} SssvSchedCore;

/* Production counter rules. These are the exact functions the staged game
   calls, so the host test and the guest share one implementation. */
uint16_t sssv_sched_counter_submit(uint16_t counter);
uint16_t sssv_sched_counter_done(uint16_t counter);
uint16_t sssv_sched_counter_drain(uint16_t counter, uint32_t dones);
uint32_t sssv_sched_underflow_count(void);
uint32_t sssv_sched_overflow_count(void);
void sssv_sched_underflow_reset(void);

void sssv_sched_core_init(SssvSchedCore* core);

/* A VI retrace. This never changes the in-flight count. */
void sssv_sched_core_retrace(SssvSchedCore* core);

/* A graphics task was accepted from osScGetCmdQ. */
void sssv_sched_core_submit(SssvSchedCore* core);

/* Done message after the consumer finished with the frame. This posts the
   message; the guest counter is decremented when thread6 (or the transition
   drain) actually receives it. */
void sssv_sched_core_complete(SssvSchedCore* core);

/* The normal thread6 case-2 path receives one done message. */
void sssv_sched_core_receive_done(SssvSchedCore* core);

/*
 * func_8012A400 drains up to four client messages, stopping early on a done
 * message, and then executes its unconditional D_80152EBC = 0. The native
 * correction keeps the counter equal to the number of frames still in flight:
 * the drain subtracts exactly the done messages it consumed.
 *
 * retraces_consumed / dones_consumed report what the drain saw.
 */
void sssv_sched_core_transition_drain(SssvSchedCore* core, uint32_t max_messages,
                                      uint32_t* retraces_consumed,
                                      uint32_t* dones_consumed);

#ifdef __cplusplus
}
#endif
