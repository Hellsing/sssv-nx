/*
 * Native M_AUDTASK validation for the Candidate C CPU synthesizer.
 *
 * alAudioFrame writes the 32000 Hz stereo PCM directly into the game's output
 * buffer and emits a single A_SPNOOP Acmd marker. The scheduler's dedicated
 * audio worker calls this function before posting the game's completion
 * message; it verifies the task really is that marker and refuses any
 * unexpected command list instead of pretending to execute aspMain.
 */
#include <ultra64.h>
#include <PR/sched.h>

#include "audio_task.h"
#include "sssvnx_audio_hooks.h"

extern long long int aspMainTextStart[1];

int sssv_native_audio_task_execute(void* task_ptr) {
    if (task_ptr == NULL) {
        return -1;
    }
    OSScTask* task = (OSScTask*)task_ptr;
    if ((int)task->list.t.type != M_AUDTASK) {
        return -2;
    }
    if (task->list.t.ucode != (u64*)aspMainTextStart) {
        return -3;
    }
    if (task->list.t.data_ptr == NULL) {
        return -4;
    }
    /* Candidate C emits exactly one A_SPNOOP Acmd marker per frame. */
    if (task->list.t.data_size != (long long)sizeof(Acmd)) {
        return -5;
    }
    const Acmd* cmds = (const Acmd*)task->list.t.data_ptr;
    const u32 opcode = (cmds[0].words.w0 >> 24) & 0xFFu;
    if (opcode != A_SPNOOP) {
        return -6;
    }
    sssv_audio_note_task();
    return 0;
}
