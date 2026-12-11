/**
 * @file main.cpp
 * @brief V03/V04 RT64-on-NVK feasibility probe entry point.
 *
 * Offscreen only: no VI surface and no swapchain. V01/V02 already proved the
 * presentation path; this probe answers whether RT64's descriptor layouts,
 * pipelines and genuine shaders execute correctly on the same driver.
 *
 * Writes `sdmc:/rt64-vk.log` (truncated per run) and prints to the console.
 */

#include "probe.h"

#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
/* Request application memory: the toolchain's default applet heap is far
 * smaller than what the driver needs during bring-up. */
u32 __nx_applet_type = AppletType_Application;
size_t __nx_heap_size = 0;
}

#ifndef SSSVNX_PROBE_ID
#define SSSVNX_PROBE_ID "unknown"
#endif

void v03_run_caps();
void v03_create_small_layouts();
bool v03_create_rt64_layouts();
void v03_run_texture_worst_case();
void v03_destroy();
void v04_run_all();
void v04_run_raster();
void v05_run();
void v06_run();

static bool g_console = false;

static std::string arg_value(int argc, char **argv, const char *prefix) {
    const size_t n = std::strlen(prefix);
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], prefix, n) == 0) return argv[i] + n;
    }
    return {};
}

static bool has_arg(int argc, char **argv, const char *name) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return true;
    }
    return false;
}

static int connect_nxlink_with_retry() {
    for (int i = 0; i < 24; ++i) {
        const int fd = nxlinkConnectToHost(true, true);
        if (fd >= 0) return fd;
        svcSleepThread(250'000'000ULL);
    }
    return -1;
}

int
main(int argc, char *argv[])
{
    consoleInit(nullptr);
    g_console = true;
    /* A sleeping panel makes the readback screenshots fail; hold the app awake
     * for the bounded run. App-scoped, not a system sleep-setting change. */
    const Result auto_sleep_rc = appletSetAutoSleepDisabled(true);
    socketInitializeDefault();
    const int nxlink_socket = connect_nxlink_with_retry();
    const std::string run_id = arg_value(argc, argv, "--run-id=");
    const bool auto_exit = has_arg(argc, argv, "--auto-exit");

    /* Fresh log per run so the harness reads only this run's evidence. */
    std::FILE *f = std::fopen("sdmc:/rt64-vk.log", "w");
    if (f) {
        std::fprintf(f, "SSSVRecomp-NX RT64 Vulkan feasibility probe\n");
        std::fclose(f);
    }

    probe_log("=== SSSVRecomp-NX V03/V04/V06 RT64 Vulkan feasibility ===");
    probe_log("[i] probe id: %s", SSSVNX_PROBE_ID);
    probe_log("[i] auto-sleep disabled: %d", R_SUCCEEDED(auto_sleep_rc) ? 1 : 0);
    probe_log("[i] driver: NVK 25.0.7 (Option P prebuilt ICD archive)");
    probe_log("[i] nxlink socket: %d", nxlink_socket);
    if (!run_id.empty()) {
        probe_log("RUN_ID=%s", run_id.c_str());
    }

    const double start = probe_ms();

    if (!sssv_load_global()) {
        probe_log("[X] global Vulkan entry points unavailable");
        probe_log("RESULT: FAIL checks=0 failures=1");
    } else if (!probe_init_vulkan()) {
        probe_log("[X] device bring-up failed");
        probe_log("RESULT: FAIL checks=%d failures=%d", probe_checks(),
                  probe_failures());
    } else {
        v03_run_caps();
        v03_create_small_layouts();
        v04_run_all();

        /* The 66-range common set and the raster pipeline are attempted only
         * after the compute/graphics fixtures have produced evidence: a driver
         * hang in descriptor-set-layout creation would otherwise cost the whole
         * run. */
        const bool raster_ready = v03_create_rt64_layouts();
        v03_run_texture_worst_case();
        if (raster_ready)
            v04_run_raster();
        if (raster_ready)
            v06_run();

        /* V05 measures the same driver only when V03/V04 produced no failures;
         * a performance number on a broken execution path is not actionable. */
        if (probe_failures() == 0)
            v05_run();
        else
            probe_log("[!] V05 skipped: %d failure(s) in V03/V04",
                      probe_failures());

        const double elapsed = probe_ms() - start;
        probe_log("[i] elapsed %.1f ms, checks=%d failures=%d", elapsed,
                  probe_checks(), probe_failures());
        probe_log("RESULT: %s checks=%d failures=%d",
                  probe_failures() == 0 ? "PASS" : "FAIL", probe_checks(),
                  probe_failures());

        v03_destroy();
        probe_shutdown_vulkan();
    }

    /* Keep the console visible until the operator or harness presses +. */
    if (!auto_exit) {
        PadState pad;
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&pad);
        probe_log("Press + to exit.");

        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
                break;
            svcSleepThread(16000000ULL);
            consoleUpdate(nullptr);
        }
    }

    probe_log("APP_EXIT=clean");
    if (nxlink_socket >= 0) {
        close(nxlink_socket);
    }
    socketExit();
    appletSetAutoSleepDisabled(false);
    if (g_console) {
        consoleExit(nullptr);
        g_console = false;
    }
    return probe_failures() == 0 ? 0 : 1;
}
