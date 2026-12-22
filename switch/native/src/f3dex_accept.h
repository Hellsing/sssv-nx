#pragma once

/*
 * Static F3DEX/GBI1 opcode acceptance for the native translator.
 *
 * This mirrors the pinned Fast3D `f3dexHandlers` + `rdpHandlers` sets plus the
 * OTR handler opcode accepted through the native display list boundary
 * (`OTR_G_INVALTEXCACHE`). It is deliberately not `GfxGetOpcodeName`: that
 * reads the interpreter's mutable ucode index, which the guest worker must not
 * race with the renderer's frame. Keep this list in sync with the pinned
 * interpreter when the pin moves.
 */

#include <fast/lus_gbi.h>

#include <cstdint>

namespace sssv_native {

inline int AcceptF3dexOpcode(int8_t opcode) {
    using namespace Fast;
    switch (opcode) {
        case F3DEX_G_SPNOOP:
        case F3DEX_G_NOOP:
        case F3DEX_G_MTX:
        case F3DEX_G_MOVEMEM:
        case F3DEX_G_VTX:
        case F3DEX_G_DL:
        case F3DEX_G_TRI1:
        case F3DEX_G_CULLDL:
        case F3DEX_G_POPMTX:
        case F3DEX_G_MOVEWORD:
        case F3DEX_G_TEXTURE:
        case F3DEX_G_SETOTHERMODE_H:
        case F3DEX_G_SETOTHERMODE_L:
        case F3DEX_G_ENDDL:
        case F3DEX_G_SETGEOMETRYMODE:
        case F3DEX_G_CLEARGEOMETRYMODE:
        case F3DEX_G_RDPHALF_1:
        case F3DEX_G_MODIFYVTX:
        case F3DEX_G_TRI2:
        case F3DEX_G_QUAD:
        case RDP_G_SETCIMG:
        case RDP_G_SETZIMG:
        case RDP_G_SETTIMG:
        case RDP_G_SETCOMBINE:
        case RDP_G_SETENVCOLOR:
        case RDP_G_SETPRIMCOLOR:
        case RDP_G_SETBLENDCOLOR:
        case RDP_G_SETFOGCOLOR:
        case RDP_G_SETFILLCOLOR:
        case RDP_G_FILLRECT:
        case RDP_G_SETTILE:
        case RDP_G_LOADTILE:
        case RDP_G_LOADBLOCK:
        case RDP_G_SETTILESIZE:
        case RDP_G_LOADTLUT:
        case RDP_G_RDPSETOTHERMODE:
        case RDP_G_SETPRIMDEPTH:
        case RDP_G_SETSCISSOR:
        case RDP_G_SETCONVERT:
        case RDP_G_SETKEYR:
        case RDP_G_SETKEYGB:
        case RDP_G_RDPFULLSYNC:
        case RDP_G_RDPTILESYNC:
        case RDP_G_RDPPIPESYNC:
        case RDP_G_RDPLOADSYNC:
        case RDP_G_TEXRECTFLIP:
        case RDP_G_TEXRECT:
        case OTR_G_TEXRECT_WIDE:
        case OTR_G_FILLWIDERECT:
        case OTR_G_INVALTEXCACHE:
            return 1;
        default:
            return 0;
    }
}

}  // namespace sssv_native
