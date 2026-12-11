/**
 * @file main.cpp
 * @brief C3/C5/C6 RT64-shaped performance feasibility probe entry point.
 *
 * One NRO, three bounded test families selected by `--test=`:
 *   c3 - pipeline-cache scenarios A/B/C/D (8 genuine RT64 uber states)
 *   c5 - descriptor/resource lifetime churn (10/100/1000 staged)
 *   c6 - runtime specialisation + texture-decode compute
 *
 * It reuses the frozen V03/V04 probe's device bring-up and layout builders
 * (source-shared, never the frozen NRO), so the layouts under test are the
 * exact ones V03 validated. Writes `sdmc:/rt64-vk.log` (truncated per run).
 */

#include "probe.h"
#include "v03.h"
#include "c3.h"
#include "c5.h"
#include "c6.h"

#include <switch/crypto/sha256.h>

#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
u32 __nx_applet_type = AppletType_Application;
size_t __nx_heap_size = 0;
}

#ifndef SSSVNX_PROBE_ID
#define SSSVNX_PROBE_ID "unknown"
#endif

/* v03.cpp builds the RT64 layouts; its public entry points live there without
 * a header declaration (the frozen V03/V04 probe declares them locally too). */
void v03_create_small_layouts();
bool v03_create_rt64_layouts();
void v03_destroy();

static bool g_console = false;

static bool
hash_file_sha256(const char *path, char out[65])
{
    std::FILE *f = std::fopen(path, "rb");
    if (f == nullptr)
        return false;
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    uint8_t buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
        sha256ContextUpdate(&ctx, buf, n);
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    if (!ok)
        return false;
    uint8_t digest[32];
    sha256ContextGetHash(&ctx, digest);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hex[digest[i] >> 4];
        out[i * 2 + 1] = hex[digest[i] & 0xF];
    }
    out[64] = '\0';
    return true;
}

static std::string
arg_value(int argc, char **argv, const char *prefix)
{
    const size_t n = std::strlen(prefix);
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], prefix, n) == 0)
            return argv[i] + n;
    }
    return {};
}

static bool
has_arg(int argc, char **argv, const char *name)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0)
            return true;
    }
    return false;
}

static int
connect_nxlink_with_retry()
{
    for (int i = 0; i < 24; ++i) {
        const int fd = nxlinkConnectToHost(true, true);
        if (fd >= 0)
            return fd;
        svcSleepThread(250'000'000ULL);
    }
    return -1;
}

int
main(int argc, char *argv[])
{
    consoleInit(nullptr);
    g_console = true;
    const Result auto_sleep_rc = appletSetAutoSleepDisabled(true);
    socketInitializeDefault();
    const int nxlink_socket = connect_nxlink_with_retry();

    const std::string test = arg_value(argc, argv, "--test=");
    const std::string run_id = arg_value(argc, argv, "--run-id=");
    const std::string scenario = arg_value(argc, argv, "--scenario=");
    const bool cache_write = has_arg(argc, argv, "--cache-write");
    const bool auto_exit = has_arg(argc, argv, "--auto-exit");

    std::FILE *f = std::fopen("sdmc:/rt64-vk.log", "w");
    if (f) {
        std::fprintf(f, "SSSVRecomp-NX C3/C5/C6 RT64 performance probe\n");
        std::fclose(f);
    }

    probe_log("=== SSSVRecomp-NX C3/C5/C6 RT64 performance feasibility ===");
    probe_log("[i] probe id: %s", SSSVNX_PROBE_ID);
    probe_log("[i] test: %s", test.empty() ? "(missing --test)" : test.c_str());
    probe_log("[i] auto-sleep disabled: %d", R_SUCCEEDED(auto_sleep_rc) ? 1 : 0);
    probe_log("[i] driver: NVK 25.0.7 (Option P prebuilt ICD archive)");
    probe_log("[i] nxlink socket: %d", nxlink_socket);
    if (!run_id.empty())
        probe_log("RUN_ID=%s", run_id.c_str());
    for (int i = 0; i < argc; i++)
        probe_log("ARGV[%d]=%s", i, argv[i]);
    char self_sha[65] = {};
    if (hash_file_sha256(argv[0], self_sha))
        probe_log("SELF_SHA256=%s", self_sha);

    const double start = probe_ms();
    bool ran = false;

    if (!sssv_load_global()) {
        probe_log("[X] global Vulkan entry points unavailable");
    } else if (!probe_init_vulkan()) {
        probe_log("[X] device bring-up failed");
    } else {
        if (test == "c3") {
            /* The common layout carries 18 immutable samplers created by the
             * small-layout builder; skipping it passes null samplers and wedges
             * the driver. Always build both. */
            v03_create_small_layouts();
            if (v03_create_rt64_layouts())
                ran = c3_run(scenario, cache_write, run_id);
        } else if (test == "c5") {
            v03_create_small_layouts();
            if (v03_create_rt64_layouts()) {
                const std::string iterations = arg_value(argc, argv, "--iterations=");
                ran = c5_run(iterations);
            }
        } else if (test == "c6") {
            v03_create_small_layouts();
            if (v03_create_rt64_layouts())
                ran = c6_run();
        } else {
            probe_log("[X] unknown --test value; expected c3, c5 or c6");
        }

        const double elapsed = probe_ms() - start;
        probe_log("[i] elapsed %.1f ms, checks=%d failures=%d", elapsed,
                  probe_checks(), probe_failures());
    }

    /* Teardown before RESULT: a hang or crash during teardown must not be
     * reported as a completed run. */
    v03_destroy();
    probe_shutdown_vulkan();
    probe_log("RESULT: %s checks=%d failures=%d",
              (ran && probe_failures() == 0) ? "PASS" : "FAIL", probe_checks(),
              probe_failures());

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
    if (nxlink_socket >= 0)
        close(nxlink_socket);
    socketExit();
    appletSetAutoSleepDisabled(false);
    if (g_console) {
        consoleExit(nullptr);
        g_console = false;
    }
    return (ran && probe_failures() == 0) ? 0 : 1;
}
