/* Pure scheduler task-routing classifier for SSSV-NX native audio. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_NATIVE_AUDIO_ROUTE_GFX 0
#define SSSV_NATIVE_AUDIO_ROUTE_AUDIO 1

/* task_type uses the N64 M_AUDTASK value (2). */
int sssv_native_audio_route(int is_scheduler_cmd_queue,
                            int is_wake_sentinel,
                            int task_type);

#ifdef __cplusplus
}
#endif
