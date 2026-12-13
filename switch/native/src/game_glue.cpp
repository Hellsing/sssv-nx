/*
 * Native game glue for the SSSV source route (M04A N04).
 *
 * The pinned game C is compiled as-is; this file is the project-owned seam
 * between the Horizon bring-up executable and the game's own boot chain.
 *
 * Boot chain in the original binary:
 *   N64 IPL -> func_80125900 (MIPS assembly, entrypoint.c) -> func_80125950
 *   func_80125950: osInitialize(); clear_framebuffer(); init2();
 *   init2 starts thread 1, which starts threads 6, 7 and 9 and then idles.
 *
 * entrypoint.c is the only MIPS assembly file in the tree and cannot be built
 * for AArch64. Its job is IPL/RDRAM bring-up, which the native platform layer
 * replaces, so the native boot calls func_80125950 directly.
 *
 * STATUS: link seam only. The game's scheduler path (osCreateScheduler /
 * osScAddClient / osScGetCmdQ in libultra_compat.c) is still a stub, so
 * thread 6 has no command queue to receive retrace/work messages from and no
 * graphics task is submitted yet. That is the N05 scheduler + display-list
 * boundary, not an address-model issue.
 */

#include <cstdio>

#include "platform.h"

extern "C" {
/* main_1050.c */
void func_80125950(int arg0);
/* staged static-token table and registry */
void sssvnx_gfx_token_init(void);
void sssvnx_register_static_symbols(void);
}

static volatile int g_game_frames;

extern "C" int sssv_native_game_boot(void) {
    sssvnx_gfx_token_init();
    sssvnx_register_static_symbols();
    sssv_native_platform_log("SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native", nullptr);
    func_80125950(0);
    return 0;
}

/* A real graphics hook increments this only after a game frame is produced.
   Until then the image must not report a native PASS. */
extern "C" int sssv_native_game_frames(void) {
    return g_game_frames;
}

extern "C" int sssv_native_game_run_frame(void) {
    /* The game owns its own threads (thread1/thread6/thread7/thread9/audio).
       There is no per-frame pump on the native side; the host loop only paces
       and watches for exit. Frame ownership is N06. */
    return 0;
}
