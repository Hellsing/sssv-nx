/**
 * @file mem_probe_switch.cpp
 * @brief Nintendo Switch entry point for the M03 runtime-memory probe.
 *
 * Allocates one 64 MiB backing buffer, runs the shared probe core and writes
 * the report to both the console and `sdmc:/mem_probe.log`.
 *
 * Launch in title override (application) mode: the applet heap is too small
 * for a 64 MiB allocation plus the application's own memory.
 */

#include <switch.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "mem_probe_core.h"
#include "mem_semantics.h"

extern "C" {
u32 __nx_applet_type = AppletType_Application;
size_t __nx_heap_size = 0; /* request all available application memory */
}

namespace {

FILE *g_log = nullptr;

void write_both(const char *line, void *) {
    std::printf("%s\n", line);
    if (g_log != nullptr) {
        std::fprintf(g_log, "%s\n", line);
        std::fflush(g_log);
    }
}

const char *applet_type_name(AppletType type) {
    switch (type) {
    case AppletType_None: return "None";
    case AppletType_SystemApplet: return "SystemApplet";
    case AppletType_LibraryApplet: return "LibraryApplet";
    case AppletType_OverlayApplet: return "OverlayApplet";
    case AppletType_SystemApplication: return "SystemApplication";
    case AppletType_Application: return "Application";
    default: return "Unknown";
    }
}

void wait_for_exit() {
    std::printf("\nPress + to exit.\n");
    consoleUpdate(nullptr);

    PadState pad;
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(nullptr);
    }
}

} // namespace

int main() {
    consoleInit(nullptr);

    g_log = std::fopen("sdmc:/mem_probe.log", "w");
    std::printf("=== SSSVRecomp-NX M03 runtime-memory probe ===\n");
    std::printf("applet_type=%s\n", applet_type_name(appletGetAppletType()));

    u64 total_memory = 0;
    u64 used_memory = 0;
    if (R_SUCCEEDED(svcGetInfo(&total_memory, InfoType_TotalMemorySize,
                               CUR_PROCESS_HANDLE, 0)))
        std::printf("svcGetInfo total_memory=%llu bytes\n",
                    static_cast<unsigned long long>(total_memory));
    if (R_SUCCEEDED(svcGetInfo(&used_memory, InfoType_UsedMemorySize,
                               CUR_PROCESS_HANDLE, 0)))
        std::printf("svcGetInfo used_memory=%llu bytes\n",
                    static_cast<unsigned long long>(used_memory));

    std::printf("requested backing=%u MiB alignment=4096\n",
                sssv::memprobe::kRdramMib);

    auto *rdram = static_cast<uint8_t *>(
        aligned_alloc(4096, sssv::memprobe::kRdramSize));
    if (rdram == nullptr) {
        std::printf("[X] 64 MiB aligned_alloc failed\n");
        if (g_log != nullptr)
            std::fprintf(g_log, "[X] 64 MiB aligned_alloc failed\n");
        wait_for_exit();
        if (g_log != nullptr)
            std::fclose(g_log);
        consoleExit(nullptr);
        return 2;
    }

    std::memset(rdram, 0, sssv::memprobe::kRdramSize);
    const int failures = sssv::memprobe::run_mem_probe(
        rdram, sssv::memprobe::kRdramSize, write_both, nullptr);

    std::free(rdram);

    std::printf("\n[mem-probe] exit failures=%d\n", failures);
    if (g_log != nullptr) {
        std::fprintf(g_log, "\n[mem-probe] exit failures=%d\n", failures);
        std::fflush(g_log);
    }

    wait_for_exit();
    if (g_log != nullptr)
        std::fclose(g_log);
    consoleExit(nullptr);
    return failures == 0 ? 0 : 1;
}
