/*
 * Host regression for the static F3DEX/RDP acceptance table used by the guest
 * worker. It must not call GfxGetOpcodeName, whose ucode index belongs to the
 * renderer.
 */

#include "../src/f3dex_accept.h"

#include <cstdio>

namespace {
int g_checks = 0;
int g_failures = 0;

void CheckOpcode(int opcode, bool expected, const char* what) {
    ++g_checks;
    const bool actual = sssv_native::AcceptF3dexOpcode(static_cast<int8_t>(opcode)) != 0;
    if (actual != expected) {
        ++g_failures;
        std::printf("FAIL: %s (0x%02X expected %s)\n", what, opcode, expected ? "accept" : "reject");
    }
}
}  // namespace

int main() {
    CheckOpcode(0x00, true, "G_SPNOOP");
    CheckOpcode(0x01, true, "G_MTX");
    CheckOpcode(0x03, true, "G_MOVEMEM");
    CheckOpcode(0x04, true, "G_VTX");
    CheckOpcode(0x06, true, "G_DL");
    CheckOpcode(0xB1, true, "G_TRI2");
    CheckOpcode(0xB8, true, "G_ENDDL");
    CheckOpcode(0xBC, true, "G_MOVEWORD");
    CheckOpcode(0xBF, true, "G_TRI1");
    CheckOpcode(0xC0, true, "G_NOOP");
    CheckOpcode(0xE4, true, "G_TEXRECT");
    CheckOpcode(0xE7, true, "G_RDPPIPESYNC");
    CheckOpcode(0xFF, true, "G_SETCIMG");
    CheckOpcode(0x34, true, "G_INVALTEXCACHE");
    CheckOpcode(0x37, true, "G_TEXRECT_WIDE");
    CheckOpcode(0x38, true, "G_FILLWIDERECT");

    CheckOpcode(0x02, false, "reserved 0x02");
    CheckOpcode(0x05, false, "reserved 0x05");
    CheckOpcode(0x09, false, "G_SPRITE2D_BASE");
    CheckOpcode(0x0A, false, "G_SPRITE2D_SCALEFLIP");
    CheckOpcode(0x0B, false, "G_SPRITE2D_DRAW");
    CheckOpcode(0xAF, false, "G_LOAD_UCODE is consumed by the translator");
    CheckOpcode(0xB0, false, "G_BRANCH_Z");
    CheckOpcode(0xB3, false, "G_RDPHALF_2");
    CheckOpcode(0xF1, false, "unassigned RDP command");

    std::printf("RESULT: %s checks=%d failures=%d\n", g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
