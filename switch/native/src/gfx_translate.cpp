#include "gfx_translate.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <vector>

namespace sssv_native {
namespace {

constexpr size_t kGfxPacketBytes = 8;
constexpr size_t kF3DGfxPacketBytes = 16;
constexpr size_t kN64VtxBytes = 16;
/* GBI1 gSPVertex encodes n in six bits, but the F3DEX vertex buffer holds
   32 vertices; counts 0 and 33..63 are invalid and fail closed. */
constexpr uint32_t kMaxVtx = 32;
constexpr size_t kN64MtxBytes = 64;
constexpr size_t kN64VpBytes = 16;
/* GBI1 (F3DEX_GBI) move indices; 0x80 is G_MV_VIEWPORT in the pinned SDK. */
constexpr uint32_t kN64MvViewport = 0x80;
constexpr int kMaxDepth = 32;
constexpr size_t kMaxNestedPackets = 65536;
constexpr size_t kMaxSourcePackets = 1024 * 1024;

/* GBI1 commands the translator must treat as units or decode itself. */
constexpr uint32_t kGbiCullDl = 0xBE;          /* F3DEX; SCALEFLIP in Sprite2D */
constexpr uint32_t kGbiPopMtx = 0xBD;          /* F3DEX; DRAW in Sprite2D     */
constexpr uint32_t kGbiSprite2DScaleFlip = 0xBE;
constexpr uint32_t kGbiSprite2DDraw = 0xBD;
constexpr uint32_t kGbiTexRect = 0xE4;
constexpr uint32_t kGbiTexRectFlip = 0xE5;
constexpr uint32_t kGbiWideTexRect = 0x37;
constexpr uint32_t kGbiWideFillRect = 0x38;
constexpr uint32_t kGbiRdpHalf2 = 0xB3;
constexpr uint32_t kGbiTexture = 0xBB;
constexpr uint32_t kGbiSetOtherModeH = 0xBA;
constexpr uint32_t kGbiSetOtherModeL = 0xB9;
constexpr uint32_t kGbiSetGeometryMode = 0xB7;
constexpr uint32_t kGbiClearGeometryMode = 0xB6;
constexpr uint32_t kGbiNoOp = 0xC0;
constexpr uint32_t kGbiSpNoop = 0x00;
constexpr uint32_t kRdpSetScissor = 0xED;

/* RDP edges are 12-bit unsigned once the interpreter reads them; keep every
   emitted rectangle inside that range and inside the current scissor. */
constexpr int32_t kMaxRdpCoord = 4095;

/* Sprite2D texture budget and tile limits (RDP TMEM is 4 KiB). */
constexpr int32_t kTmemBytes = 4096;
constexpr int32_t kMaxSpriteTexels = 1023; /* S10.5 edge coordinate stays in s16 */
constexpr int32_t kSpriteTileWidthRgba16 = 64;
constexpr int32_t kSpriteTileHeightRgba16 = 32;
constexpr int32_t kSpriteTileWidthI8 = 128;
constexpr int32_t kSpriteTileHeightI8 = 64;

static_assert(kF3DGfxPacketBytes == 2 * sizeof(uintptr_t),
              "one Fast3D packet is two native pointer-width words");

/*
 * The game's uSprite_t on LP64. guSprite2DInit (switch/native/src/gu_compat.c
 * and the recompiled libultra function at SSSV-upstream funcs_5.c 0x8013E360)
 * writes exactly these fields; abi_game_contract.c asserts the same layout for
 * the target build. Native pointers stay full-width; a descriptor that is
 * ROM-backed cannot satisfy this layout and is rejected.
 */
struct SpriteDescriptor {
    const void* source_image;
    const void* tlut;
    int16_t stride;
    int16_t width;
    int16_t height;
    uint8_t fmt;
    uint8_t siz;
    int16_t offset_s;
    int16_t offset_t;
    uint32_t padding;
};
static_assert(sizeof(SpriteDescriptor) == 32,
              "the staged LP64 uSprite descriptor is 32 bytes");
static_assert(offsetof(SpriteDescriptor, source_image) == 0, "uSprite source offset");
static_assert(offsetof(SpriteDescriptor, tlut) == 8, "uSprite tlut offset");
static_assert(offsetof(SpriteDescriptor, stride) == 16, "uSprite stride offset");
static_assert(offsetof(SpriteDescriptor, width) == 18, "uSprite width offset");
static_assert(offsetof(SpriteDescriptor, height) == 20, "uSprite height offset");
static_assert(offsetof(SpriteDescriptor, fmt) == 22, "uSprite fmt offset");
static_assert(offsetof(SpriteDescriptor, siz) == 23, "uSprite size offset");
static_assert(offsetof(SpriteDescriptor, offset_s) == 24, "uSprite offsetS");
static_assert(offsetof(SpriteDescriptor, offset_t) == 26, "uSprite offsetT");

/* G_IM_FMT / G_IM_SIZ values from the pinned 2.0I gbi.h. */
constexpr uint8_t kImFmtRgba = 0;
constexpr uint8_t kImFmtCi = 2;
constexpr uint8_t kImSiz8b = 1;
constexpr uint8_t kImSiz16b = 2;

/* G_TX_* values. */
constexpr uint32_t kTxClamp = 2;
constexpr uint32_t kTxNoMirror = 0;
constexpr uint32_t kTxNoMask = 0;
constexpr uint32_t kTxNoLod = 0;

constexpr uint32_t kGbi1SetTile = 0xF5;
constexpr uint32_t kGbi1LoadTile = 0xF4;
constexpr uint32_t kGbi1SetTileSize = 0xF2;
constexpr uint32_t kGbi1SetTextureImage = 0xFD;
constexpr uint32_t kGbi1EndDl = 0xB8;
/* OTR_G_INVALTEXCACHE: existing encodings carry zero low bits (exact delete
   or full clear); low 24 bits carry a byte-range length when non-zero. */
constexpr uint32_t kGbiOtrInvalidateTexCache = 0x34;

struct SegmentState {
    const uint8_t* base[16];
    bool usable[16];
};

struct SpriteState {
    bool base_valid;
    SpriteDescriptor descriptor;
    uint16_t scale_x;
    uint16_t scale_y;
    uint8_t flip_x;
    uint8_t flip_y;
    uint32_t draws;
    uint32_t rectangles;
    uint32_t skipped;
};

struct ScissorState {
    bool valid;
    int32_t ulx;
    int32_t uly;
    int32_t lrx;
    int32_t lry;
};

struct Context {
    const TokenResolver& resolver;
    uint64_t* arena;
    size_t arena_words;
    size_t used;
    size_t header_words;
    size_t peak_words;
    Diagnostics* diag;
    SegmentState segments;
    Microcode microcode;
    bool microcode_changed;
    bool big_endian;
    SpriteState sprite;
    ScissorState scissor;
    uint32_t source_packets;
    uint32_t nested_lists;
    uint32_t max_depth;
    uint32_t vtx_commands;
    uint32_t tri_commands;
    uint32_t cull_commands;
    uint32_t texture_commands;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    uint32_t texture_origin_count;
    TextureOrigin texture_origins[kMaxTextureOrigins];
#endif
};

void RecordTextureOrigin(Context& ctx, const void* list, size_t source_offset,
                         uint32_t opcode, uint32_t token, const void* resolved,
                         uintptr_t w0) {
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    if (ctx.texture_origin_count >= kMaxTextureOrigins) {
        return;
    }
    TextureOrigin& origin = ctx.texture_origins[ctx.texture_origin_count++];
    origin.list = list;
    origin.source_offset = static_cast<uint32_t>(source_offset);
    origin.opcode = opcode;
    origin.token = token;
    origin.resolved = reinterpret_cast<uintptr_t>(resolved);
    origin.w0 = w0;
#else
    (void)ctx;
    (void)list;
    (void)source_offset;
    (void)opcode;
    (void)token;
    (void)resolved;
    (void)w0;
#endif
}

uint16_t Swap16(uint16_t value) {
    return static_cast<uint16_t>((value >> 8) | (value << 8));
}

uint32_t Swap32(uint32_t value) {
    return (value >> 24) | ((value >> 8) & 0x0000FF00u) | ((value << 8) & 0x00FF0000u) |
           (value << 24);
}

uint32_t ReadWord(const uint8_t* p, bool big_endian) {
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return big_endian ? Swap32(value) : value;
}

const char* MicrocodeName(Microcode microcode) {
    switch (microcode) {
        case Microcode::S2DEX:
            return "S2DEX";
        case Microcode::SPRITE2D:
            return "Sprite2D";
        default:
            return "F3DEX";
    }
}

bool IsBigEndian(const Context& ctx, const void* target) {
    return ctx.resolver.is_big_endian != nullptr &&
           ctx.resolver.is_big_endian(ctx.resolver.user, target) != 0;
}

/* The emitted stream is always F3DEX/RDP, never a source Sprite2D command.
   The callback is told the output microcode, not the source one. */
bool AcceptOpcode(Context& ctx, uint32_t opcode) {
    if (ctx.resolver.accept_opcode == nullptr) {
        return true;
    }
    return ctx.resolver.accept_opcode(ctx.resolver.user, opcode, Microcode::F3DEX) != 0;
}

bool Fail(Context& ctx, const void* list, size_t source_offset, uint32_t opcode,
          uint32_t token, const char* fmt, ...) {
    if (!ctx.diag->failed) {
        ctx.diag->failed = true;
        ctx.diag->list = list;
        ctx.diag->source_offset = static_cast<uint32_t>(source_offset);
        ctx.diag->opcode = opcode;
        ctx.diag->token = token;
        ctx.diag->microcode = ctx.microcode;
        va_list args;
        va_start(args, fmt);
        vsnprintf(ctx.diag->message, sizeof(ctx.diag->message), fmt, args);
        va_end(args);
    }
    return false;
}

uint64_t* ArenaAlloc(Context& ctx, size_t words) {
    size_t aligned = (ctx.used + 1) & ~static_cast<size_t>(1);
    if (aligned > ctx.arena_words || words > ctx.arena_words - aligned) {
        return nullptr;
    }
    uint64_t* result = &ctx.arena[aligned];
    ctx.used = aligned + words;
    if (ctx.used > ctx.peak_words) {
        ctx.peak_words = ctx.used;
    }
    return result;
}

/*
 * Every emitted packet is checked against the arena. The source cap alone
 * cannot bound the output: one Sprite2D DRAW may expand into hundreds of
 * texture-load/texrect packets, and nested lists already own arena words.
 * `out` is not yet in the arena, so the check reserves both it and the header.
 */
bool EmitPacket(Context& ctx, std::vector<uint64_t>& out, uintptr_t w0, uintptr_t w1,
                const void* list, size_t source_offset, uint32_t opcode) {
    if (out.size() + 2 + ctx.header_words + ctx.used > ctx.arena_words) {
        return Fail(ctx, list, source_offset, opcode, 0,
                    "translation arena exhausted during expansion: need %zu words, "
                    "arena has %zu",
                    ctx.used + out.size() + 2 + ctx.header_words, ctx.arena_words);
    }
    out.push_back(static_cast<uint64_t>(w0));
    out.push_back(static_cast<uint64_t>(w1));
    const size_t pending = ctx.used + out.size() + ctx.header_words;
    if (pending > ctx.peak_words) {
        ctx.peak_words = pending;
    }
    return true;
}

bool EmitCommand(Context& ctx, std::vector<uint64_t>& out, uintptr_t w0, uintptr_t w1,
                 const void* list, size_t source_offset, uint32_t opcode) {
    if (!AcceptOpcode(ctx, opcode)) {
        return Fail(ctx, list, source_offset, opcode, 0,
                    "%s opcode 0x%02X is not supported by the active handler",
                    Gbi1OpcodeName(opcode, ctx.microcode), opcode);
    }
    return EmitPacket(ctx, out, w0, w1, list, source_offset, opcode);
}

bool IsF3dexAddressOpcode(uint32_t opcode) {
    switch (opcode) {
        case kGbiMtx:
        case kGbiMovemem:
        case kGbiVtx:
        case kGbiDl:
        case kGbiSetTImg:
        case kGbiSetZImg:
        case kGbiSetCImg:
            return true;
        default:
            return false;
    }
}

/* In Sprite2D mode only the common address carrying commands remain; matrix,
   vertex and geometry commands are not part of the sprite microcode. */
bool IsSprite2DAddressOpcode(uint32_t opcode) {
    switch (opcode) {
        case kGbiMovemem:
        case kGbiDl:
        case kGbiSetTImg:
        case kGbiSetZImg:
        case kGbiSetCImg:
            return true;
        default:
            return false;
    }
}

bool IsAddressOpcode(uint32_t opcode, Microcode microcode) {
    return microcode == Microcode::SPRITE2D ? IsSprite2DAddressOpcode(opcode)
                                            : IsF3dexAddressOpcode(opcode);
}

/* Commands a Sprite2D stream may pass through to the RDP/state machine. The
   three sprite commands are decoded before this gate; 3D commands are not. */
bool IsSprite2DPassthrough(uint32_t opcode) {
    switch (opcode) {
        case kGbiDl:
        case kGbiEndDl:
        case kGbiMovemem:
        case kGbiMoveWord:
        case kGbiLoadUcode:
        case kGbiRdpHalf1:
        case kGbiTexture:
        case kGbiSetOtherModeH:
        case kGbiSetOtherModeL:
        case kGbiSetGeometryMode:
        case kGbiClearGeometryMode:
        case kGbiNoOp:
        case kGbiSpNoop:
        case kGbiSetTImg:
        case kGbiSetZImg:
        case kGbiSetCImg:
            return true;
        default:
            return opcode >= kGbiTexRect && opcode <= 0xFFu;
    }
}

/* Copy a big-endian N64 array into host order in the translation arena.
   `unit` is 2 for Vp and 4 for Mtx. Vertices use CopyBigEndianVertices below
   because only the first six 16-bit vertex fields are byte-swapped; the final
   four bytes are independent RGBA or normal/alpha bytes. The returned pointer
   stays valid until the renderer has consumed the translated list. */
void* CopyBigEndian(Context& ctx, const void* source, size_t bytes, size_t unit,
                    const char** error) {
    if (source == nullptr || bytes == 0 || (bytes % unit) != 0) {
        *error = "invalid big-endian operand size";
        return nullptr;
    }
    const size_t words = (bytes + 7) / 8;
    uint64_t* copy = ArenaAlloc(ctx, words == 0 ? 1 : words);
    if (copy == nullptr) {
        *error = "translation arena exhausted for a big-endian operand";
        return nullptr;
    }
    memcpy(copy, source, bytes);
    uint8_t* bytes_ptr = reinterpret_cast<uint8_t*>(copy);
    if (unit == 2) {
        for (size_t i = 0; i < bytes; i += 2) {
            uint16_t value;
            memcpy(&value, bytes_ptr + i, 2);
            value = Swap16(value);
            memcpy(bytes_ptr + i, &value, 2);
        }
    } else {
        for (size_t i = 0; i < bytes; i += 4) {
            uint32_t value;
            memcpy(&value, bytes_ptr + i, 4);
            value = Swap32(value);
            memcpy(bytes_ptr + i, &value, 4);
        }
    }
    return copy;
}

/* Convert big-endian N64 vertices into the translation arena. A 16-byte Vtx is
   six big-endian 16-bit fields (x, y, z, flag, s, t) followed by four
   independent 8-bit fields (cn[4] for RGBA or n[3] + alpha). Only the first
   twelve bytes are byte-swapped; the final four bytes are copied verbatim.
   The destination is in arena storage; the source is never modified. */
void* CopyBigEndianVertices(Context& ctx, const void* source, size_t count,
                            const char** error) {
    if (source == nullptr || count == 0 || count > kMaxVtx) {
        *error = "invalid big-endian vertex count";
        return nullptr;
    }
    const size_t bytes = count * kN64VtxBytes;
    const size_t words = bytes / 8; /* each 16-byte Vtx is exactly two words */
    uint64_t* copy = ArenaAlloc(ctx, words);
    if (copy == nullptr) {
        *error = "translation arena exhausted for a big-endian operand";
        return nullptr;
    }
    const uint8_t* src = static_cast<const uint8_t*>(source);
    uint8_t* dst = reinterpret_cast<uint8_t*>(copy);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* s = src + i * kN64VtxBytes;
        uint8_t* d = dst + i * kN64VtxBytes;
        for (size_t off = 0; off < 12; off += 2) {
            const uint16_t value = static_cast<uint16_t>(
                (static_cast<uint16_t>(s[off]) << 8) |
                static_cast<uint16_t>(s[off + 1]));
            memcpy(d + off, &value, 2);
        }
        memcpy(d + 12, s + 12, 4);
    }
    return copy;
}

/*
 * Resolve one N64 address token. Segmented tokens use the segment table as it
 * exists at this exact point in the stream; everything else is delegated to the
 * project token registry (absolute VRAM symbols and dynamic full-width pointer
 * tokens).
 */
void* ResolveToken(Context& ctx, const void* list, size_t source_offset,
                   uint32_t opcode, uint32_t token, const char** error) {
    (void)list;
    (void)source_offset;
    (void)opcode;
    if (token == 0) {
        return nullptr;
    }
    if (token == 0xFFFFFFFFu) {
        *error = "operand is -1, not an address";
        return nullptr;
    }

    const uint32_t segment = token >> 24;
    if (segment >= 1 && segment <= 0x0F) {
        if (!ctx.segments.usable[segment] || ctx.segments.base[segment] == nullptr) {
            *error = "segmented address uses an unbound segment";
            return nullptr;
        }
        return const_cast<uint8_t*>(ctx.segments.base[segment]) + (token & 0x00FFFFFFu);
    }

    void* resolved = nullptr;
    if (ctx.resolver.resolve != nullptr) {
        resolved = ctx.resolver.resolve(ctx.resolver.user, token);
    }
    if (resolved == nullptr) {
        *error = "token is not in the static or dynamic address registry";
        return nullptr;
    }
    return resolved;
}

/* ------------------------------------------------------------------------- */
/* Sprite2D expansion.                                                        */
/* ------------------------------------------------------------------------- */

int64_t FloorDiv(int64_t value, int64_t divisor) {
    int64_t quotient = value / divisor;
    const int64_t remainder = value % divisor;
    if (remainder != 0 && ((remainder < 0) != (divisor < 0))) {
        --quotient;
    }
    return quotient;
}

int32_t ScreenSpan(int32_t texels, int32_t scale) {
    /* 10.2 fixed point: texels * 4 * 1024 / scale, rounded up. */
    return static_cast<int32_t>(((static_cast<int64_t>(texels) * 4096) + scale - 1) / scale);
}

int32_t LineWords(uint8_t siz, int32_t width) {
    if (siz == kImSiz16b) {
        return (width + 3) / 4;
    }
    return (width + 7) / 8;
}

int32_t SpriteBytesPerTexel(uint8_t siz) {
    return siz == kImSiz16b ? 2 : 1;
}

bool ClampS16(int32_t value, int16_t* out) {
    if (value < -32768 || value > 32767) {
        return false;
    }
    *out = static_cast<int16_t>(value);
    return true;
}

bool EmitTextureImage(Context& ctx, std::vector<uint64_t>& out, uint8_t fmt, uint8_t siz,
                      int32_t stride, const void* image, const void* list,
                      size_t source_offset, bool replacement_queried = false,
                      const char* known_replacement = nullptr) {
    if (stride < 1 || stride > 4096) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "sprite image stride %d cannot be encoded", stride);
    }
    const uint32_t w0 = (kGbi1SetTextureImage << 24) | ((uint32_t)fmt << 21) |
                        ((uint32_t)siz << 19) | (uint32_t)(stride - 1);
    const char* replacement = nullptr;
    if (replacement_queried) {
        replacement = known_replacement;
    } else if (ctx.resolver.texture_replacement != nullptr) {
        replacement = ctx.resolver.texture_replacement(
            ctx.resolver.user, image, w0);
    }
    const void* emitted = replacement != nullptr
                              ? static_cast<const void*>(replacement)
                              : image;
    if (!EmitCommand(ctx, out, w0, reinterpret_cast<uintptr_t>(emitted), list,
                     source_offset, kGbi1SetTextureImage)) {
        return false;
    }
    RecordTextureOrigin(ctx, list, source_offset, kGbi1SetTextureImage, 0,
                        image, w0);
    return true;
}

