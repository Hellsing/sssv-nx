// SSSVRecomp-NX 2026-12-11 (T05b) — shared synthetic F3DEX content.
//
// The same display lists, matrices, vertices and RGBA16 texture are used by
// the direct RT64 frame target and by the Runtime RendererContext target. The
// data is authored here; it contains no ROM-derived bytes.

#pragma once

#include <cstdint>

namespace sssvnx::synthetic {
    constexpr uint32_t kRdramSize = 8 * 1024 * 1024;
    constexpr uint32_t kDisplayListAddress = 0x00100000;
    constexpr uint32_t kVertexAddress = 0x00110000;
    constexpr uint32_t kMatrixAddress = 0x00111000;
    constexpr uint32_t kViewportAddress = 0x00112000;
    constexpr uint32_t kFramebufferAddress = 0x00300000;
    constexpr uint32_t kFramebufferWidth = 320;
    constexpr uint32_t kFramebufferHeight = 240;
    constexpr uint32_t kTextureAddress = 0x00200000;
    constexpr uint32_t kTextureSize = 16;
    constexpr uint32_t kUcodeAddress = 0x00140000;
    constexpr uint32_t kUcodeSize = 0x1400;
    constexpr uint32_t kUcodeDataAddress = 0x00150000;
    constexpr uint32_t kUcodeDataSize = 0x800;
    constexpr uint32_t kTaskAddress = 0x00160000;

    // Builds a red fill, then optionally a white triangle at `triangleLeft`.
    // Returns the display-list size in bytes, or 0 on a builder failure.
    uint64_t BuildDisplayList(uint8_t *rdram, uint32_t triangleLeft, bool withTriangle);

    // Builds a black fill and the four-region RGBA16 textured quad.
    uint64_t BuildTexturedDisplayList(uint8_t *rdram);

    // Deterministic, clearly non-ROM microcode image. It intentionally does
    // not match RT64's GBI database; the Runtime fixture uses it to prove the
    // selection boundary rejects unknown content before a documented fallback.
    void WriteSyntheticUcode(uint8_t *rdram);
}
