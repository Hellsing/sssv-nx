/*
 * Host regression for audio scheduler routing and M_AUDTASK validation.
 * Pure routing classifier + game-ABI task executor with synthetic OSScTask.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <ultra64.h>
#include <PR/sched.h>

#include "sched_audio_route.h"
#include "audio_task.h"

static int g_checks;
static int g_failures;
static int g_task_notes;

static void expect_int(const char* label, int64_t got, int64_t want) {
    ++g_checks;
    if (got != want) {
        ++g_failures;
        printf("FAIL %s got=%lld want=%lld\n", label, (long long)got, (long long)want);
    }
}

long long int aspMainTextStart[1] = { 0 };

void sssv_audio_note_task(void) { ++g_task_notes; }

static void test_route(void) {
    expect_int("sched audtask -> audio",
        sssv_native_audio_route(1, 0, M_AUDTASK), SSSV_NATIVE_AUDIO_ROUTE_AUDIO);
    expect_int("sched gfxtask -> gfx",
        sssv_native_audio_route(1, 0, M_GFXTASK), SSSV_NATIVE_AUDIO_ROUTE_GFX);
    expect_int("sched vidtask -> gfx",
        sssv_native_audio_route(1, 0, M_VIDTASK), SSSV_NATIVE_AUDIO_ROUTE_GFX);
    expect_int("sched unknown type -> gfx",
        sssv_native_audio_route(1, 0, 99), SSSV_NATIVE_AUDIO_ROUTE_GFX);
    expect_int("sched wake sentinel even type2 -> gfx",
        sssv_native_audio_route(1, 1, M_AUDTASK), SSSV_NATIVE_AUDIO_ROUTE_GFX);
    expect_int("other queue type2 -> gfx",
        sssv_native_audio_route(0, 0, M_AUDTASK), SSSV_NATIVE_AUDIO_ROUTE_GFX);
    expect_int("negative task type -> gfx",
        sssv_native_audio_route(1, 0, -1), SSSV_NATIVE_AUDIO_ROUTE_GFX);
}

static void test_task_execute(void) {
    OSScTask task;
    Acmd cmds[2];
    memset(&task, 0, sizeof(task));
    memset(cmds, 0, sizeof(cmds));
    cmds[0].words.w0 = ((u32)A_SPNOOP) << 24;
    cmds[0].words.w1 = 0;
    task.list.t.type = M_AUDTASK;
    task.list.t.ucode = (u64*)aspMainTextStart;
    task.list.t.data_ptr = (u64*)cmds;
    task.list.t.data_size = 8;
    expect_int("valid marker task", sssv_native_audio_task_execute(&task), 0);
    expect_int("note task once", g_task_notes, 1);

    expect_int("null task", sssv_native_audio_task_execute(NULL), -1);
    task.list.t.type = M_GFXTASK;
    expect_int("wrong type", sssv_native_audio_task_execute(&task), -2);
    task.list.t.type = M_AUDTASK;
    task.list.t.ucode = (u64*)0x1234;
    expect_int("wrong ucode", sssv_native_audio_task_execute(&task), -3);
    task.list.t.ucode = (u64*)aspMainTextStart;
    task.list.t.data_ptr = NULL;
    expect_int("null list", sssv_native_audio_task_execute(&task), -4);
    task.list.t.data_ptr = (u64*)cmds;
    task.list.t.data_size = 12; /* not a single Acmd */
    expect_int("bad data size", sssv_native_audio_task_execute(&task), -5);
    task.list.t.data_size = 16008;
    expect_int("oversize list", sssv_native_audio_task_execute(&task), -5);
    task.list.t.data_size = 16; /* Candidate C emits exactly one marker. */
    expect_int("multi acmd rejected", sssv_native_audio_task_execute(&task), -5);
    task.list.t.data_size = 8;
    cmds[0].words.w0 = ((u32)A_ADPCM) << 24;
    expect_int("unsupported acmd", sssv_native_audio_task_execute(&task), -6);
    expect_int("no extra note on rejection", g_task_notes, 1);
}

int main(void) {
    test_route();
    test_task_execute();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
