// SSSVRecomp-NX 2026-12-11 (T05b) — native RT64 frame target entry point.
//
// No console is created: the VI surface must be the first owner of the default
// NWindow (the V02 hardware result). Logs go over nxlink and to a durable SD
// file. Application memory is requested explicitly for the NVK bring-up.

#include "frame_driver.h"

#include <switch.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include <sys/stat.h>

extern "C" {
    u32 __nx_applet_type = AppletType_Application;
    size_t __nx_heap_size = 0;
}

namespace {
    std::FILE *g_log = nullptr;

    std::string ArgValue(int argc, char **argv, const char *prefix) {
        const size_t length = std::strlen(prefix);
        for (int i = 1; i < argc; i++) {
            if (std::strncmp(argv[i], prefix, length) == 0) {
                return argv[i] + length;
            }
        }
        return {};
    }

    int ConnectNxlink() {
        for (int i = 0; i < 24; i++) {
            const int fd = nxlinkConnectToHost(true, true);
            if (fd >= 0) {
                return fd;
            }
            svcSleepThread(250'000'000ULL);
        }
        return -1;
    }

    void WaitForExit() {
        PadState pad;
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&pad);

        // Bounded: an unattended harness must not leave the title running.
        for (int i = 0; i < 600; i++) {
            padUpdate(&pad);
            if ((padGetButtonsDown(&pad) & HidNpadButton_Plus) != 0) {
                break;
            }
            svcSleepThread(16'000'000ULL);
        }
    }
}

extern "C" void sssvnx_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    std::printf("\n");
    va_end(args);
    std::fflush(stdout);

    if (g_log != nullptr) {
        va_start(args, format);
        std::vfprintf(g_log, format, args);
        std::fprintf(g_log, "\n");
        va_end(args);
        std::fflush(g_log);
    }
}

int main(int argc, char **argv) {
    appletSetAutoSleepDisabled(true);

    socketInitializeDefault();
    const int nxlink_fd = ConnectNxlink();

    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/sssvnx-t05b", 0777);
    g_log = std::fopen("sdmc:/switch/sssvnx-t05b/rt64-frame.log", "w");
    if (g_log == nullptr) {
        // The switch/ tree may not be writable on a fresh card; the root is.
        g_log = std::fopen("sdmc:/rt64-frame-t05b.log", "w");
    }

    const std::string run_id_text = ArgValue(argc, argv, "--run-id=");
    uint32_t run_id = 0;
    for (char c : run_id_text) {
        run_id = (run_id * 131U) + uint8_t(c);
    }

    sssvnx_log("=== SSSVRecomp-NX T05b RT64 frame ===");
    sssvnx_log("[i] build: %s", SSSVNX_PROBE_ID);
    sssvnx_log("[i] nxlink fd: %d", nxlink_fd);
    sssvnx_log("[i] auto-sleep disabled: %d", 1);
    if (!run_id_text.empty()) {
        sssvnx_log("RUN_ID=%s", run_id_text.c_str());
    }

    const sssvnx::FrameRunResult result = sssvnx::RunSyntheticRt64Frame(run_id);

    sssvnx_log("SUMMARY: setup=%d gbi=%d frames=%d checks=%u failures=%u size=%ux%u red=%u white=%u black=%u",
        result.setup_ok ? 1 : 0,
        result.gbi_ok ? 1 : 0,
        result.frames_ok ? 1 : 0,
        result.checks,
        result.failures,
        result.width,
        result.height,
        result.red_pixels,
        result.white_pixels,
        result.black_pixels);

    WaitForExit();

    sssvnx_log("EXIT: clean");
    sssvnx_log("APP_EXIT=clean");
    if (g_log != nullptr) {
        std::fclose(g_log);
        g_log = nullptr;
    }

    socketExit();
    appletSetAutoSleepDisabled(false);
    return result.failures == 0 ? 0 : 1;
}
