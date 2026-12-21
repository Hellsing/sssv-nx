/*
 * N64 F3DEX/F3DEX-GBI1 -> libultraship F3DGfx translation core.
 *
 * The original game builds 8-byte N64 Gfx packets and stores 32-bit N64
 * addresses in them (segmented or absolute). libultraship's Fast3D consumes
 * 16-byte F3DGfx packets whose operand words are native uintptr_t. This module
 * owns the conversion. It is platform-neutral: it has no libultraship or
 * Horizon dependency, so the address model can be proven on the host.
 *
 * Contract:
 *   * Each source packet is exactly 8 bytes (two u32 words).
 *   * Each destination packet is exactly 16 bytes (two uintptr_t words).
 *   * Scalar words are copied verbatim. Only operands classified as addresses
 *     by the active microcode are resolved.
 *   * Segmented tokens (high byte 0x01..0x0f) are resolved against the segment
 *     table that the stream itself sets with G_MOVEWORD/G_MW_SEGMENT.
 *   * Absolute tokens (0x80xxxxxx etc.) and dynamic tokens (0x10000000+,
 *     allocated by the game-side token registry for full-width host pointers)
 *     are resolved through the supplied resolver.
 *   * G_DL targets are translated recursively into the caller-provided arena,
 *     so nested 8-byte lists never reach Fast3D.
 *   * The source microcode is tracked separately from the emitted stream:
 *     F3DEX packets are forwarded and validated, a legacy Sprite2D section is
 *     expanded into standard F3DEX/RDP texture-load + textured-rectangle
 *     commands, and S2DEX or an unknown microcode fails closed. No raw
 *     Sprite2D command is ever emitted. G_SPRITE2D_BASE/SCALEFLIP/DRAW are
 *     only commands while the source microcode is Sprite2D; under F3DEX the
 *     same bytes mean the reserved 0x09 and G_CULLDL/G_POPMTX.
 *   * A failure is explicit: message, source offset, opcode, token, microcode.
 *     No partially translated list is returned as success.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sssv_native {

/* GBI1 (F3DEX, F3DEX_GBI without F3DEX_GBI_2) opcodes. */
enum Gbi1Opcode : uint32_t {
    kGbiMtx = 0x01,
    kGbiMovemem = 0x03,
    kGbiVtx = 0x04,
    kGbiDl = 0x06,
    kGbiSprite2DBase = 0x09,
    kGbiLoadUcode = 0xAF,
    kGbiRdpHalf1 = 0xB4,
    kGbiEndDl = 0xB8,
    kGbiMoveWord = 0xBC,
    kGbiSetTImg = 0xFD,
    kGbiSetZImg = 0xFE,
    kGbiSetCImg = 0xFF,
};

/* S2DEX opcodes that carry an address in w1 (the game's gs2dex.h values). */
enum GbiS2dOpcode : uint32_t {
    kGbiS2dBg1Cyc = 0x01,
    kGbiS2dBgCopy = 0x02,
    kGbiS2dObjRectangle = 0x03,
    kGbiS2dObjSprite = 0x04,
    kGbiS2dObjMoveMem = 0x05,
    kGbiS2dObjRectangleR = 0xB2,
    kGbiS2dObjLoadTxtr = 0xC1,
    kGbiS2dObjLoadTxSprite = 0xC2,
    kGbiS2dObjLoadTxRect = 0xC3,
    kGbiS2dObjLoadTxRectR = 0xC4,
};

enum GbiMoveWordIndex : uint32_t {
    kGbiMwSegment = 0x06,
};

enum class Microcode : uint8_t {
    F3DEX = 0,
    S2DEX = 1,
    /* The legacy Sprite2D ucode (`gspSprite2D_*`), not S2DEX
       (`gspS2DEX_fifo_*`). The pinned Fast3D tree has no Sprite2D handler. */
    SPRITE2D = 2,
};