bool EmitSetTile(Context& ctx, std::vector<uint64_t>& out, uint8_t fmt, uint8_t siz,
                 int32_t line_words, uint32_t tile, const void* list,
                 size_t source_offset) {
    if (line_words < 0 || line_words > 0x1FF) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "sprite tile line %d does not fit G_SETTILE", line_words);
    }
    const uint32_t w0 = (kGbi1SetTile << 24) | ((uint32_t)fmt << 21) |
                        ((uint32_t)siz << 19) | ((uint32_t)line_words << 9);
    const uint32_t w1 = (tile << 24) | (0u << 20) | (kTxClamp << 18) | (kTxNoMask << 14) |
                        (kTxNoLod << 10) | (kTxClamp << 8) | (kTxNoMask << 4) | kTxNoLod;
    return EmitCommand(ctx, out, w0, w1, list, source_offset, kGbi1SetTile);
}

bool EmitLoadTile(Context& ctx, std::vector<uint64_t>& out, uint32_t tile, int32_t uls,
                  int32_t ult, int32_t lrs, int32_t lrt, const void* list,
                  size_t source_offset) {
    if (uls < 0 || ult < 0 || lrs < uls || lrt < ult || lrs > kMaxRdpCoord ||
        lrt > kMaxRdpCoord) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "sprite tile load (%d,%d)-(%d,%d) is not representable", uls, ult,
                    lrs, lrt);
    }
    const uint32_t w0 = (kGbi1LoadTile << 24) | ((uint32_t)uls << 12) | (uint32_t)ult;
    const uint32_t w1 = (tile << 24) | ((uint32_t)lrs << 12) | (uint32_t)lrt;
    return EmitCommand(ctx, out, w0, w1, list, source_offset, kGbi1LoadTile);
}

