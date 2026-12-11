// SSSVRecomp-NX autonomous recovery NRO.
//
// Launched only when the HIL HTTP control plane is wedged but Sphaira's
// netloader still accepts. It requires an explicit confirmation argument and
// calls spsmShutdown(true) to reboot the console back into the known-good CFW
// configuration. No boot files, sysmodule contents or clock settings change.

#include <switch.h>

#include <cstdio>
#include <cstring>

int main(int argc, char **argv) {
    consoleInit(nullptr);
    bool confirm = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strncmp(argv[i], "--confirm-reboot=", 17) == 0) confirm = true;
    }
    std::printf("SSSVNX recovery reboot NRO\n");
    std::printf("REBOOT_CONFIRM=%d\n", confirm ? 1 : 0);
    if (!confirm) {
        std::printf("RESULT: FAIL no --confirm-reboot argument\n");
        std::fflush(stdout);
        consoleExit(nullptr);
        return 2;
    }
    std::printf("REBOOT_REQUESTED\n");
    std::fflush(stdout);
    Result rc = spsmInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = spsmShutdown(true);
    }
    std::printf("REBOOT_FAILED rc=0x%08X\n", rc);
    std::fflush(stdout);
    consoleExit(nullptr);
    return 1;
}
