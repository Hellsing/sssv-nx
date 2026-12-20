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

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "gfx_bridge.h"
#include "platform.h"
#include "run_state.h"
#include "sssvnx_eeprom.h"
#include "sssvnx_level.h"
#include "sssvnx_rom.h"
#include "sssv_gui.h"
#include "startup_diag.h"
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
#include "sssvnx_audio_hooks.h"
#include "audio_bridge.h"
#endif
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
#include "native_snapshot.h"
#endif

static void sssv_native_fail_token(const char* kind, const char* label,
                                   const char* reason);

extern "C" {
/* main_1050.c */
void func_80125950(int arg0);
/* staged static-token table, asset symbol table and registry */
#include "sssvnx_gfx_token.h"
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
static void* sssv_audio_resolve_output(uint32_t token) {
    return sssvnx_gfx_resolve(token);
}
static void sssv_audio_failure_hook(const char* reason) {
    sssv_native_fail_token("audio", "audio_runtime", reason);
}
#endif
void sssvnx_gfx_token_init(void);
void sssvnx_register_static_symbols(void);
void sssvnx_register_asset_symbols(void);
void sssvnx_gfx_register_be_range(const void* base, size_t bytes);
/* gfx_submit.cpp */
int sssv_native_gfx_pump(uint64_t timeout_ns);
void sssv_native_gfx_report(void);
int sssv_native_gfx_failed(void);
const char* sssv_native_gfx_failure_reason(void);
/* controller_bridge.cpp */
int sssv_native_input_preinit(void);
/* framebuffer_sync.cpp / gfx_submit.cpp */
void sssv_native_framebuffer_sync_reset(void);
void sssv_native_framebuffer_install_service(void);
/* ROM-loaded segment buffers (src.us/buffers). */
extern unsigned char gfxdlist[320000];
extern unsigned char gfxanim[95520];
extern unsigned char gfxspecific[SSSVNX_LEVEL_OBJECTS_CAPACITY];
}

extern "C" int sssv_native_game_boot(void) {
    /* Reset the guest<->renderer framebuffer sync handshake and install the
       renderer-owner readback service before any game thread can consume a
       previous framebuffer. */
    sssv_native_framebuffer_sync_reset();
    sssv_native_framebuffer_install_service();
    /* LUS controller mappings are main-thread-owned state. Initialize them on
       this thread before func_80125950 spawns the game threads, so the guest
       osContInit path never mutates ControlDeck/ConsoleVariables while the
       main pump is reading them. */
    if (sssv_native_input_preinit() != 0) {
        sssv_run_state_fail("input-preinit");
        return 1;
    }
    sssvnx_gfx_token_init();
    sssvnx_register_static_symbols();
    sssvnx_register_asset_symbols();

    /* These buffers are filled from the big-endian cartridge image by
       load_ingame_objects/load_data_section. The translator must read their
       display lists and structured operands as big-endian. */
    sssvnx_gfx_register_be_range(gfxdlist, sizeof(gfxdlist));
    sssvnx_gfx_register_be_range(gfxanim, sizeof(gfxanim));
    sssvnx_gfx_register_be_range(gfxspecific, sizeof(gfxspecific));

    sssv_diag_record(SSSV_DIAG_GAME_ROM_ENTER, 0, 0);
    const int rom_rc = sssv_native_rom_load();
    sssv_diag_record(SSSV_DIAG_GAME_ROM_RETURN, rom_rc,
                     (int64_t)sssv_native_rom_failures());
    if (rom_rc != 0) {
        /* Without the verified cartridge image no segment can be read; fail
           closed with the exact reason instead of booting on zero bytes. */
        sssv_diag_note("ROM_PROBLEM", sssv_native_rom_problem());
        sssv_native_platform_log("SSSV_NATIVE_GAME boot=rom-rejected", sssv_native_rom_problem());
        sssv_run_state_fail("game-boot-rom-rejected");
        return 1;
    }
    {
        const SssvnxRomInfo* info = sssv_native_rom_info();
        if (info != nullptr) {
            sssv_eeprom_set_protected_rom_path(info->path);
        }
    }
    sssv_diag_note("ROM_PROBLEM", "ok");
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
    sssv_audio_runtime_reset();
    sssv_al_music_bridge_install();
    sssv_gui_apply_audio_settings();
    sssv_audio_runtime_set_rom(sssv_native_rom_data(), sssv_native_rom_size());
    sssv_audio_runtime_set_output_resolver(&sssv_audio_resolve_output);
    sssv_audio_runtime_set_failure_hook(&sssv_audio_failure_hook);
#endif
    sssv_native_platform_log("SSSV_NATIVE_GAME boot=func_80125950 entrypoint=native",
                            sssv_native_rom_path());
    sssv_diag_record(SSSV_DIAG_GAME_ENTRY_ENTER, 0, 0);
    func_80125950(0);
    /* func_80125950 returns after starting the game threads asynchronously.
       A sticky failure already recorded synchronously (for example a failed
       threadCreate/osStartThread in init2) must not be reported as a
       successful boot entry. Asynchronous failures remain caught by the main
       loop's run_state check. */
    const int entry_rc = sssv_run_state_failed() ? 1 : 0;
    sssv_diag_record(SSSV_DIAG_GAME_ENTRY_RETURN, entry_rc, 0);
    return entry_rc;
}