bool EmitTileSize(Context& ctx, std::vector<uint64_t>& out, uint32_t tile, int32_t uls,
                  int32_t ult, int32_t lrs, int32_t lrt, const void* list,
                  size_t source_offset) {
    if (uls < 0 || ult < 0 || lrs < uls || lrt < ult || lrs > kMaxRdpCoord ||
        lrt > kMaxRdpCoord) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "sprite tile size (%d,%d)-(%d,%d) is not representable", uls, ult,
                    lrs, lrt);
    }
    const uint32_t w0 = (kGbi1SetTileSize << 24) | ((uint32_t)uls << 12) | (uint32_t)ult;
    const uint32_t w1 = (tile << 24) | ((uint32_t)lrs << 12) | (uint32_t)lrt;
    return EmitCommand(ctx, out, w0, w1, list, source_offset, kGbi1SetTileSize);
}

/* A textured rectangle is the command plus the two RDPHALF payload packets the
   pinned interpreter consumes as data. */
bool EmitTexRect(Context& ctx, std::vector<uint64_t>& out, int32_t ulx, int32_t uly,
                 int32_t lrx, int32_t lry, uint32_t tile, int16_t uls, int16_t ult,
                 int16_t dsdx, int16_t dtdy, const void* list, size_t source_offset) {
    if (ulx < 0 || uly < 0 || lrx > kMaxRdpCoord || lry > kMaxRdpCoord || lrx <= ulx ||
        lry <= uly) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "sprite rectangle (%d,%d)-(%d,%d) is not representable", ulx, uly,
                    lrx, lry);
    }
    const uint32_t w0 = (kGbiTexRect << 24) | ((uint32_t)lrx << 12) | (uint32_t)lry;
    const uint32_t w1 = (tile << 24) | ((uint32_t)ulx << 12) | (uint32_t)uly;
    if (!EmitCommand(ctx, out, w0, w1, list, source_offset, kGbiTexRect)) {
        return false;
    }
    const uint32_t payload0 = (kGbiRdpHalf1 << 24);
    const uint32_t payload0w = ((uint32_t)(uint16_t)uls << 16) | (uint32_t)(uint16_t)ult;
    const uint32_t payload1 = (kGbiRdpHalf2 << 24);
    const uint32_t payload1w =
        ((uint32_t)(uint16_t)dsdx << 16) | (uint32_t)(uint16_t)dtdy;
    if (!EmitPacket(ctx, out, payload0, payload0w, list, source_offset, kGbiRdpHalf1)) {
        return false;
    }
    return EmitPacket(ctx, out, payload1, payload1w, list, source_offset, kGbiRdpHalf2);
}

