//---------------------------------------------------------------------------------
// SSSVRecomp-NX — M01 toolchain smoke test
//
// Skeleton derived from the official libnx application template shipped with
// devkitPro switch-examples 20260201-1:
//   /opt/devkitpro/examples/switch/templates/application/source/main.c
//
// Project additions: identification banner, build identifier, frame heartbeat,
// controller button mask, PLUS exit. No game code, no ROM, no runtime or
// renderer libraries — this is a platform smoke test only.
//
// M01 smoke test only. Production build root is switch/CMakeLists.txt (M03).
//---------------------------------------------------------------------------------

#include <stdio.h>
#include <switch.h>

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "unknown"
#endif

#ifndef SSSVNX_BUILD_UTC
#define SSSVNX_BUILD_UTC "unknown"
#endif

int main(int argc, char* argv[])
{
    // Text console; same choice as the upstream template.
    consoleInit(NULL);

    // Single player, standard controller styles; reads handheld mode too.
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);

    PadState pad;
    padInitializeDefault(&pad);

    printf("SSSVRecomp-NX\n");
    printf("M01 toolchain smoke test\n");
    printf("build: %s / %s\n", SSSVNX_BUILD_ID, SSSVNX_BUILD_UTC);
    printf("PLUS = exit\n\n");

    u64 frame = 0;
    u64 lastButtons = 0;

    while (appletMainLoop())
    {
        padUpdate(&pad);

        const u64 kDown = padGetButtonsDown(&pad);
        const u64 buttons = padGetButtons(&pad);

        // Print the held-button mask whenever it changes: proves input reaches
        // the application without flooding the console.
        if (buttons != lastButtons)
        {
            printf("buttons down: 0x%016llx\n", (unsigned long long)buttons);
            lastButtons = buttons;
        }

        if (kDown & HidNpadButton_Plus)
        {
            // Present the final mask line before returning to hbmenu.
            consoleUpdate(NULL);
            break;
        }

        // Heartbeat once per 60 frames (~1 s at 60 Hz): proves the loop runs.
        if ((frame % 60) == 0)
            printf("loop: %llu\n", (unsigned long long)frame);

        frame++;
        consoleUpdate(NULL);
    }

    // Release console resources before returning to hbmenu.
    consoleExit(NULL);
    return 0;
}
