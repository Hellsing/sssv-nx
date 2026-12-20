/*
 * Startup orchestration for automatic ROM discovery/verification and runtime
 * asset extraction / O2R archive bootstrap.  Runs on the main thread after
 * libultraship is initialized and before the game entrypoint starts threads.
 */
#include "sssv_startup.h"

#include <switch.h>

#include "sssvnx_paths.h"
#include "lus_platform.h"

#include <chrono>
#include <cstdio>
#include <cstring>

#include "platform.h"
#include "run_state.h"
#include "sssv_gui.h"
#include "startup_diag.h"
#include "sssvnx_archive.h"
#include "sssvnx_assets.h"
#include "sssvnx_rom.h"
#include "sssvnx_eeprom.h"

namespace {

using Clock = std::chrono::steady_clock;

struct ProgressContext {
    int interactive = 0;
    int gui_rc = 0;
    Clock::time_point last_draw;
    char last_phase[48] = "";
    int first = 1;
};

void copy_bounded(char* dst, size_t cap, const char* src) {
    if (dst == nullptr || cap == 0) return;
    size_t n = 0;
    if (src != nullptr) {
        while (src[n] != '\0' && n + 1 < cap) {
            dst[n] = src[n];
            ++n;
        }
    }
    dst[n] = '\0';
}

void progress_cb(void* user, const SssvnxArchiveProgress* p) {
    ProgressContext* pc = static_cast<ProgressContext*>(user);
    if (pc == nullptr || p == nullptr || !pc->interactive) return;
    if (pc->gui_rc != 0) return;
    const char* phase = p->phase != nullptr ? p->phase : "working";
    char detail[160];
    if (p->total > 0) {
        std::snprintf(detail, sizeof(detail), "%s: %u / %u assets", phase,
                      (unsigned)p->completed, (unsigned)p->total);
    } else {
        std::snprintf(detail, sizeof(detail), "%s", phase);
    }
    sssv_gui_show_progress(phase, p->completed, p->total, detail);
    const auto now = Clock::now();
    const bool phase_changed = std::strcmp(pc->last_phase, phase) != 0;
    const bool throttled =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - pc->last_draw).count() >= 45;
    if (pc->first || phase_changed || p->completed == p->total ||
        p->completed == 0 || throttled) {
        pc->first = 0;
        pc->last_draw = now;
        copy_bounded(pc->last_phase, sizeof(pc->last_phase), phase);
        const int tick = sssv_gui_tick();
        if (tick != 0) pc->gui_rc = tick;
    }
}

int pump_while_waiting() {
    const int rc = sssv_gui_tick();
    if (rc != 0) return rc > 0 ? 1 : -1;
    if (sssv_native_platform_poll_user_exit() != 0) return 1;
    if (sssv_diag_unavailable()) return -1;
    svcSleepThread(4000000ULL);
    return 0;
}

int fail_startup(const char* reason, const char* detail) {
    sssv_native_platform_log("SSSV_NATIVE_ASSETS_FAIL", detail != nullptr ? detail : reason);
    sssv_run_state_fail(reason);
    return -1;
}

int handle_gui_rc(int gui_rc) {
    if (gui_rc > 0) return 1;
    if (gui_rc < 0) return fail_startup("gui-tick", "startup-ui");
    return 0;
}

}  // namespace