/* One resolved address source. Returning nullptr is a hard failure. */
struct TokenResolver {
    void* user;
    void* (*resolve)(void* user, uint32_t token);
    /* Optional classifier: returns 0 F3DEX, 1 S2DEX, 2 SPRITE2D, -1 unknown.
       Required for every G_LOAD_UCODE in a list: an unknown or missing
       classifier fails closed instead of guessing F3DEX and executing a
       Sprite2D 0xBE/0xBD as CULLDL/POPMTX. */
    int (*classify_ucode)(void* user, const void* text);
    /* Optional byte-order query for a source list or an address operand. */
    int (*is_big_endian)(void* user, const void* target);
    /* Optional opcode acceptance. Return nonzero to accept. The translator
       calls this for every emitted command, including nested lists, so an
       unsupported command fails at its exact source offset. */
    int (*accept_opcode)(void* user, uint32_t opcode, Microcode microcode);
    /* Optional optional-HD texture lookup. Called for G_SETIMG after the
       source image pointer resolves; returns a stable "__OTR__..." resource
       string to substitute as the address operand, or nullptr to keep the
       stock pointer. With no callback the emitted stream is unchanged. */
    const char* (*texture_replacement)(void* user, const void* image,
                                       uint32_t w0) = nullptr;
};

struct Diagnostics {
    bool failed;
    char message[512];
    const void* list;
    uint32_t source_offset;
    uint32_t opcode;
    uint32_t token;
    Microcode microcode;
};

#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
constexpr uint32_t kMaxTextureOrigins = 4;
/* One emitted G_SETIMG command's bounded source provenance (diagnostic). */
struct TextureOrigin {
    const void* list;
    uint32_t source_offset;
    uint32_t opcode;
    uint32_t token;
    uintptr_t resolved;
    uintptr_t w0;
};
#endif

/* A translated list. words points into the caller's arena. */
struct TranslatedList {
    uint64_t* words;
    size_t word_count;
    /* Source microcode at the end of the list. The emitted stream is always
       F3DEX/RDP: a Sprite2D section is expanded, never forwarded. */
    Microcode final_microcode;
    bool microcode_changed;
    /* Bounded diagnostics (M04A N05). */
    uint32_t sprite_draws;      /* G_SPRITE2D_DRAW commands expanded */
    uint32_t sprite_rectangles; /* textured rectangles emitted for them */
    uint32_t output_packets;    /* 16-byte packets in the returned list */
    size_t arena_peak_words;    /* highest arena use during translation */
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    /* Bounded per-list geometry/texture command counters (diagnostic use). */
    uint32_t source_packets;
    uint32_t nested_lists;
    uint32_t max_depth;
    uint32_t vtx_commands;
    uint32_t tri_commands;
    uint32_t cull_commands;
    uint32_t texture_commands;
    /* Bounded provenance for the first few emitted G_SETIMG commands:
       source list identity, source offset, original token and resolved host
       pointer (diagnostic use only). */
    uint32_t texture_origin_count;
    TextureOrigin texture_origins[kMaxTextureOrigins];
#endif
};

/*
 * Translate a source list.
 *
 * source/list_bytes: top-level list; list_bytes must be a multiple of 8.
 * arena/arena_words: stable storage for all translated lists (top level and
 *                    every nested G_DL target). Must stay alive while Fast3D
 *                    consumes the result.
 * arena_used: in/out bump pointer. The caller may reuse the arena after the
 *             renderer has finished with every list produced from it.
 * out: receives the top-level list.
 * initial_microcode: the task's source microcode. F3DEX for a normal graphics
 *                    task; SPRITE2D when the task was built for the sprite
 *                    ucode. Both are expanded to an F3DEX/RDP output list.
 *
 * Returns false on the first unsupported or unresolved operand. The output is
 * then invalid and *arena_used is unchanged.
 */
bool TranslateList(const void* source, size_t list_bytes,
                   const TokenResolver& resolver,
                   uint64_t* arena, size_t arena_words, size_t* arena_used,
                   TranslatedList* out, Microcode initial_microcode,
                   Diagnostics* diag, bool emit_ucode_header = false);

/* Human-readable opcode name for logs and tests. */
const char* Gbi1OpcodeName(uint32_t opcode, Microcode microcode);

}  // namespace sssv_native
