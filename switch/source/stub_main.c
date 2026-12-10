//---------------------------------------------------------------------------------
// SSSVRecomp-NX — M03 link stub
//
// Proves the CMake + devkitA64 path and NRO packaging before the runtime and
// renderer are linked in T03–T06. No game code, no ROM, no runtime libraries.
//---------------------------------------------------------------------------------

#include <stdio.h>
#include <switch.h>

#ifndef SSSVNX_BUILD_ID
#define SSSVNX_BUILD_ID "m03-stub"
#endif

int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);

    PadState pad;
    padInitializeDefault(&pad);

    printf("SSSVRecomp-NX\n");
    printf("M03 link stub\n");
    printf("build: %s\n", SSSVNX_BUILD_ID);
    printf("PLUS = exit\n\n");

    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;

        consoleUpdate(NULL);
    }

    consoleExit(NULL);
    return 0;
}
