/* Pure scheduler task-routing classifier for SSSV-NX native audio. */
#include "sched_audio_route.h"

#define SSSV_M_AUDTASK 2

int sssv_native_audio_route(int is_scheduler_cmd_queue,
                            int is_wake_sentinel,
                            int task_type) {
    if (is_scheduler_cmd_queue && !is_wake_sentinel &&
        task_type == SSSV_M_AUDTASK) {
        return SSSV_NATIVE_AUDIO_ROUTE_AUDIO;
    }
    return SSSV_NATIVE_AUDIO_ROUTE_GFX;
}
