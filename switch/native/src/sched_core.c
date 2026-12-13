#include "sched_core.h"

#include <string.h>

static uint32_t g_underflow;
static uint32_t g_overflow;

void sssv_sched_underflow_reset(void) {
    g_underflow = 0;
    g_overflow = 0;
}

uint32_t sssv_sched_underflow_count(void) {
    return g_underflow;
}

uint32_t sssv_sched_overflow_count(void) {
    return g_overflow;
}

uint16_t sssv_sched_counter_submit(uint16_t counter) {
    if (counter == 0xFFFFu) {
        ++g_overflow;
        return counter;
    }
    ++counter;
    return counter;
}

uint16_t sssv_sched_counter_done(uint16_t counter) {
    if (counter == 0) {
        ++g_underflow;
        return 0;
    }
    --counter;
    return counter;
}

uint16_t sssv_sched_counter_drain(uint16_t counter, uint32_t dones) {
    if (dones > counter) {
        ++g_underflow;
        return 0;
    }
    return (uint16_t)(counter - dones);
}

void sssv_sched_core_init(SssvSchedCore* core) {
    memset(core, 0, sizeof(*core));
}

void sssv_sched_core_retrace(SssvSchedCore* core) {
    ++core->retraces;
    ++core->pending_retraces;
}

void sssv_sched_core_submit(SssvSchedCore* core) {
    ++core->submissions;
    ++core->inflight;
    ++core->guest_counter;
    if ((uint32_t)core->inflight > core->max_inflight) {
        core->max_inflight = (uint32_t)core->inflight;
    }
}

void sssv_sched_core_complete(SssvSchedCore* core) {
    ++core->completions;
    if (core->inflight <= 0) {
        /* A done message with no outstanding task would decrement
           D_80152EBC past zero and wrap. Record it; never apply it. */
        ++core->retired_twice;
        return;
    }
    --core->inflight;
    ++core->pending_dones;
}

void sssv_sched_core_receive_done(SssvSchedCore* core) {
    if (core->pending_dones == 0) {
        ++core->retired_twice;
        return;
    }
    --core->pending_dones;
    if (core->guest_counter > 0) {
        --core->guest_counter;
    } else {
        ++core->underflow;
    }
}

void sssv_sched_core_transition_drain(SssvSchedCore* core, uint32_t max_messages,
                                      uint32_t* retraces_consumed,
                                      uint32_t* dones_consumed) {
    uint32_t retraces = 0;
    uint32_t dones = 0;

    for (uint32_t i = 0; i < max_messages; ++i) {
        if (core->pending_retraces > 0) {
            --core->pending_retraces;
            ++retraces;
            continue;
        }
        if (core->pending_dones > 0) {
            --core->pending_dones;
            ++dones;
            break; /* func_8012A400 stops on a done message */
        }
        break;
    }

    /* The original guest code executes D_80152EBC = 0 here. In native the
       counter tracks outstanding frames; remove only the done messages this
       drain actually consumed. */
    if (dones > core->guest_counter) {
        core->guest_counter = 0;
    } else {
        core->guest_counter -= dones;
    }

    if (retraces_consumed != 0) {
        *retraces_consumed = retraces;
    }
    if (dones_consumed != 0) {
        *dones_consumed = dones;
    }
}
