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

#include <cstdio>
#include <cstring>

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

int
main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    consoleInit(nullptr);
    g_console = true;

    /* Fresh log per run so the harness reads only this run's evidence. */
    std::FILE *f = std::fopen("sdmc:/rt64-vk.log", "w");
    if (f) {
        std::fprintf(f, "SSSVRecomp-NX RT64 Vulkan feasibility probe\n");
        std::fclose(f);
    }

    probe_log("=== SSSVRecomp-NX V03/V04 RT64 Vulkan feasibility ===");
    probe_log("[i] probe id: %s", SSSVNX_PROBE_ID);
    probe_log("[i] driver: NVK 25.0.7 (Option P prebuilt ICD archive)");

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

    if (g_console) {
        consoleExit(nullptr);
        g_console = false;
    }
    return probe_failures() == 0 ? 0 : 1;
}
