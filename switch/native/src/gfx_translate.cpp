#include "gfx_translate.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace sssv_native {
namespace {

constexpr size_t kGfxPacketBytes = 8;
constexpr size_t kF3DGfxPacketBytes = 16;
constexpr size_t kN64VtxBytes = 16;
constexpr size_t kN64MtxBytes = 64;
constexpr size_t kN64VpBytes = 16;
/* GBI1 (F3DEX_GBI) move indices; 0x80 is G_MV_VIEWPORT in the pinned SDK. */
constexpr uint32_t kN64MvViewport = 0x80;
constexpr int kMaxDepth = 32;
constexpr size_t kMaxNestedPackets = 65536;
constexpr size_t kMaxSourcePackets = 1024 * 1024;

static_assert(kF3DGfxPacketBytes == 2 * sizeof(uintptr_t),
              "one Fast3D packet is two native pointer-width words");

struct SegmentState {
    const uint8_t* base[16];
    bool usable[16];
};

struct Context {
    const TokenResolver& resolver;
    uint64_t* arena;
    size_t arena_words;
    size_t used;
    Diagnostics* diag;
    SegmentState segments;
    Microcode microcode;
    bool microcode_changed;
    bool big_endian;
};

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

bool AcceptOpcode(Context& ctx, uint32_t opcode) {
    if (ctx.resolver.accept_opcode == nullptr) {
        return true;
    }
    return ctx.resolver.accept_opcode(ctx.resolver.user, opcode, ctx.microcode) != 0;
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
    return result;
}

void Emit(std::vector<uint64_t>& out, uintptr_t w0, uintptr_t w1) {
    out.push_back(static_cast<uint64_t>(w0));
    out.push_back(static_cast<uint64_t>(w1));
}

bool IsF3dexAddressOpcode(uint32_t opcode) {
    switch (opcode) {
        case kGbiMtx:
        case kGbiMovemem:
        case kGbiVtx:
        case kGbiDl:
        case kGbiSprite2DBase:
        case kGbiSetTImg:
        case kGbiSetZImg:
        case kGbiSetCImg:
            return true;
        default:
            return false;
    }
}

bool IsS2dexAddressOpcode(uint32_t opcode) {
    switch (opcode) {
        case kGbiS2dBg1Cyc:
        case kGbiS2dBgCopy:
        case kGbiS2dObjRectangle:
        case kGbiS2dObjSprite:
        case kGbiS2dObjMoveMem:
        case kGbiS2dObjRectangleR:
        case kGbiS2dObjLoadTxtr:
        case kGbiS2dObjLoadTxSprite:
        case kGbiS2dObjLoadTxRect:
        case kGbiS2dObjLoadTxRectR:
        case kGbiSprite2DBase:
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
    switch (microcode) {
        case Microcode::S2DEX:
            return IsS2dexAddressOpcode(opcode);
        case Microcode::SPRITE2D:
        case Microcode::F3DEX:
        default:
            return IsF3dexAddressOpcode(opcode);
    }
}

/* Copy a big-endian N64 array into host order in the translation arena.
   `unit` is 2 for Vtx/Vp and 4 for Mtx. The returned pointer stays valid until
   the renderer has consumed the translated list. */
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
        if (bounded) {
            if (offset + kGfxPacketBytes > byte_limit) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, 0, 0,
                            "source list ended without G_ENDDL (%zu bytes)", byte_limit);
            }
        } else if (packets >= kMaxNestedPackets) {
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

        if (opcode == kGbiEndDl) {
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            Emit(out, w0, w1);
            *ended = true;
            ctx.big_endian = saved_big_endian;
            return true;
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
            Emit(out, w0, reinterpret_cast<uintptr_t>(native));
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
            if (!AcceptOpcode(ctx, opcode)) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s opcode 0x%02X is not supported by the active handler",
                            Gbi1OpcodeName(opcode, ctx.microcode), opcode);
            }
            Emit(out, w0, w1);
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
            if (ctx.resolver.classify_ucode != nullptr) {
                const int classified = ctx.resolver.classify_ucode(ctx.resolver.user, text);
                if (classified < 0 || classified > 2) {
                    ctx.big_endian = saved_big_endian;
                    return Fail(ctx, list_id, offset, opcode, w1,
                                "G_LOAD_UCODE pointer %p has an unknown identity", text);
                }
                next = static_cast<Microcode>(classified);
            } else if (ctx.resolver.is_s2dex_ucode != nullptr) {
                next = ctx.resolver.is_s2dex_ucode(ctx.resolver.user, text) ? Microcode::S2DEX
                                                                           : Microcode::F3DEX;
            } else {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "G_LOAD_UCODE cannot be classified (no ucode classifier)");
            }
            if (next != Microcode::F3DEX) {
                ctx.big_endian = saved_big_endian;
                return Fail(ctx, list_id, offset, opcode, w1,
                            "%s microcode is not supported by the pinned GBI1 Fast3D "
                            "handler (pointer %p)",
                            MicrocodeName(next), text);
            }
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
                Emit(out, w0, reinterpret_cast<uintptr_t>(base));
                offset += kGfxPacketBytes;
                continue;
            }
            Emit(out, w0, w1);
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

            void* operand = resolved;
            if (IsBigEndian(ctx, resolved)) {
                const char* copy_error = nullptr;
                if (opcode == kGbiVtx) {
                    /* GBI1 gSPVertex: n in bits 10..15, length in 0..9. */
                    const uint32_t count = (w0 >> 10) & 0x3Fu;
                    if (count == 0 || count > 32) {
                        ctx.big_endian = saved_big_endian;
                        return Fail(ctx, list_id, offset, opcode, w1,
                                    "G_VTX vertex count %u is out of range", count);
                    }
                    operand = CopyBigEndian(ctx, resolved, count * kN64VtxBytes, 2, &copy_error);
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
            Emit(out, w0, reinterpret_cast<uintptr_t>(operand));
            offset += kGfxPacketBytes;
            continue;
        }

        /* Scalar command: both words are data, not addresses. */
        if (!AcceptOpcode(ctx, opcode)) {
            ctx.big_endian = saved_big_endian;
            return Fail(ctx, list_id, offset, opcode, w1,
                        "%s opcode 0x%02X is not supported by the active handler",
                        Gbi1OpcodeName(opcode, ctx.microcode), opcode);
        }
        Emit(out, w0, w1);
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
        case kGbiEndDl:
            return "G_ENDDL";
        case kGbiMoveWord:
            return "G_MOVEWORD";
        case kGbiSetTImg:
            return "G_SETTIMG";
        case kGbiSetZImg:
            return "G_SETZIMG";
        case kGbiSetCImg:
            return "G_SETCIMG";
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
    if (initial_microcode != Microcode::F3DEX) {
        diag->failed = true;
        snprintf(diag->message, sizeof(diag->message),
                 "%s microcode is not supported by the pinned GBI1 Fast3D handler",
                 MicrocodeName(initial_microcode));
        return false;
    }

    const size_t saved_used = *arena_used;
    Context ctx{resolver, arena, arena_words, saved_used, diag, {}, initial_microcode, false,
                false};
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

    const size_t header_words = emit_ucode_header ? 4 : 0; /* F3DEX2 load + skipped data word */
    uint64_t* stable = ArenaAlloc(ctx, translated.size() + header_words);
    if (stable == nullptr) {
        Fail(ctx, source, 0, 0, 0, "translation arena exhausted (%zu words)", arena_words);
        *arena_used = saved_used;
        return false;
    }
    if (header_words != 0) {
        /* libultraship's F3DEX2 G_LOAD_UCODE path sets ucode_handler_index and
           skips the next command. Emit the load plus a dummy command, then the
           translated list, so the first real command is not consumed. */
        const uint32_t ucode_index = 2u; /* ucode_f3dex */
        stable[0] = (0xDDu << 24) | ucode_index;
        stable[1] = 0;
        stable[2] = 0; /* skipped data command */
        stable[3] = 0;
    }
    memcpy(stable + header_words, translated.data(),
           translated.size() * sizeof(uint64_t));
    *arena_used = ctx.used;
    out->words = stable;
    out->word_count = translated.size() + header_words;
    out->final_microcode = ctx.microcode;
    out->microcode_changed = ctx.microcode_changed;
    return true;
}

}  // namespace sssv_native