extern "C" int sssv_native_startup_prepare(int bounded, const char* archive_path) {
    const int interactive = bounded ? 0 : 1;
    for (;;) {
        /* 1. ROM discovery/verification (explicit --rom override is exact; no
              fallback. Without --rom, scan canonical/cwd/argv0 directories). */
        int rom_rc = sssv_native_rom_load();
        if (rom_rc != 0) {
            if (!interactive) {
                sssv_diag_note("ROM_PROBLEM", sssv_native_rom_problem());
                sssv_native_platform_log("SSSV_NATIVE_GAME boot=rom-rejected",
                                         sssv_native_rom_problem());
                sssv_run_state_fail("game-boot-rom-rejected");
                return -1;
            }
            for (;;) {
                char problem[192];
                std::snprintf(problem, sizeof(problem), "ROM verification failed: %s",
                              sssv_native_rom_problem());
                sssv_gui_show_no_rom(problem);
                sssv_gui_clear_startup_action();
                int action = 0;
                for (;;) {
                    const int tick = pump_while_waiting();
                    if (tick == 1) return 1;
                    if (tick < 0) return fail_startup("gui-tick", "startup-ui");
                    action = sssv_gui_startup_action();
                    if (action != 0) break;
                }
                sssv_gui_clear_startup_action();
                if (action == 2) return 1;
                bool retry = false;
                for (int attempt = 0; attempt < 2; ++attempt) {
                    if (sssv_native_rom_retry() == 0) {
                        retry = true;
                        break;
                    }
                    /* Show updated problem and let the user choose again. */
                    break;
                }
                if (retry) break;
            }
        }
        sssv_diag_note("ROM_PROBLEM", "ok");
        const SssvnxRomInfo* info = sssv_native_rom_info();
        if (info == nullptr || sssv_native_rom_data() == nullptr) {
            return fail_startup("startup-rom", "rom-info-missing");
        }
        sssv_eeprom_set_protected_rom_path(info->path);

        /* 2. Validate or rebuild the local O2R archive, then decode all assets
              into BSS before any game thread can consume them. */
        const int rebuild = sssv_gui_take_rebuild_request(0);
        ProgressContext pc;
        pc.interactive = interactive;
        pc.last_draw = Clock::now() - std::chrono::seconds(1);
        if (interactive) {
            sssv_gui_show_progress("validate", 0, 0,
                                   rebuild ? "Rebuilding asset archive from verified ROM"
                                           : "Checking local asset archive");
            const int tick_rc = handle_gui_rc(sssv_gui_tick());
            if (tick_rc != 0) return tick_rc;
        }
        SssvnxAssetStoreResult result;
        std::memset(&result, 0, sizeof(result));
        char reason[128] = "";
        const int store_rc = sssvnx_asset_store_boot_ex(
            archive_path, SSSVNX_GAME_LEGACY_ARCHIVE_PATH,
            sssv_native_rom_data(), sssv_native_rom_size(),
            info->sha256_hex, rebuild, g_sssvnx_assets, g_sssvnx_asset_count,
            &g_sssvnx_asset_recipes, progress_cb, &pc, &result,
            reason, sizeof(reason));
        if (store_rc == 0 && rebuild) {
            (void)sssv_gui_take_rebuild_request(1);
        }
        const int store_gui_rc = handle_gui_rc(pc.gui_rc);
        if (store_gui_rc != 0) return store_gui_rc;
        if (store_rc != 0) {
            char detail[192];
            std::snprintf(detail, sizeof(detail), "asset-store reason=%s",
                          reason[0] != '\0' ? reason : "unknown");
            sssv_native_platform_log("SSSV_NATIVE_ASSETS_REJECT", detail);
            if (!interactive) {
                return fail_startup("asset-store", detail);
            }
            for (;;) {
                char problem[192];
                std::snprintf(problem, sizeof(problem),
                              "Asset archive could not be prepared (%.100s).\n"
                              "The verified ROM is present; retry or exit.",
                              detail);
                sssv_gui_show_error(problem);
                sssv_gui_clear_startup_action();
                int action = 0;
                for (;;) {
                    const int tick = pump_while_waiting();
                    if (tick == 1) return 1;
                    if (tick < 0) return fail_startup("gui-tick", "startup-ui");
                    action = sssv_gui_startup_action();
                    if (action != 0) break;
                }
                sssv_gui_clear_startup_action();
                if (action == 2) return 1;
                break;
            }
            continue; /* Retry ROM/archive bootstrap from a clean attempt. */
        }
        /* 3. Mount the validated archive through the SDK resource manager
              (read-only, SDK-compatible manifest) only after strict validation
              and full decode succeeded. */
        if (sssv_native_lus_mount_archive(archive_path) != 0) {
            return fail_startup("asset-mount", "sdk-resource-manager");
        }
        /* 4. Publish verification/archive facts and start gameplay. */
        const char* source = result.rebuilt ? "rebuilt"
                              : (result.migrated_legacy ? "migrated" : "archive");
        std::printf("SSSV_NATIVE_ASSETS_READY source=%s recovered_backup=%d "
                    "migrated_legacy=%d entries=%u version=%u bytes=%llu sha256=%s\n",
                    source, result.recovered_backup, result.migrated_legacy,
                    (unsigned)result.info.asset_count,
                    (unsigned)result.info.version,
                    (unsigned long long)result.info.total_bytes,
                    result.info.rom_sha256);
        std::fflush(stdout);
        sssv_gui_set_game_data(sssv_native_rom_path(), info->sha256_hex,
                               sssvnx_rom_order_name(info->order), archive_path,
                               result.info.version, result.info.asset_count,
                               result.info.entry_count, result.info.file_size,
                               result.info.total_bytes, 1, result.rebuilt,
                               result.recovered_backup);
        sssv_gui_begin_gameplay();
        return 0;
    }
}