bool ExpandSprite(Context& ctx, std::vector<uint64_t>& out, int16_t px, int16_t py,
                  const void* list, size_t source_offset) {
    const SpriteDescriptor& descriptor = ctx.sprite.descriptor;
    const int32_t width = descriptor.width;
    const int32_t height = descriptor.height;
    const int32_t stride = descriptor.stride == 0 ? width : descriptor.stride;
    const int32_t image_x = descriptor.offset_s;
    const int32_t image_y = descriptor.offset_t;
    const uint8_t fmt = descriptor.fmt;
    const uint8_t siz = descriptor.siz;
    const int32_t bpp = SpriteBytesPerTexel(siz);
    const int32_t sx = ctx.sprite.scale_x;
    const int32_t sy = ctx.sprite.scale_y;
    const bool flip_x = ctx.sprite.flip_x != 0;
    const bool flip_y = ctx.sprite.flip_y != 0;

    ++ctx.sprite.draws;

    if (width < 1 || width > kMaxSpriteTexels || height < 1 || height > kMaxSpriteTexels) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "Sprite2D subimage %dx%d is outside 1..%d texels", width, height,
                    kMaxSpriteTexels);
    }
    if (stride < width || stride > 4096) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                    "Sprite2D stride %d is invalid for width %d", stride, width);
    }

    /* The interpreter reads every TEXRECT edge as an unsigned 12-bit value, so
       clip to the current scissor and to the representable range. */
    int32_t clip_x0 = 0;
    int32_t clip_y0 = 0;
    int32_t clip_x1 = kMaxRdpCoord;
    int32_t clip_y1 = kMaxRdpCoord;
    if (ctx.scissor.valid) {
        if (ctx.scissor.ulx > clip_x0) {
            clip_x0 = ctx.scissor.ulx;
        }
        if (ctx.scissor.uly > clip_y0) {
            clip_y0 = ctx.scissor.uly;
        }
        if (ctx.scissor.lrx < clip_x1) {
            clip_x1 = ctx.scissor.lrx;
        }
        if (ctx.scissor.lry < clip_y1) {
            clip_y1 = ctx.scissor.lry;
        }
    }

    const int32_t dest_width = ScreenSpan(width, sx);
    const int32_t dest_height = ScreenSpan(height, sy);
    const int32_t dest_x0 = px;
    const int32_t dest_y0 = py;
    const int32_t dest_x1 = px + dest_width;
    const int32_t dest_y1 = py + dest_height;
    if (dest_x1 <= clip_x0 || dest_x0 >= clip_x1 || dest_y1 <= clip_y0 ||
        dest_y0 >= clip_y1) {
        ++ctx.sprite.skipped;
        return true;
    }

    const bool needs_y_filter = (sy != 1024) || ((py & 3) != 0);

    /* Query the optional HD resolver once per sprite draw. The SDK uploads
       an HD replacement as one texture, so a full-image HD sprite must be
       emitted as a single rectangle instead of TMEM-sized bands: banded
       LoadTile offsets would upload shifted copies of the full HD image. */
    const uint32_t image_w0 = (kGbi1SetTextureImage << 24) |
                              ((uint32_t)fmt << 21) | ((uint32_t)siz << 19) |
                              (uint32_t)(stride - 1);
    /* The SDK uploads an HD replacement as one full texture. Only an
       unflipped, full-width sprite descriptor can use it safely: a subimage,
       flip or crop descriptor would need UV-scaled single-rect handling, so
       fail closed to the stock tiled path instead of uploading shifted copies.
       A height-only crop from a taller source cannot be distinguished from a
       full image by the uSprite fields alone (only stride/width/offset and the
       drawn height are present); the pack resolver keys on the full source
       image and stride, so manifests must map complete images. */
    const bool full_image =
        image_x == 0 && image_y == 0 && width == stride && !flip_x && !flip_y;
    const char* replacement = nullptr;
    if (full_image && ctx.resolver.texture_replacement != nullptr) {
        replacement = ctx.resolver.texture_replacement(
            ctx.resolver.user, descriptor.source_image, image_w0);
    }
    const bool single_rect_replacement = replacement != nullptr;

    int32_t tile_width = width;
    if (single_rect_replacement) {
        /* Keep the full image in one rectangle; see single_rect_replacement. */
    } else if (LineWords(siz, tile_width) * 8 > kTmemBytes) {
        tile_width = width < (siz == kImSiz16b ? kSpriteTileWidthRgba16
                                               : kSpriteTileWidthI8)
                         ? width
                         : (siz == kImSiz16b ? kSpriteTileWidthRgba16
                                             : kSpriteTileWidthI8);
        while (tile_width > 1 && LineWords(siz, tile_width) * 8 > kTmemBytes) {
            tile_width = tile_width / 2 > 1 ? tile_width / 2 : 1;
        }
    }
    const int32_t line_words = LineWords(siz, tile_width);
    const int32_t max_load_rows =
        kTmemBytes / (line_words * 8 > 0 ? line_words * 8 : 1) > 0
            ? kTmemBytes / (line_words * 8 > 0 ? line_words * 8 : 1)
            : 1;
    const int32_t guard_budget = needs_y_filter ? 2 : 0;
    int32_t tile_height = single_rect_replacement ? height : max_load_rows - guard_budget;
    if (tile_height < 1) {
        tile_height = 1;
    }
    const int32_t texture_bytes = width * height * bpp;
    if (!single_rect_replacement && texture_bytes > kTmemBytes && tile_width < width) {
        const int32_t tile_cap =
            (siz == kImSiz16b ? kSpriteTileHeightRgba16 : kSpriteTileHeightI8) -
            guard_budget;
        if (tile_height > tile_cap) {
            tile_height = tile_cap > 1 ? tile_cap : 1;
        }
    }

    for (int32_t screen_y0 = 0; screen_y0 < height; screen_y0 += tile_height) {
        const int32_t piece_h =
            (height - screen_y0 < tile_height) ? (height - screen_y0) : tile_height;
        const int32_t screen_y1 = screen_y0 + piece_h;
        const int32_t source_y0 =
            flip_y ? (image_y + height - screen_y1) : (image_y + screen_y0);
        int32_t load_y0 = source_y0;
        int32_t load_h = piece_h;
        int32_t visible_offset_y = 0;
        if (needs_y_filter) {
            if (load_y0 > 0 && load_h < max_load_rows) {
                --load_y0;
                ++load_h;
                ++visible_offset_y;
            }
            if ((load_y0 + load_h) < (image_y + height) && load_h < max_load_rows) {
                ++load_h;
            }
        }
        if (load_h == 1 && ((stride * bpp) % 8) != 0) {
            /* The importer falls back to the (word-rounded) render line for a
               single-row tile, which cannot represent a packed odd row. */
            return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                        "a one-row Sprite2D band with a %d-byte source row is not representable",
                        stride * bpp);
        }

        const int32_t piece_uly = dest_y0 + ScreenSpan(screen_y0, sy);
        const int32_t piece_lry =
            (screen_y1 >= height) ? dest_y1 : (dest_y0 + ScreenSpan(screen_y1, sy));
        int32_t clip_y_top = piece_uly > clip_y0 ? piece_uly : clip_y0;
        int32_t clip_y_bottom = piece_lry < clip_y1 ? piece_lry : clip_y1;
        if (clip_y_bottom <= clip_y_top) {
            continue;
        }

        const int32_t dtdy = flip_y ? -sy : sy;
        int32_t ult_base = flip_y ? ((visible_offset_y + piece_h) << 5)
                                  : (visible_offset_y << 5);
        ult_base += static_cast<int32_t>(
            FloorDiv(static_cast<int64_t>(dtdy) * (clip_y_top - piece_uly), 128));
        int16_t ult = 0;
        if (!ClampS16(ult_base, &ult)) {
            return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                        "Sprite2D vertical texture coordinate %d overflows s16", ult_base);
        }

        for (int32_t screen_x0 = 0; screen_x0 < width; screen_x0 += tile_width) {
            const int32_t piece_w =
                (width - screen_x0 < tile_width) ? (width - screen_x0) : tile_width;
            const int32_t screen_x1 = screen_x0 + piece_w;
            const int32_t source_x0 =
                flip_x ? (image_x + width - screen_x1) : (image_x + screen_x0);
            const int32_t piece_ulx = dest_x0 + ScreenSpan(screen_x0, sx);
            const int32_t piece_lrx =
                (screen_x1 >= width) ? dest_x1 : (dest_x0 + ScreenSpan(screen_x1, sx));
            int32_t clip_x_left = piece_ulx > clip_x0 ? piece_ulx : clip_x0;
            int32_t clip_x_right = piece_lrx < clip_x1 ? piece_lrx : clip_x1;
            if (clip_x_right <= clip_x_left) {
                continue;
            }

            if (!EmitTextureImage(ctx, out, fmt, siz, stride, descriptor.source_image, list,
                                  source_offset, true, replacement)) {
                return false;
            }
            if (!EmitSetTile(ctx, out, fmt, siz, LineWords(siz, piece_w), 7u, list,
                             source_offset)) {
                return false;
            }
            if (!EmitLoadTile(ctx, out, 7u, source_x0 << 2, load_y0 << 2,
                              (source_x0 + piece_w - 1) << 2,
                              (load_y0 + load_h - 1) << 2, list, source_offset)) {
                return false;
            }
            if (!EmitSetTile(ctx, out, fmt, siz, LineWords(siz, piece_w), 0u, list,
                             source_offset)) {
                return false;
            }
            if (!EmitTileSize(ctx, out, 0u, 0, 0, (piece_w - 1) << 2, (load_h - 1) << 2,
                              list, source_offset)) {
                return false;
            }

            const int32_t dsdx = flip_x ? -sx : sx;
            int32_t uls_base = flip_x ? (piece_w << 5) : 0;
            uls_base += static_cast<int32_t>(
                FloorDiv(static_cast<int64_t>(dsdx) * (clip_x_left - piece_ulx), 128));
            int16_t uls = 0;
            if (!ClampS16(uls_base, &uls)) {
                return Fail(ctx, list, source_offset, kGbiSprite2DDraw, 0,
                            "Sprite2D horizontal texture coordinate %d overflows s16",
                            uls_base);
            }
            /* SCALEFLIP carries an unsigned 16-bit fixed scale (1..65535).
               The RDP TEXRECT delta itself is signed s16, so values above
               0x7FFF saturate exactly like the MIT RT64 Sprite2D reference
               (clampS16): the game's first state-5 logo frame encodes
               scale_y = 0x8000 (32.0) with a 4-pixel destination span. */
            int16_t dsdx16 = dsdx > 32767 ? 32767 : (dsdx < -32768 ? -32768 : (int16_t)dsdx);
            int16_t dtdy16 = dtdy > 32767 ? 32767 : (dtdy < -32768 ? -32768 : (int16_t)dtdy);
            if (!EmitTexRect(ctx, out, clip_x_left, clip_y_top, clip_x_right, clip_y_bottom,
                             0u, uls, ult, dsdx16, dtdy16, list, source_offset)) {
                return false;
            }
            ++ctx.sprite.rectangles;
        }
    }
    return true;
}

