/*
 * Native game glue for the SSSV source route (M04A N04/N05).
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
 * The graphics hook lives in gfx_submit.cpp; this file only starts the guest
 * and pumps the renderer owner from the main thread.
 */

#include <cstdint>
#include <cstdio>

#include "gfx_bridge.h"
#include "platform.h"
#include "sssvnx_rom.h"

extern "C" {
/* main_1050.c */
void func_80125950(int arg0);
/* staged static-token table, asset symbol table and registry */
#include "sssvnx_gfx_token.h"
void sssvnx_gfx_token_init(void);
void sssvnx_register_static_symbols(void);
void sssvnx_register_asset_symbols(void);
/* gfx_submit.cpp */
int sssv_native_gfx_pump(uint64_t timeout_ns);
void sssv_native_gfx_report(void);
int sssv_native_gfx_failed(void);
const char* sssv_native_gfx_failure_reason(void);
}

extern "C" int sssv_native_game_boot(void) {
    sssvnx_gfx_token_init();
    sssvnx_register_static_symbols();
    sssvnx_register_asset_symbols();
    sssv_native_gfx_job_init();

    if (sssv_native_rom_load() != 0) {
        /* Without the verified cartridge image no segment can be read; fail
           closed with the exact reason instead of booting on zero bytes. */
        sssv_native_platform_log("SSSV_NATIVE_GAME boot=rom-rejected", sssv_native_rom_problem());
        return 1;
    }
    sssv_native_platform_log("SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native",
                            sssv_native_rom_path());
    func_80125950(0);
    return 0;
}

/* The game owns its own threads (thread1/thread6/thread7/thread9). The main
   thread is the renderer owner: it executes each graphics task the guest
   worker publishes. A short timeout keeps the loop responsive without busy
   waiting. */
extern "C" int sssv_native_game_run_frame(void) {
    (void)sssv_native_gfx_pump(2000000ULL); /* 2 ms */
    if (sssv_native_gfx_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=%s\n", sssv_native_gfx_failure_reason());
        fflush(stdout);
        return 1;
    }
    if (sssv_native_scheduler_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=scheduler\n");
        fflush(stdout);
        return 1;
    }
    /* A rejected DMA read zeroes the destination; let it stop the run instead
       of letting the game interpret zeroed segments as data. */
    if (sssv_native_rom_failures() != 0) {
        printf("SSSV_NATIVE_GAME failure reason=rom-read failures=%u\n",
               (unsigned)sssv_native_rom_failures());
        fflush(stdout);
        return 1;
    }
    return 0;
}

extern "C" void sssv_native_game_report(void) {
    sssv_native_gfx_report();
    sssvnx_gfx_token_report();
}