static void sssv_native_fail_token(const char* kind, const char* label,
                                   const char* reason) {
    char safe[48];
    size_t n = 0;
    if (reason != NULL) {
        for (size_t i = 0; reason[i] != '\0' && n + 1 < sizeof(safe); ++i) {
            const unsigned char c = (unsigned char)reason[i];
            safe[n++] = (c >= 0x20 && c <= 0x7E) ? (char)c : '_';
        }
    }
    safe[n] = '\0';
    const char* token = n != 0 ? safe : "decode";
    char sticky[96];
    std::snprintf(sticky, sizeof(sticky), "%s-%s", kind, token);
    std::printf("SSSV_NATIVE_FATAL %s reason=%s\n", label, token);
    std::fflush(stdout);
    sssv_run_state_fail(sticky);
}

extern "C" void sssv_native_level_fail(const char* reason) {
    sssv_native_fail_token("level", "level_load", reason);
}

extern "C" void sssv_native_text_fail(const char* reason) {
    sssv_native_fail_token("text", "text_load", reason);
}

/* The game owns its own threads (thread1/thread6/thread7/thread9). The main
   thread is the renderer owner: it executes each graphics task the guest
   worker publishes. A short timeout keeps the loop responsive without busy
   waiting. */
extern "C" int sssv_native_game_run_frame(void) {
    static uint64_t s_pump_calls = 0;
    ++s_pump_calls;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME_BODY,
                      SSSV_SNAP_PHASE_ENTER, nullptr);
#endif
    if (s_pump_calls == 1) {
        sssv_diag_record(SSSV_DIAG_FIRST_GFX_PUMP_ENTER, 0, 0);
        const int pump_rc = sssv_native_gfx_pump(2000000ULL); /* 2 ms */
        sssv_diag_record(SSSV_DIAG_FIRST_GFX_PUMP_RETURN, pump_rc, 0);
        std::printf("SSSV_NATIVE_PUMP first_rc=%d\n", pump_rc);
        std::fflush(stdout);
    } else {
        if (s_pump_calls <= 3) {
            std::printf("SSSV_NATIVE_PUMP call=%llu enter\n",
                        (unsigned long long)s_pump_calls);
            std::fflush(stdout);
        }
        const int pump_rc = sssv_native_gfx_pump(2000000ULL); /* 2 ms */
        if (s_pump_calls <= 3) {
            std::printf("SSSV_NATIVE_PUMP call=%llu rc=%d\n",
                        (unsigned long long)s_pump_calls, pump_rc);
            std::fflush(stdout);
        }
    }
    if (sssv_native_gfx_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=%s\n", sssv_native_gfx_failure_reason());
        fflush(stdout);
        sssv_run_state_fail("game-gfx");
        return 1;
    }
    if (sssv_native_scheduler_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=scheduler\n");
        fflush(stdout);
        sssv_run_state_fail("game-scheduler");
        return 1;
    }
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
    if (sssv_audio_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=audio reason=%s\n",
               sssv_audio_failure_reason());
        fflush(stdout);
        sssv_run_state_fail("game-audio");
        return 1;
    }
#endif
    /* A rejected DMA read performs no destination write; let it stop the run
       instead of letting the game interpret stale/partial segments as data. The
       DMA counter is owned by the PI wrapper, not by rom_loader.c. */
    if (sssv_native_dma_failures() != 0) {
        printf("SSSV_NATIVE_GAME failure reason=dma failures=%u\n",
               (unsigned)sssv_native_dma_failures());
        fflush(stdout);
        sssv_run_state_fail("game-dma");
        return 1;
    }
    if (sssv_native_rom_failures() != 0) {
        printf("SSSV_NATIVE_GAME failure reason=rom-read failures=%u\n",
               (unsigned)sssv_native_rom_failures());
        fflush(stdout);
        sssv_run_state_fail("game-rom-read");
        return 1;
    }
    if (sssv_eeprom_io_failed()) {
        printf("SSSV_NATIVE_GAME failure reason=save-io\n");
        fflush(stdout);
        sssv_run_state_fail("save-io");
        return 1;
    }
    if (sssv_run_state_failed()) {
        char reason[192];
        sssv_run_state_reason(reason, sizeof(reason));
        printf("SSSV_NATIVE_GAME failure reason=%s\n", reason);
        fflush(stdout);
        return 1;
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    sssv_snap_publish(SSSV_SNAP_OWNER_MAIN, SSSV_SNAP_STAGE_GAME_RUN_FRAME_BODY,
                      SSSV_SNAP_PHASE_RETURN, nullptr);
#endif
    return 0;
}

extern "C" void sssv_native_game_report(void) {
    sssv_eeprom_store_report();
    sssv_native_gfx_report();
#if defined(SSSVNX_NATIVE_AUDIO) && SSSVNX_NATIVE_AUDIO
    sssv_audio_report();
    sssv_native_audio_bridge_report();
#endif
    sssvnx_gfx_token_report();
    char reason[192];
    sssv_run_state_reason(reason, sizeof(reason));
    printf("SSSV_NATIVE_GAME_REPORT failures=%u first=%s dma=%u rom=%u\n",
           (unsigned)sssv_run_state_count(), reason,
           (unsigned)sssv_native_dma_failures(), (unsigned)sssv_native_rom_failures());
    fflush(stdout);
}