bool HandleSprite2DBase(Context& ctx, uint32_t w0, uint32_t w1, const void* list,
                        size_t source_offset) {
    const uint32_t length = w0 & 0xFFFFu;
    const uint32_t index = (w0 >> 16) & 0xFFu;
    if (index != 0) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE index %u is not supported", index);
    }
    if (length != sizeof(SpriteDescriptor)) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE DMA length %u is not the native sizeof(uSprite)=%zu",
                    length, sizeof(SpriteDescriptor));
    }
    const char* error = nullptr;
    void* resolved = ResolveToken(ctx, list, source_offset, kGbiSprite2DBase, w1, &error);
    if (resolved == nullptr) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE descriptor 0x%08X is unresolved: %s", w1,
                    error != nullptr ? error : "null pointer");
    }
    if (IsBigEndian(ctx, resolved)) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE descriptor %p is in a ROM-backed big-endian range; "
                    "a native LP64 descriptor is built at run time",
                    resolved);
    }

    SpriteDescriptor descriptor;
    memcpy(&descriptor, resolved, sizeof(descriptor));
    if (descriptor.source_image == nullptr) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE descriptor has a null source image");
    }
    if (descriptor.tlut != nullptr) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE has a TLUT; CI sprites are not supported");
    }
    if (descriptor.fmt == kImFmtCi) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE format CI is not supported");
    }
    const bool rgba16 = descriptor.fmt == kImFmtRgba && descriptor.siz == kImSiz16b;
    const bool i8 = descriptor.fmt == 4 && descriptor.siz == kImSiz8b;
    if (!rgba16 && !i8) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE format %u/size %u is not RGBA16 or I8",
                    (unsigned)descriptor.fmt, (unsigned)descriptor.siz);
    }
    const int32_t width = descriptor.width;
    const int32_t height = descriptor.height;
    const int32_t stride = descriptor.stride == 0 ? width : descriptor.stride;
    if (width < 1 || width > kMaxSpriteTexels || height < 1 || height > kMaxSpriteTexels) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE subimage %dx%d is outside 1..%d texels", width,
                    height, kMaxSpriteTexels);
    }
    if (stride < width || stride > 4096) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE stride %d is invalid for width %d", stride, width);
    }
    /* Fast3D's SegAddr treats an odd w1 as a segmented N64 address; a native
       sprite image must therefore be even and a real host mapping. The renderer
       reads stride*height*bpp bytes from it, so the game's asset buffer must
       stay alive and unmodified until the frame is consumed. Shared scratch
       buffers (for example D_80302E88) may be reused for different images, so
       HD replacements for those require a source-content probe in the core. */
    const uintptr_t image_value = reinterpret_cast<uintptr_t>(descriptor.source_image);
    if ((image_value & 1u) != 0) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE source image %p is odd; Fast3D reads w1&1 as a "
                    "segmented N64 address",
                    descriptor.source_image);
    }
    if (image_value <= 0x0FFFFFFFu) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE source image %p is below the renderer's mapped-address "
                    "range",
                    descriptor.source_image);
    }
    if (descriptor.offset_s < 0 || descriptor.offset_t < 0 ||
        descriptor.offset_s + width > stride ||
        descriptor.offset_s + width > kMaxSpriteTexels ||
        descriptor.offset_t + height > kMaxSpriteTexels) {
        return Fail(ctx, list, source_offset, kGbiSprite2DBase, w1,
                    "G_SPRITE2D_BASE subimage offset (%d,%d) size %dx%d exceeds the base "
                    "image",
                    (int)descriptor.offset_s, (int)descriptor.offset_t, width, height);
    }

    ctx.sprite.descriptor = descriptor;
    ctx.sprite.base_valid = true;
    /* gSPSprite2DBase initializes the common sprite parameters: unit scale and
       no flips until a SCALEFLIP says otherwise. */
    ctx.sprite.scale_x = 1024;
    ctx.sprite.scale_y = 1024;
    ctx.sprite.flip_x = 0;
    ctx.sprite.flip_y = 0;
    return true;
}

bool HandleSprite2DScaleFlip(Context& ctx, uint32_t w0, uint32_t w1, const void* list,
                             size_t source_offset) {
    if (!ctx.sprite.base_valid) {
        return Fail(ctx, list, source_offset, kGbiSprite2DScaleFlip, w1,
                    "G_SPRITE2D_SCALEFLIP without a preceding G_SPRITE2D_BASE");
    }
    const uint32_t flip_x = (w0 >> 8) & 0xFFu;
    const uint32_t flip_y = w0 & 0xFFu;
    const uint32_t sx = (w1 >> 16) & 0xFFFFu;
    const uint32_t sy = w1 & 0xFFFFu;
    if (flip_x > 1 || flip_y > 1) {
        return Fail(ctx, list, source_offset, kGbiSprite2DScaleFlip, w1,
                    "G_SPRITE2D_SCALEFLIP flip values %u/%u are not 0 or 1", flip_x,
                    flip_y);
    }
    /* Sprite2D scale is an unsigned 16-bit fixed value (the MIT RT64
       reference stores it as uint16 with a minimum of 1); 0x8000 (32.0) is
       produced by the game's first state-5 logo pop-in frame. */
    if (sx == 0 || sy == 0) {
        return Fail(ctx, list, source_offset, kGbiSprite2DScaleFlip, w1,
                    "G_SPRITE2D_SCALEFLIP scale %u/%u is not a positive s5.10 value", sx,
                    sy);
    }
    ctx.sprite.scale_x = static_cast<uint16_t>(sx);
    ctx.sprite.scale_y = static_cast<uint16_t>(sy);
    ctx.sprite.flip_x = static_cast<uint8_t>(flip_x);
    ctx.sprite.flip_y = static_cast<uint8_t>(flip_y);
    return true;
}

bool HandleSprite2DDraw(Context& ctx, std::vector<uint64_t>& out, uint32_t w1,
                        const void* list, size_t source_offset) {
    if (!ctx.sprite.base_valid) {
        return Fail(ctx, list, source_offset, kGbiSprite2DDraw, w1,
                    "G_SPRITE2D_DRAW without a preceding G_SPRITE2D_BASE");
    }
    const int16_t px = static_cast<int16_t>((w1 >> 16) & 0xFFFFu);
    const int16_t py = static_cast<int16_t>(w1 & 0xFFFFu);
    return ExpandSprite(ctx, out, px, py, list, source_offset);
}

/*
 * gSPTextureRectangle/gSPTextureRectangleFlip are three-packet units in the
 * pinned interpreter: the command packet plus two RDPHALF payload packets.
 * Treating the payload's 0xB3 opcode byte as a command rejects a valid list.
 */
