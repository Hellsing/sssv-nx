/* Native M_AUDTASK executor/validator (SSSV-NX Session 54). */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Validate and retire one submitted M_AUDTASK Acmd list.
 * Returns 0 when the task is a valid single-command A_SPNOOP marker produced
 * by alAudioFrame (PCM is already written into the output buffer), or a
 * negative error code for malformed/unsupported task data.
 */
int sssv_native_audio_task_execute(void* task_ptr);

#ifdef __cplusplus
}
#endif