bool HandleTexRect(Context& ctx, const uint8_t* source, size_t byte_limit, bool bounded,
                   bool big_endian, size_t offset, std::vector<uint64_t>& out,
                   const void* list_id, uint32_t w0, uint32_t w1, uint32_t opcode) {
    if (!AcceptOpcode(ctx, opcode)) {
        return Fail(ctx, list_id, offset, opcode, 0,
                    "%s opcode 0x%02X is not supported by the active handler",
                    Gbi1OpcodeName(opcode, ctx.microcode), opcode);
    }
    if (offset + 3 * kGfxPacketBytes > byte_limit) {
        return Fail(ctx, list_id, offset, opcode, w1,
                    "%s at offset 0x%zX is truncated: three packets are required",
                    Gbi1OpcodeName(opcode, ctx.microcode), offset);
    }
    const uint32_t payload0 = ReadWord(source + offset + kGfxPacketBytes, big_endian);
    const uint32_t payload0w = ReadWord(source + offset + kGfxPacketBytes + 4, big_endian);
    const uint32_t payload1 = ReadWord(source + offset + 2 * kGfxPacketBytes, big_endian);
    const uint32_t payload1w =
        ReadWord(source + offset + 2 * kGfxPacketBytes + 4, big_endian);
    if ((payload0 >> 24) != kGbiRdpHalf1 || (payload1 >> 24) != kGbiRdpHalf2) {
        return Fail(ctx, list_id, offset + kGfxPacketBytes, opcode, payload0,
                    "%s payload is 0x%02X/0x%02X, expected G_RDPHALF_1/G_RDPHALF_2",
                    Gbi1OpcodeName(opcode, ctx.microcode), payload0 >> 24,
                    payload1 >> 24);
    }
    if (!EmitPacket(ctx, out, w0, w1, list_id, offset, opcode) ||
        !EmitPacket(ctx, out, payload0, payload0w, list_id, offset, kGbiRdpHalf1) ||
        !EmitPacket(ctx, out, payload1, payload1w, list_id, offset, kGbiRdpHalf2)) {
        return false;
    }
    (void)bounded;
    return true;
}

bool TranslatePackets(Context& ctx, const uint8_t* source, size_t byte_limit,
                      bool bounded, bool big_endian, std::vector<uint64_t>& out,
                      const void* list_id, int depth, const void** active_lists,
                      int active_count, bool* ended);

bool TranslateChild(Context& ctx, const void* target, const void* list_id,
                    size_t source_offset, uint32_t opcode, int depth,
                    const void** active_lists, int active_count, void** native) {
    if (depth >= kMaxDepth || active_count >= kMaxDepth) {
        return Fail(ctx, list_id, source_offset, opcode, 0,
                    "display-list nesting exceeds %d levels (possible cycle)", kMaxDepth);
    }
    for (int i = 0; i < active_count; ++i) {
        if (active_lists[i] == target) {
            return Fail(ctx, list_id, source_offset, opcode, 0,
                        "G_DL cycle: target %p is already active", target);
        }
    }

    active_lists[active_count] = target;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    ctx.nested_lists++;
    if ((uint32_t)(depth + 1) > ctx.max_depth) {
        ctx.max_depth = (uint32_t)(depth + 1);
    }
#endif
    std::vector<uint64_t> child;
    bool child_ended = false;
    const bool child_big_endian = IsBigEndian(ctx, target);
    if (!TranslatePackets(ctx, static_cast<const uint8_t*>(target),
                          kMaxNestedPackets * kGfxPacketBytes, false, child_big_endian, child,
                          target, depth + 1, active_lists, active_count + 1, &child_ended)) {
        return false;
    }
    if (!child_ended) {
        return Fail(ctx, target, 0, 0, 0,
                    "nested display list has no G_ENDDL within %zu packets",
                    kMaxNestedPackets);
    }
    if (child.empty()) {
        return Fail(ctx, target, 0, 0, 0, "nested display list is empty");
    }

    const size_t words_before = ctx.used;
    uint64_t* stable = ArenaAlloc(ctx, child.size());
    if (stable == nullptr) {
        ctx.used = words_before;
        return Fail(ctx, list_id, source_offset, opcode, 0,
                    "translation arena exhausted (%zu words)", ctx.arena_words);
    }
    memcpy(stable, child.data(), child.size() * sizeof(uint64_t));
    *native = stable;
    return true;
}

bool TranslatePackets(Context& ctx, const uint8_t* source, size_t byte_limit,
                      bool bounded, bool big_endian, std::vector<uint64_t>& out,
                      const void* list_id, int depth, const void** active_lists,
                      int active_count, bool* ended) {
    size_t offset = 0;
    size_t packets = 0;
    const bool saved_big_endian = ctx.big_endian;
    ctx.big_endian = big_endian;
    *ended = false;

    while (true) {
        /* Bound byte reads in both modes. Multi-packet commands advance by up
           to 3 packets per iteration, so counting instructions alone would
           let a malformed nested list scan past the nominal byte window. */
        if (offset + kGfxPacketBytes > byte_limit) {
            ctx.big_endian = saved_big_endian;
            if (bounded) {
                return Fail(ctx, list_id, offset, 0, 0,
                            "source list ended without G_ENDDL (%zu bytes)", byte_limit);
            }
            return Fail(ctx, list_id, offset, 0, 0,
                        "nested list exceeded %zu bytes without G_ENDDL",
                        byte_limit);
        }
        if (!bounded && packets >= kMaxNestedPackets) {
            ctx.big_endian = saved_big_endian;
            return Fail(ctx, list_id, offset, 0, 0,
                        "nested list exceeded %zu packets without G_ENDDL",
                        kMaxNestedPackets);
        }
        if (packets++ >= kMaxSourcePackets) {
            ctx.big_endian = saved_big_endian;
            return Fail(ctx, list_id, offset, 0, 0,
                        "source list exceeded %zu packets", kMaxSourcePackets);
        }

        const uint32_t w0 = ReadWord(source + offset, big_endian);
        const uint32_t w1 = ReadWord(source + offset + 4, big_endian);
        const uint32_t opcode = w0 >> 24;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
        ctx.source_packets++;
        if (opcode == kGbiVtx) {
            ctx.vtx_commands++;
        } else if (opcode == 0xBFu || opcode == 0xB1u || opcode == 0xB5u) {
            /* GBI1 G_TRI1 / G_TRI2 / G_QUAD. */
            ctx.tri_commands++;
        } else if (opcode == 0xBEu) {
            /* GBI1 G_CULLDL. */
            ctx.cull_commands++;
        } else if (opcode == kGbiSetTImg ||
                   opcode == 0xF5u || opcode == 0xF4u || opcode == 0xF3u ||
                   opcode == 0xF2u) {
            ctx.texture_commands++;
        }
#endif

        if (opcode == kGbiEndDl) {
            if (!EmitCommand(ctx, out, w0, w1, list_id, offset, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            *ended = true;
            ctx.big_endian = saved_big_endian;
            return true;
        }

        if (opcode == kGbiOtrInvalidateTexCache) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            const uint32_t range_length = w0 & 0x00FFFFFFu;
            uintptr_t emitted_w1 = 0;
            if (w1 == 0) {
                if (range_length != 0) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "G_INVALTEXCACHE range length %u requires a base address",
                                range_length);
                }
            } else {
                const char* error = nullptr;
                void* resolved = ResolveToken(ctx, list_id, offset, opcode, w1, &error);
                if (resolved == nullptr) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "G_INVALTEXCACHE base 0x%08X is unresolved: %s", w1,
                                error != nullptr ? error : "null pointer");
                }
                emitted_w1 = reinterpret_cast<uintptr_t>(resolved);
            }
            if (!EmitPacket(ctx, out, w0, emitted_w1, list_id, offset, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += kGfxPacketBytes;
            continue;
        }

        /* Source microcode gates the meaning of 0x09/0xBE/0xBD. They are
           Sprite2D commands only while the sprite ucode is active; under F3DEX
           0xBE/0xBD stay G_CULLDL/G_POPMTX and 0x09 is not a command. */
        if (ctx.microcode == Microcode::SPRITE2D) {
            if (opcode == kGbiSprite2DBase) {
                if (!HandleSprite2DBase(ctx, w0, w1, list_id, offset)) {
                    ctx.big_endian = saved_big_endian;
                    return false;
                }
                offset += kGfxPacketBytes;
                continue;
            }
            if (opcode == kGbiSprite2DScaleFlip) {
                if (!HandleSprite2DScaleFlip(ctx, w0, w1, list_id, offset)) {
                    ctx.big_endian = saved_big_endian;
                    return false;
                }
                offset += kGfxPacketBytes;
                continue;
            }
            if (opcode == kGbiSprite2DDraw) {
                if (!HandleSprite2DDraw(ctx, out, w1, list_id, offset)) {
                    ctx.big_endian = saved_big_endian;
                    return false;
                }
                offset += kGfxPacketBytes;
                continue;
            }
            if (!IsSprite2DPassthrough(opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not a Sprite2D command",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
        }

        if (opcode == kGbiDl) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            const char* error = nullptr;
            void* target = ResolveToken(ctx, list_id, offset, opcode, w1, &error);
            if (target == nullptr) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "G_DL target 0x%08X is unresolved: %s", w1,
                            error != nullptr ? error : "null target");
            }
            void* native = nullptr;
            const size_t used_before = ctx.used;
            if (!TranslateChild(ctx, target, list_id, offset, opcode, depth,
                                active_lists, active_count, &native)) {
                ctx.used = used_before;
                ctx.big_endian = saved_big_endian;
                return false;
            }
            if (!EmitPacket(ctx, out, w0, reinterpret_cast<uintptr_t>(native), list_id, offset,
                            opcode)) {
                return false;
            }
            offset += kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiRdpHalf1) {
            /* In GBI1, gSPLoadUcodeEx emits RDPHALF_1 carrying the ucode data
               pointer immediately before G_LOAD_UCODE. Fast3D does not execute
               the MIPS ucode, so both packets are consumed by the translator. */
            const bool has_next = (!bounded || offset + 2 * kGfxPacketBytes <= byte_limit);
            const uint32_t next_opcode =
                has_next ? ReadWord(source + offset + kGfxPacketBytes, big_endian) >> 24 : 0;
            if (has_next && next_opcode == kGbiLoadUcode) {
                offset += kGfxPacketBytes;
                continue;
            }
            if (!EmitCommand(ctx, out, w0, w1, list_id, offset, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiLoadUcode) {
            const char* error = nullptr;
            void* text = ResolveToken(ctx, list_id, offset, opcode, w1, &error);
            if (text == nullptr) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "ucode text pointer 0x%08X is unresolved: %s", w1,
                            error != nullptr ? error : "null pointer");
            }
            Microcode next = ctx.microcode;
            if (ctx.resolver.classify_ucode == nullptr) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "G_LOAD_UCODE cannot be classified (no ucode classifier)");
            }
            const int classified = ctx.resolver.classify_ucode(ctx.resolver.user, text);
            if (classified < 0 || classified > 2) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "G_LOAD_UCODE pointer %p has an unknown identity", text);
            }
            next = static_cast<Microcode>(classified);
            if (next == Microcode::S2DEX) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "S2DEX microcode is not supported by the pinned GBI1 Fast3D "
                            "handler (pointer %p)",
                            text);
            }
            if (next != Microcode::SPRITE2D && next != Microcode::F3DEX) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s microcode is not supported", MicrocodeName(next));
            }
            /* Loading a ucode reloads the RSP data memory: the Sprite2D base
               descriptor and scale state do not survive it. The game always
               re-emits BASE/SCALEFLIP per sprite; a producer that relies on the
               previous state now fails visibly at DRAW. */
            ctx.sprite.base_valid = false;
            if (next != ctx.microcode) {
                ctx.microcode = next;
                ctx.microcode_changed = true;
            }
            offset += kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiMoveWord) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            /* GBI1 gImmp21: offset in bits 8..23, index in bits 0..7. */
            const uint32_t index = w0 & 0xFFu;
            const uint32_t moveword_offset = (w0 >> 8) & 0xFFFFu;
            uintptr_t emitted_w1 = w1;
            if (index == kGbiMwSegment) {
                const uint32_t segment = moveword_offset / 4u;
                if (segment >= 16) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "G_MOVEWORD segment index %u is out of range", segment);
                }
                const char* error = nullptr;
                void* base = ResolveToken(ctx, list_id, offset, opcode, w1, &error);
                if (w1 != 0 && base == nullptr) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "segment %u base 0x%08X is unresolved: %s", segment, w1,
                                error != nullptr ? error : "null base");
                }
                ctx.segments.base[segment] = static_cast<const uint8_t*>(base);
                ctx.segments.usable[segment] = true;
                emitted_w1 = reinterpret_cast<uintptr_t>(base);
            }
            if (!EmitPacket(ctx, out, w0, emitted_w1, list_id, offset, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += kGfxPacketBytes;
            continue;
        }

        if (IsAddressOpcode(opcode, ctx.microcode)) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            if (w1 == 0) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s has a null address operand (%s)",
                            Gbi1OpcodeName(opcode, ctx.microcode),
                            MicrocodeName(ctx.microcode));
            }
            const char* error = nullptr;
            void* resolved = ResolveToken(ctx, list_id, offset, opcode, w1, &error);
            if (resolved == nullptr) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s operand 0x%08X is unresolved: %s (%s)",
                            Gbi1OpcodeName(opcode, ctx.microcode), w1,
                            error != nullptr ? error : "null pointer",
                            MicrocodeName(ctx.microcode));
            }

            uint32_t vtx_count = 0;
            if (opcode == kGbiVtx) {
                /* GBI1 gSPVertex: n in bits 10..15, length in 0..9. Validate
                   the count for host-order operands too, not only big-endian. */
                vtx_count = (w0 >> 10) & 0x3Fu;
                if (vtx_count == 0 || vtx_count > kMaxVtx) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "G_VTX vertex count %u is out of range", vtx_count);
                }
            }

            void* operand = resolved;
            if (IsBigEndian(ctx, resolved)) {
                const char* copy_error = nullptr;
                if (opcode == kGbiVtx) {
                    operand = CopyBigEndianVertices(ctx, resolved, vtx_count,
                                                    &copy_error);
                } else if (opcode == kGbiMtx) {
                    /* GBI1 gSPMatrix: the byte length is the 16-bit low field. */
                    const size_t bytes = w0 & 0xFFFFu;
                    if (bytes != kN64MtxBytes) {
                        ctx.big_endian = saved_big_endian;
                        return Fail(ctx, list_id, offset, opcode, w1,
                                    "G_MTX length %zu is not one 64-byte matrix", bytes);
                    }
                    operand = CopyBigEndian(ctx, resolved, bytes, 4, &copy_error);
                } else if (opcode == kGbiMovemem) {
                    /* GBI1 gSPViewport: index 0x80, length sizeof(Vp)=16.
                       Light packets carry 8-bit colour fields and are not a
                       straight 16-bit swap; leave them fail-closed until a
                       typed copy exists. */
                    const uint32_t index = (w0 >> 16) & 0xFFu;
                    const size_t bytes = w0 & 0xFFFFu;
                    if (index == kN64MvViewport && bytes == kN64VpBytes) {
                        operand = CopyBigEndian(ctx, resolved, bytes, 2, &copy_error);
                    } else {
                        ctx.big_endian = saved_big_endian;
                        return Fail(ctx, list_id, offset, opcode, w1,
                                    "big-endian G_MOVEMEM index 0x%02X length %zu is not supported",
                                    index, bytes);
                    }
                }
                if (operand == nullptr) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "big-endian %s copy failed: %s",
                                Gbi1OpcodeName(opcode, ctx.microcode),
                                copy_error != nullptr ? copy_error : "unknown error");
                }
            }
            if (opcode == kGbiSetTImg && ctx.resolver.texture_replacement != nullptr) {
                const char* replacement = ctx.resolver.texture_replacement(
                    ctx.resolver.user, operand, w0);
                if (replacement != nullptr) {
                    if (!EmitPacket(ctx, out, w0,
                                    reinterpret_cast<uintptr_t>(replacement), list_id,
                                    offset, opcode)) {
                        ctx.big_endian = saved_big_endian;
                        return false;
                    }
                    RecordTextureOrigin(ctx, list_id, offset, opcode, w1, operand, w0);
                    offset += kGfxPacketBytes;
                    continue;
                }
            }
            if (!EmitPacket(ctx, out, w0, reinterpret_cast<uintptr_t>(operand), list_id,
                            offset, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            if (opcode == kGbiSetTImg) {
                RecordTextureOrigin(ctx, list_id, offset, opcode, w1, operand, w0);
            }
            offset += kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiTexRect || opcode == kGbiTexRectFlip) {
            if (!HandleTexRect(ctx, source, byte_limit, bounded,
                               big_endian, offset, out, list_id, w0, w1, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += 3 * kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiWideTexRect) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            if (offset + 3 * kGfxPacketBytes > byte_limit) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s at offset 0x%zX is truncated: three packets are required",
                            Gbi1OpcodeName(opcode, ctx.microcode), offset);
            }
            const uint32_t w0_1 = ReadWord(source + offset + kGfxPacketBytes, big_endian);
            const uint32_t w1_1 =
                ReadWord(source + offset + kGfxPacketBytes + 4, big_endian);
            const uint32_t w0_2 =
                ReadWord(source + offset + 2 * kGfxPacketBytes, big_endian);
            const uint32_t w1_2 =
                ReadWord(source + offset + 2 * kGfxPacketBytes + 4, big_endian);
            if (!EmitPacket(ctx, out, w0, w1, list_id, offset, opcode) ||
                !EmitPacket(ctx, out, w0_1, w1_1, list_id, offset + kGfxPacketBytes, opcode) ||
                !EmitPacket(ctx, out, w0_2, w1_2, list_id, offset + 2 * kGfxPacketBytes,
                            opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += 3 * kGfxPacketBytes;
            continue;
        }

        if (opcode == kGbiWideFillRect) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            if (offset + 2 * kGfxPacketBytes > byte_limit) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s at offset 0x%zX is truncated: two packets are required",
                            Gbi1OpcodeName(opcode, ctx.microcode), offset);
            }
            const uint32_t w0_1 = ReadWord(source + offset + kGfxPacketBytes, big_endian);
            const uint32_t w1_1 =
                ReadWord(source + offset + kGfxPacketBytes + 4, big_endian);
            if (!EmitPacket(ctx, out, w0, w1, list_id, offset, opcode) ||
                !EmitPacket(ctx, out, w0_1, w1_1, list_id, offset + kGfxPacketBytes, opcode)) {
                ctx.big_endian = saved_big_endian;
                return false;
            }
            offset += 2 * kGfxPacketBytes;
            continue;
        }

        /* Scalar command: both words are data, not addresses. Track the RDP
           scissor once so a sprite can clip its rectangles without changing
           what the RDP would draw. */
        if (opcode == kRdpSetScissor) {
            ctx.scissor.valid = true;
            ctx.scissor.ulx = static_cast<int32_t>((w0 >> 12) & 0xFFFu);
            ctx.scissor.uly = static_cast<int32_t>(w0 & 0xFFFu);
            ctx.scissor.lrx = static_cast<int32_t>((w1 >> 12) & 0xFFFu);
            ctx.scissor.lry = static_cast<int32_t>(w1 & 0xFFFu);
        }
        if (!EmitCommand(ctx, out, w0, w1, list_id, offset, opcode)) {
            ctx.big_endian = saved_big_endian;
            return false;
        }
        offset += kGfxPacketBytes;
    }
}

}  // namespace

const char* Gbi1OpcodeName(uint32_t opcode, Microcode microcode) {
    switch (opcode) {
        case kGbiMtx:
            return microcode == Microcode::S2DEX ? "G_BG_1CYC" : "G_MTX";
        case 0x02:
            return microcode == Microcode::S2DEX ? "G_BG_COPY" : "G_RESERVED0";
        case kGbiMovemem:
            return microcode == Microcode::S2DEX ? "G_OBJ_RECTANGLE" : "G_MOVEMEM";
        case kGbiVtx:
            return microcode == Microcode::S2DEX ? "G_OBJ_SPRITE" : "G_VTX";
        case 0x05:
            return microcode == Microcode::S2DEX ? "G_OBJ_MOVEMEM" : "G_RESERVED1";
        case kGbiDl:
            return "G_DL";
        case kGbiSprite2DBase:
            return "G_SPRITE2D_BASE";
        case kGbiLoadUcode:
            return "G_LOAD_UCODE";
        case kGbiRdpHalf1:
            return "G_RDPHALF_1";
        case kGbiRdpHalf2:
            return "G_RDPHALF_2";
        case kGbiEndDl:
            return "G_ENDDL";
        case kGbiMoveWord:
            return "G_MOVEWORD";
        case kGbiTexRect:
            return "G_TEXRECT";
        case kGbiTexRectFlip:
            return "G_TEXRECTFLIP";
        case kGbiWideTexRect:
            return "G_TEXRECT_WIDE";
        case kGbiWideFillRect:
            return "G_FILLWIDERECT";
        case kGbiSetTImg:
            return "G_SETTIMG";
        case kGbiSetZImg:
            return "G_SETZIMG";
        case kGbiSetCImg:
            return "G_SETCIMG";
        case kGbiSprite2DScaleFlip:
            return microcode == Microcode::SPRITE2D ? "G_SPRITE2D_SCALEFLIP" : "G_CULLDL";
        case kGbiSprite2DDraw:
            return microcode == Microcode::SPRITE2D ? "G_SPRITE2D_DRAW" : "G_POPMTX";
        case kGbiOtrInvalidateTexCache:
            return "G_INVALTEXCACHE";
        default:
            return "G_SCALAR";
    }
}

bool TranslateList(const void* source, size_t list_bytes,
                   const TokenResolver& resolver,
                   uint64_t* arena, size_t arena_words, size_t* arena_used,
                   TranslatedList* out, Microcode initial_microcode,
                   Diagnostics* diag, bool emit_ucode_header) {
    if (diag == nullptr) {
        return false;
    }
    memset(diag, 0, sizeof(*diag));
    diag->microcode = initial_microcode;
    if (out != nullptr) {
        memset(out, 0, sizeof(*out));
    }
    if (source == nullptr || list_bytes == 0 || (list_bytes % kGfxPacketBytes) != 0 ||
        arena == nullptr || arena_used == nullptr || out == nullptr) {
        if (diag != nullptr) {
            diag->failed = true;
            snprintf(diag->message, sizeof(diag->message),
                     "invalid TranslateList arguments (source=%p bytes=%zu arena=%p)",
                     source, list_bytes, static_cast<void*>(arena));
        }
        return false;
    }
    if (initial_microcode != Microcode::F3DEX &&
        initial_microcode != Microcode::SPRITE2D) {
        diag->failed = true;
        snprintf(diag->message, sizeof(diag->message),
                 "%s microcode is not supported by the pinned GBI1 Fast3D handler",
                 MicrocodeName(initial_microcode));
        return false;
    }

    const size_t saved_used = *arena_used;
    Context ctx{resolver,
                arena,
                arena_words,
                saved_used,
                emit_ucode_header ? 4u : 0u,
                saved_used,
                diag,
                {},
                initial_microcode,
                false,
                false,
                {},
                {}};
    ctx.sprite.scale_x = 1024;
    ctx.sprite.scale_y = 1024;
    memset(&ctx.segments, 0, sizeof(ctx.segments));

    std::vector<uint64_t> translated;
    const void* active[kMaxDepth] = {};
    active[0] = source;
    bool ended = false;
    const bool source_big_endian = IsBigEndian(ctx, source);
    if (!TranslatePackets(ctx, static_cast<const uint8_t*>(source), list_bytes, true,
                          source_big_endian, translated, source, 0, active, 1, &ended)) {
        *arena_used = saved_used;
        return false;
    }
    if (!ended) {
        Fail(ctx, source, 0, 0, 0, "top-level list ended without G_ENDDL");
        *arena_used = saved_used;
        return false;
    }

    uint64_t* stable = ArenaAlloc(ctx, translated.size() + ctx.header_words);
    if (stable == nullptr) {
        Fail(ctx, source, 0, 0, 0, "translation arena exhausted (%zu words)", arena_words);
        *arena_used = saved_used;
        return false;
    }
    if (ctx.header_words != 0) {
        /* libultraship's F3DEX2 G_LOAD_UCODE path sets ucode_handler_index and
           advances exactly one packet. Emit the load plus a zero packet (which
           decodes as G_SPNOOP and is in f3dexHandlers), then the translated
           list, so the first real command is not consumed. The output is always
           F3DEX, including an expanded Sprite2D section. */
        const uint32_t ucode_index = 2u; /* ucode_f3dex */
        stable[0] = (0xDDu << 24) | ucode_index;
        stable[1] = 0;
        stable[2] = 0; /* skipped data command */
        stable[3] = 0;
    }
    memcpy(stable + ctx.header_words, translated.data(),
           translated.size() * sizeof(uint64_t));
    *arena_used = ctx.used;
    out->words = stable;
    out->word_count = translated.size() + ctx.header_words;
    out->final_microcode = ctx.microcode;
    out->microcode_changed = ctx.microcode_changed;
    out->sprite_draws = ctx.sprite.draws;
    out->sprite_rectangles = ctx.sprite.rectangles;
    out->output_packets = static_cast<uint32_t>(out->word_count / 2);
    out->arena_peak_words = ctx.peak_words;
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    out->source_packets = ctx.source_packets;
    out->nested_lists = ctx.nested_lists;
    out->max_depth = ctx.max_depth;
    out->vtx_commands = ctx.vtx_commands;
    out->tri_commands = ctx.tri_commands;
    out->cull_commands = ctx.cull_commands;
    out->texture_commands = ctx.texture_commands;
    out->texture_origin_count = ctx.texture_origin_count;
    for (uint32_t i = 0; i < ctx.texture_origin_count; ++i) {
        out->texture_origins[i] = ctx.texture_origins[i];
    }
#endif
    return true;
}

}  // namespace sssv_native
