/*
 * Host proof for the N05 address model and F3DEX -> F3DGfx translation.
 *
 * Built with the host C++ compiler (no Horizon SDK, no libultraship). The
 * fixtures are the shapes the game reaches: a static nested list, a runtime
 * list with full-width host pointers, two asset banks that reuse the same
 * segment token, a rebind inside one list, absolute 0x80 tokens, scalar byte
 * order, and an unresolved operand that must fail visibly.
 */

#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

using namespace sssv_native;

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct Fixture {
    std::map<uint32_t, void*> tokens;
    void* s2dex_text = nullptr;
    void* sprite2d_text = nullptr;
    const uint8_t* be_begin = nullptr;
    const uint8_t* be_end = nullptr;

    static void* Resolve(void* user, uint32_t token) {
        auto* self = static_cast<Fixture*>(user);
        auto it = self->tokens.find(token);
        return it == self->tokens.end() ? nullptr : it->second;
    }

    static int Classify(void* user, const void* text) {
        auto* self = static_cast<Fixture*>(user);
        if (self->s2dex_text == text) {
            return 1;
        }
        if (self->sprite2d_text == text) {
            return 2;
        }
        return 0;
    }

    static int IsBigEndian(void* user, const void* target) {
        auto* self = static_cast<Fixture*>(user);
        const auto* p = static_cast<const uint8_t*>(target);
        return (self->be_begin != nullptr && p >= self->be_begin && p < self->be_end) ? 1 : 0;
    }

    static int Accept(void* /*user*/, uint32_t opcode, Microcode /*microcode*/) {
        /* 0xF0 is deliberately not an F3DEX command. */
        return opcode != 0xF0u ? 1 : 0;
    }

    TokenResolver Resolver() {
        TokenResolver resolver{};
        resolver.user = this;
        resolver.resolve = &Fixture::Resolve;
        resolver.classify_ucode = &Fixture::Classify;
        resolver.is_big_endian = &Fixture::IsBigEndian;
        resolver.accept_opcode = &Fixture::Accept;
        return resolver;
    }
};

struct ReplacementContext {
    const void* image;
    uint32_t w0;
    const char* result;
    int calls;
};

ReplacementContext* g_replacement_ctx = nullptr;

const char* ReplacementCallback(void* /*user*/, const void* image, uint32_t w0) {
    ReplacementContext* ctx = g_replacement_ctx;
    if (ctx == nullptr) return nullptr;
    ++ctx->calls;
    ctx->image = image;
    ctx->w0 = w0;
    return ctx->result;
}

void WritePacket(uint8_t* at, uint32_t w0, uint32_t w1) {
    std::memcpy(at, &w0, 4);
    std::memcpy(at + 4, &w1, 4);
}

void WritePacketBigEndian(uint8_t* at, uint32_t w0, uint32_t w1) {
    at[0] = static_cast<uint8_t>(w0 >> 24);
    at[1] = static_cast<uint8_t>(w0 >> 16);
    at[2] = static_cast<uint8_t>(w0 >> 8);
    at[3] = static_cast<uint8_t>(w0);
    at[4] = static_cast<uint8_t>(w1 >> 24);
    at[5] = static_cast<uint8_t>(w1 >> 16);
    at[6] = static_cast<uint8_t>(w1 >> 8);
    at[7] = static_cast<uint8_t>(w1);
}

uint32_t MoveWordSegment(uint32_t segment) {
    /* GBI1 gImmp21: offset = segment * 4 in bits 8..23, index 0x06 in 0..7. */
    return (0xBCu << 24) | ((segment * 4) << 8) | 0x06u;
}

uint32_t Op(uint32_t opcode) {
    return opcode << 24;
}

/* GBI1 gSPVertex: n in bits 10..15, length in bits 0..9. */
uint32_t VtxPacket(uint32_t count) {
    return Op(kGbiVtx) | (count << 10) | (16u * count - 1u);
}

void WriteBeHalf(uint8_t* at, uint16_t value) {
    at[0] = static_cast<uint8_t>(value >> 8);
    at[1] = static_cast<uint8_t>(value);
}

void WriteHostHalf(uint8_t* at, uint16_t value) {
    std::memcpy(at, &value, 2);
}

void WriteBeWord(uint8_t* at, uint32_t value) {
    at[0] = static_cast<uint8_t>(value >> 24);
    at[1] = static_cast<uint8_t>(value >> 16);
    at[2] = static_cast<uint8_t>(value >> 8);
    at[3] = static_cast<uint8_t>(value);
}

void WriteBeVertex(uint8_t* at, uint16_t x, uint16_t y, uint16_t z,
                   uint16_t flag, uint16_t s, uint16_t t,
                   const uint8_t tail[4]) {
    WriteBeHalf(at + 0, x);
    WriteBeHalf(at + 2, y);
    WriteBeHalf(at + 4, z);
    WriteBeHalf(at + 6, flag);
    WriteBeHalf(at + 8, s);
    WriteBeHalf(at + 10, t);
    std::memcpy(at + 12, tail, 4);
}

void WriteHostVertex(uint8_t* at, uint16_t x, uint16_t y, uint16_t z,
                     uint16_t flag, uint16_t s, uint16_t t,
                     const uint8_t tail[4]) {
    WriteHostHalf(at + 0, x);
    WriteHostHalf(at + 2, y);
    WriteHostHalf(at + 4, z);
    WriteHostHalf(at + 6, flag);
    WriteHostHalf(at + 8, s);
    WriteHostHalf(at + 10, t);
    std::memcpy(at + 12, tail, 4);
}

int16_t ReadHostS16(const uint8_t* at) {
    int16_t value;
    std::memcpy(&value, at, 2);
    return value;
}

uint16_t ReadHostU16(const uint8_t* at) {
    uint16_t value;
    std::memcpy(&value, at, 2);
    return value;
}

}  // namespace

int main() {
    alignas(16) uint8_t bankA[0x1000];
    alignas(16) uint8_t bankB[0x1000];
    alignas(16) uint8_t external[0x1000];
    std::memset(bankA, 0, sizeof(bankA));
    std::memset(bankB, 0, sizeof(bankB));
    std::memset(external, 0, sizeof(external));

    const uint32_t tokenA = 0x10000000u;
    const uint32_t tokenB = 0x10001000u;
    const uint32_t tokenExternal = 0x10002000u;
    const uint32_t absoluteVram = 0x8029A060u;
    const uint32_t absoluteVram2 = 0x802A0000u;
    const uint32_t fullWidthToken = 0x10003000u;
    const auto fullWidthPointer =
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x00007FF6AABBCCDDULL));

    Fixture fixture;
    fixture.tokens[tokenA] = bankA;
    fixture.tokens[tokenB] = bankB;
    fixture.tokens[tokenExternal] = external;
    fixture.tokens[absoluteVram] = external + 0x100;
    fixture.tokens[absoluteVram2] = external + 0x200;
    fixture.tokens[fullWidthToken] = fullWidthPointer;
    fixture.tokens[0x10004000u] = external + 0x300;  // ucode data
    fixture.tokens[0x10004010u] = external + 0x400;  // S2DEX text

    // --- 1. static nested list, segment 1 binds bank A -----------------------
    uint8_t* list = bankA;
    WritePacket(list + 0x00, MoveWordSegment(1), tokenA);
    WritePacket(list + 0x08, VtxPacket(1), 0x01000010u);
    WritePacket(list + 0x10, Op(kGbiDl), 0x01000020u);
    WritePacket(list + 0x18, Op(kGbiEndDl), 0);
    WritePacket(bankA + 0x20, Op(kGbiMtx), 0x01000040u);
    WritePacket(bankA + 0x28, Op(kGbiEndDl), 0);

    uint64_t arena[65536] = {};
    size_t arena_used = 0;
    Diagnostics diag{};
    TranslatedList translated{};
    bool ok = TranslateList(bankA, 0x20, fixture.Resolver(), arena,
                            sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                            Microcode::F3DEX, &diag);
    Check(ok, "static nested list translates");
    if (ok) {
        Check(translated.word_count == 8, "static list command count");
        Check(translated.words[0] == MoveWordSegment(1), "segment command w0 preserved");
        Check(translated.words[1] == reinterpret_cast<uintptr_t>(bankA),
              "segment base becomes host pointer");
        Check(translated.words[3] == reinterpret_cast<uintptr_t>(bankA + 0x10),
              "G_VTX token resolves through segment 1");
        Check(translated.words[5] != 0, "G_DL carries a translated buffer pointer");
        auto* child = reinterpret_cast<uint64_t*>(translated.words[5]);
        Check(child[0] == Op(kGbiMtx), "nested first opcode");
        Check(child[1] == reinterpret_cast<uintptr_t>(bankA + 0x40),
              "nested G_MTX resolves through the same segment");
        Check(child[2] == Op(kGbiEndDl), "nested list terminates with G_ENDDL");
        Check(translated.words[6] == Op(kGbiEndDl), "top list terminates with G_ENDDL");
    }

    // --- 2. same token, different bank --------------------------------------
    WritePacket(bankB + 0x00, MoveWordSegment(1), tokenB);
    WritePacket(bankB + 0x08, VtxPacket(1), 0x01000010u);
    WritePacket(bankB + 0x10, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankB, 0x18, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "reused segment token in bank B translates");
    if (ok) {
        Check(translated.words[1] == reinterpret_cast<uintptr_t>(bankB),
              "bank B base is distinct from bank A");
        Check(translated.words[3] == reinterpret_cast<uintptr_t>(bankB + 0x10),
              "same 0x01000010 token resolves into bank B");
    }

    // --- 3. rebind inside one list ------------------------------------------
    WritePacket(bankA + 0x40, MoveWordSegment(1), tokenA);
    WritePacket(bankA + 0x48, VtxPacket(1), 0x01000010u);
    WritePacket(bankA + 0x50, MoveWordSegment(1), tokenB);
    WritePacket(bankA + 0x58, VtxPacket(1), 0x01000010u);
    WritePacket(bankA + 0x60, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x40, 0x28, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "segment rebind list translates");
    if (ok) {
        Check(translated.words[3] == reinterpret_cast<uintptr_t>(bankA + 0x10),
              "first operand uses bank A");
        Check(translated.words[7] == reinterpret_cast<uintptr_t>(bankB + 0x10),
              "second operand uses bank B after the rebind");
    }

    // --- 4. absolute 0x80 token ---------------------------------------------
    WritePacket(bankA + 0x80, VtxPacket(1), absoluteVram);
    WritePacket(bankA + 0x88, VtxPacket(1), absoluteVram2);
    WritePacket(bankA + 0x90, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x80, 0x18, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "absolute VRAM tokens translate");
    if (ok) {
        Check(translated.words[1] == reinterpret_cast<uintptr_t>(external + 0x100),
              "0x8029A060 resolves to its host object");
        Check(translated.words[3] == reinterpret_cast<uintptr_t>(external + 0x200),
              "0x802A0000 resolves to its host object");
    }

    // --- 5. scalar byte order and multiword preservation --------------------
    WritePacket(bankA + 0xA0, 0xFC000000u, 0x12345678u);
    WritePacket(bankA + 0xA8, 0xE7000000u, 0xDEADBEEFu);
    WritePacket(bankA + 0xB0, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0xA0, 0x18, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "scalar list translates");
    if (ok) {
        Check(translated.words[0] == 0xFC000000u && translated.words[1] == 0x12345678u,
              "G_SETCOMBINE words are copied exactly (no byte swap)");
        Check(translated.words[2] == 0xE7000000u && translated.words[3] == 0xDEADBEEFu,
              "second scalar packet is preserved");
    }

    // --- 6. full-width native reference -------------------------------------
    WritePacket(bankA + 0xC0, VtxPacket(1), fullWidthToken);
    WritePacket(bankA + 0xC8, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0xC0, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "full-width token translates");
    if (ok) {
        Check(translated.words[1] == static_cast<uintptr_t>(0x00007FF6AABBCCDDULL),
              "64-bit host pointer is preserved without truncation");
    }

    // --- 7. unresolved segment fails visibly --------------------------------
    WritePacket(bankA + 0xD0, VtxPacket(1), 0x02000010u);
    WritePacket(bankA + 0xD8, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0xD0, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(!ok, "unbound segment fails closed");
    Check(diag.failed, "diagnostics flag is set");
    Check(diag.opcode == kGbiVtx && diag.source_offset == 0,
          "diagnostics carry opcode and packet offset");
    Check(std::strstr(diag.message, "unbound segment") != nullptr,
          "diagnostic names the unbound segment");

    // --- 8. unclassified ucode load fails visibly ---------------------------
    WritePacket(bankA + 0xE0, Op(kGbiRdpHalf1), 0x10004000u);
    WritePacket(bankA + 0xE8, Op(kGbiLoadUcode), 0x10004010u);
    WritePacket(bankA + 0xF0, Op(kGbiEndDl), 0);
    arena_used = 0;
    Diagnostics noClassifier{};
    TokenResolver onlyResolve{&fixture, &Fixture::Resolve, nullptr};
    ok = TranslateList(bankA + 0xE0, 0x18, onlyResolve, arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &noClassifier);
    Check(!ok, "ucode load without a classifier fails closed");
    Check(std::strstr(noClassifier.message, "cannot be classified") != nullptr,
          "diagnostic names the unclassified ucode load");

    // --- 9. S2DEX is a distinct, unsupported switch -------------------------
    // The pinned Fast3D s2dexHandlers table uses F3DEX2 opcode numbers, while
    // this game emits GBI1 S2DEX. Failing at the switch is truthful; silently
    // reinterpreting the opcode would not be.
    fixture.s2dex_text = external + 0x400;
    WritePacket(bankA + 0x100, Op(kGbiRdpHalf1), 0x10004000u);
    WritePacket(bankA + 0x108, Op(kGbiLoadUcode), 0x10004010u);
    WritePacket(bankA + 0x110, MoveWordSegment(1), tokenB);
    WritePacket(bankA + 0x118, Op(kGbiS2dBg1Cyc), 0x01000010u);
    WritePacket(bankA + 0x120, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x100, 0x28, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(!ok, "S2DEX switch fails closed");
    Check(std::strstr(diag.message, "S2DEX microcode") != nullptr,
          "S2DEX failure names the microcode");

    // --- 9b. Sprite2D is not S2DEX: it is expanded, not rejected ----------
    // The legacy sprite ucode is a distinct microcode from S2DEX. Its commands
    // are consumed by the translator and become standard F3DEX/RDP packets, so
    // the output never contains 0x09/0xBE/0xBD. See sprite2d_path_test for the
    // full producer proof and the precise negative cases.
    fixture.s2dex_text = nullptr;
    fixture.sprite2d_text = external + 0x410;
    fixture.tokens[0x10004020u] = external + 0x410;
    uint8_t* descriptor = external + 0x600;
    void* spriteImage = external + 0x800;
    std::memset(descriptor, 0, 32);
    std::memcpy(descriptor + 0, &spriteImage, sizeof(spriteImage));
    *reinterpret_cast<int16_t*>(descriptor + 16) = 4; /* stride */
    *reinterpret_cast<int16_t*>(descriptor + 18) = 4; /* width */
    *reinterpret_cast<int16_t*>(descriptor + 20) = 4; /* height */
    descriptor[22] = 0;                               /* G_IM_FMT_RGBA */
    descriptor[23] = 2;                               /* G_IM_SIZ_16b */
    fixture.tokens[0x10004040u] = descriptor;
    WritePacket(bankA + 0x130, Op(kGbiRdpHalf1), 0x10004000u);
    WritePacket(bankA + 0x138, Op(kGbiLoadUcode), 0x10004020u);
    WritePacket(bankA + 0x140, Op(kGbiSprite2DBase) | 32u, 0x10004040u);
    WritePacket(bankA + 0x148, 0xBE000000u, (1024u << 16) | 1024u);
    WritePacket(bankA + 0x150, 0xBD000000u, 0);
    WritePacket(bankA + 0x158, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x130, 0x30, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "Sprite2D switch expands instead of failing closed");
    if (ok) {
        Check(translated.sprite_draws == 1, "Sprite2D diagnostics count one draw");
        Check(translated.sprite_rectangles == 1, "Sprite2D diagnostics count one rectangle");
        bool rawSpriteCommand = false;
        for (size_t i = 0; i + 1 < translated.word_count; i += 2) {
            const uint32_t op = static_cast<uint32_t>(translated.words[i]) >> 24;
            if (op == 0x09u || op == 0xBEu || op == 0xBDu) {
                rawSpriteCommand = true;
            }
        }
        Check(!rawSpriteCommand, "no raw Sprite2D command reaches the renderer");
    }
    {
        const char* sprite_replacement = "__OTR__hdtex/sprite2d_replacement";
        ReplacementContext sprite_ctx{nullptr, 0, sprite_replacement, 0};
        g_replacement_ctx = &sprite_ctx;
        TokenResolver hd = fixture.Resolver();
        hd.texture_replacement = &ReplacementCallback;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(bankA + 0x130, 0x30, hd, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok, "Sprite2D expansion with replacement still translates");
        bool spriteReplaced = false;
        if (ok) {
            for (size_t i = 0; i < translated.word_count; ++i) {
                if (translated.words[i] ==
                    reinterpret_cast<uintptr_t>(sprite_replacement)) {
                    spriteReplaced = true;
                }
            }
            Check(sprite_ctx.calls == 1 && sprite_ctx.image == spriteImage &&
                      sprite_ctx.w0 ==
                          ((kGbiSetTImg << 24) | (2u << 19) | 3u),
                  "Sprite2D texture callback sees source image and G_SETIMG w0");
        }
        Check(spriteReplaced,
              "Sprite2D-emitted G_SETIMG uses the HD replacement operand");
        g_replacement_ctx = nullptr;
    }
    {
        /* Full 256x128 title logo descriptor: the stock path needs TMEM
           bands, but an HD replacement uploads one full texture in the SDK,
           so it must expand as one rectangle (no shifted band copies). */
        *reinterpret_cast<int16_t*>(descriptor + 16) = 256; /* stride */
        *reinterpret_cast<int16_t*>(descriptor + 18) = 256; /* width */
        *reinterpret_cast<int16_t*>(descriptor + 20) = 128; /* height */
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(bankA + 0x130, 0x30, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.sprite_rectangles > 1,
              "stock full title-logo Sprite2D still splits into TMEM bands");
        const char* sprite_replacement = "__OTR__hdtex/title_full";
        ReplacementContext title_ctx{nullptr, 0, sprite_replacement, 0};
        g_replacement_ctx = &title_ctx;
        TokenResolver hd = fixture.Resolver();
        hd.texture_replacement = &ReplacementCallback;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(bankA + 0x130, 0x30, hd, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.sprite_rectangles == 1,
              "full-image HD Sprite2D replacement collapses to one rectangle");
        Check(ok && title_ctx.calls == 1 && title_ctx.image == spriteImage &&
                  title_ctx.w0 ==
                      ((kGbiSetTImg << 24) | (2u << 19) | 255u),
              "full-image HD Sprite2D callback runs once with full stride w0");
        bool sawReplacement = false;
        bool sawFullSetTile = false;
        bool sawFullLoadTile = false;
        if (ok) {
            for (size_t i = 0; i + 1 < translated.word_count; i += 2) {
                const uint32_t w0 =
                    static_cast<uint32_t>(translated.words[i]);
                const uint32_t w1 =
                    static_cast<uint32_t>(translated.words[i + 1]);
                if (translated.words[i + 1] ==
                    reinterpret_cast<uintptr_t>(sprite_replacement)) {
                    sawReplacement = true;
                }
                if ((w0 >> 24) == 0xF5u &&
                    (((w0 >> 9) & 0x1FFu) == 64u)) {
                    sawFullSetTile = true;
                }
                if ((w0 >> 24) == 0xF4u && w0 == (0xF4u << 24) &&
                    w1 == ((7u << 24) | (1020u << 12) | 508u)) {
                    sawFullLoadTile = true;
                }
            }
        }
        Check(sawReplacement && sawFullSetTile && sawFullLoadTile,
              "single HD title rectangle loads the full 256x128 source once");
        g_replacement_ctx = nullptr;
    }
    {
        /* A subimage/cropped descriptor must not use the full-image HD
           single-rectangle path: fail closed to the stock tiled path and do
           not query an HD replacement that could upload shifted copies. */
        *reinterpret_cast<int16_t*>(descriptor + 16) = 256; /* stride */
        *reinterpret_cast<int16_t*>(descriptor + 18) = 128; /* width < stride */
        *reinterpret_cast<int16_t*>(descriptor + 20) = 128; /* height */
        *reinterpret_cast<int16_t*>(descriptor + 24) = 16;  /* offset_s */
        const char* sprite_replacement = "__OTR__hdtex/subimage";
        ReplacementContext sub_ctx{nullptr, 0, sprite_replacement, 0};
        g_replacement_ctx = &sub_ctx;
        TokenResolver hd = fixture.Resolver();
        hd.texture_replacement = &ReplacementCallback;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(bankA + 0x130, 0x30, hd, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        bool sawSubReplacement = false;
        if (ok) {
            for (size_t i = 0; i + 1 < translated.word_count; ++i) {
                if (translated.words[i + 1] ==
                    reinterpret_cast<uintptr_t>(sprite_replacement)) {
                    sawSubReplacement = true;
                }
            }
        }
        Check(ok && translated.sprite_rectangles > 1,
              "non-full-image HD Sprite2D falls back to stock TMEM bands");
        Check(ok && sub_ctx.calls == 0 && !sawSubReplacement,
              "non-full-image HD Sprite2D does not query or emit replacement");
        g_replacement_ctx = nullptr;
    }
    {
        /* A flipped full-width descriptor must also fail closed: the HD
           texture is one full image, while stock flip UVs select a mirrored
           crop that would not match the full replacement. */
        *reinterpret_cast<int16_t*>(descriptor + 16) = 256; /* stride */
        *reinterpret_cast<int16_t*>(descriptor + 18) = 256; /* width */
        *reinterpret_cast<int16_t*>(descriptor + 20) = 128; /* height */
        *reinterpret_cast<int16_t*>(descriptor + 24) = 0;   /* offset_s */
        *reinterpret_cast<int16_t*>(descriptor + 26) = 0;   /* offset_t */
        const char* sprite_replacement = "__OTR__hdtex/flipped";
        const uint32_t flips[2] = {0xBE000100u, 0xBE000001u}; /* flip_x, flip_y */
        const char* names[2] = {
            "flipped-X HD Sprite2D falls back to stock TMEM bands",
            "flipped-Y HD Sprite2D falls back to stock TMEM bands",
        };
        const char* no_query_names[2] = {
            "flipped-X HD Sprite2D does not query or emit replacement",
            "flipped-Y HD Sprite2D does not query or emit replacement",
        };
        for (int i = 0; i < 2; ++i) {
            WritePacket(bankA + 0x148, flips[i], (1024u << 16) | 1024u);
            ReplacementContext flip_ctx{nullptr, 0, sprite_replacement, 0};
            g_replacement_ctx = &flip_ctx;
            TokenResolver hd = fixture.Resolver();
            hd.texture_replacement = &ReplacementCallback;
            arena_used = 0;
            std::memset(&diag, 0, sizeof(diag));
            std::memset(&translated, 0, sizeof(translated));
            ok = TranslateList(bankA + 0x130, 0x30, hd, arena,
                               sizeof(arena) / sizeof(arena[0]), &arena_used,
                               &translated, Microcode::F3DEX, &diag);
            bool sawFlipReplacement = false;
            if (ok) {
                for (size_t w = 0; w + 1 < translated.word_count; ++w) {
                    if (translated.words[w + 1] ==
                        reinterpret_cast<uintptr_t>(sprite_replacement)) {
                        sawFlipReplacement = true;
                    }
                }
            }
            Check(ok && translated.sprite_rectangles > 1, names[i]);
            Check(ok && flip_ctx.calls == 0 && !sawFlipReplacement,
                  no_query_names[i]);
            g_replacement_ctx = nullptr;
        }
        WritePacket(bankA + 0x148, 0xBE000000u, (1024u << 16) | 1024u);
    }
    fixture.sprite2d_text = nullptr;

    // --- 10. nested cycle fails closed --------------------------------------
    WritePacket(bankA + 0x140, MoveWordSegment(1), tokenA);
    WritePacket(bankA + 0x148, Op(kGbiDl), 0x01000140u);
    WritePacket(bankA + 0x150, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x140, 0x18, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(!ok, "nested cycle fails closed");
    Check(std::strstr(diag.message, "cycle") != nullptr ||
              std::strstr(diag.message, "nesting") != nullptr,
          "cycle diagnostic is explicit");

    // --- 11. nested rebind persists into the caller (RSP state semantics) ---
    WritePacket(bankA + 0x180, MoveWordSegment(1), tokenA);
    WritePacket(bankA + 0x188, Op(kGbiDl), 0x010001A0u);
    WritePacket(bankA + 0x190, VtxPacket(1), 0x01000010u);
    WritePacket(bankA + 0x198, Op(kGbiEndDl), 0);
    WritePacket(bankA + 0x1A0, MoveWordSegment(1), tokenB);
    WritePacket(bankA + 0x1A8, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x180, 0x20, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "nested rebind list translates");
    if (ok) {
        Check(translated.words[5] == reinterpret_cast<uintptr_t>(bankB + 0x10),
              "child segment rebind persists after G_DL returns");
    }

    // --- 12. synthetic F3DEX handler header --------------------------------
    WritePacket(bankA + 0x1C0, MoveWordSegment(1), tokenA);
    WritePacket(bankA + 0x1C8, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x1C0, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag, true);
    Check(ok, "ucode-header list translates");
    if (ok) {
        Check(translated.word_count == 8, "header adds two commands");
        Check(translated.words[0] == ((0xDDu << 24) | 2u),
              "header selects ucode_f3dex");
        Check(translated.words[2] == 0, "header includes the skipped command");
        Check(translated.words[4] == MoveWordSegment(1),
              "first real command follows the header");
    }

    // --- 13. ROM-backed lists are big-endian --------------------------------
    // The game loads segment 1/4/5 from the big-endian cartridge. A list of
    // gDPPipeSync (E7) followed by gSPEndDisplayList (B8) must translate to
    // E7 B8, not E7 00 B8, and no scalar word may be byte-swapped twice.
    alignas(16) uint8_t bankC[0x400];
    std::memset(bankC, 0, sizeof(bankC));
    const uint32_t tokenC = 0x10005000u;
    fixture.tokens[tokenC] = bankC;
    fixture.be_begin = bankC;
    fixture.be_end = bankC + sizeof(bankC);

    WritePacketBigEndian(bankC + 0x00, 0xE7000000u, 0x00000000u);
    WritePacketBigEndian(bankC + 0x08, 0xFC000000u, 0x12345678u);
    WritePacketBigEndian(bankC + 0x10, 0xB8000000u, 0x00000000u);
    arena_used = 0;
    ok = TranslateList(bankC, 0x18, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian list translates");
    if (ok) {
        Check(translated.word_count == 6, "big-endian list command count");
        Check(translated.words[0] == 0xE7000000u && translated.words[1] == 0,
              "E7 survives as E7, not E7 00 B8");
        Check(translated.words[2] == 0xFC000000u && translated.words[3] == 0x12345678u,
              "big-endian scalar words are swapped exactly once");
        Check(translated.words[4] == 0xB8000000u, "B8 is the end of the list");
    }

    // --- 14. big-endian structured operands get a host copy -----------------
    // The vertex lives inside the registered big-endian range (bankC).
    uint8_t* beVtx = bankC + 0x80;
    std::memset(beVtx, 0, 16);
    beVtx[0] = 0x12;
    beVtx[1] = 0x34; /* x = 0x1234 */
    const uint32_t beVtxToken = 0x10006000u;
    fixture.tokens[beVtxToken] = beVtx;
    WritePacketBigEndian(bankC + 0x20, VtxPacket(1), beVtxToken);
    WritePacketBigEndian(bankC + 0x28, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankC + 0x20, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian Vtx list translates");
    if (ok) {
        auto* copied = reinterpret_cast<const int16_t*>(translated.words[1]);
        Check(copied != reinterpret_cast<const int16_t*>(beVtx),
              "big-endian Vtx is copied, not handed to Fast3D");
        Check(copied[0] == 0x1234, "Vtx x is host order in the copy");
    }

    // --- 14b. big-endian G_MTX uses the GBI1 length field -------------------
    uint8_t* beMtx = bankC + 0xA0;
    std::memset(beMtx, 0, 64);
    beMtx[0] = 0x12;
    beMtx[1] = 0x34;
    beMtx[2] = 0x56;
    beMtx[3] = 0x78; /* first fixed-point word 0x12345678 */
    const uint32_t beMtxToken = 0x10009000u;
    fixture.tokens[beMtxToken] = beMtx;
    WritePacketBigEndian(bankC + 0x60, Op(kGbiMtx) | 64u, beMtxToken);
    WritePacketBigEndian(bankC + 0x68, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankC + 0x60, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian G_MTX translates");
    if (ok) {
        auto* copied = reinterpret_cast<const uint32_t*>(translated.words[1]);
        Check(copied != reinterpret_cast<const uint32_t*>(beMtx), "big-endian Mtx is copied");
        Check(copied[0] == 0x12345678u, "Mtx first word is host order");
    }

    // --- 14c. big-endian G_MOVEMEM viewport uses GBI1 index 0x80 ------------
    uint8_t* beVp = bankC + 0x110;
    std::memset(beVp, 0, 16);
    beVp[0] = 0x02;
    beVp[1] = 0x80; /* scale = 0x0280 */
    const uint32_t beVpToken = 0x1000A000u;
    fixture.tokens[beVpToken] = beVp;
    WritePacketBigEndian(bankC + 0x70, Op(kGbiMovemem) | (0x80u << 16) | 16u, beVpToken);
    WritePacketBigEndian(bankC + 0x78, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankC + 0x70, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian G_MOVEMEM viewport translates");
    if (ok) {
        auto* copied = reinterpret_cast<const uint16_t*>(translated.words[1]);
        Check(copied != reinterpret_cast<const uint16_t*>(beVp), "big-endian viewport is copied");
        Check(copied[0] == 0x0280, "viewport scale is host order");
    }

    // --- 15. a big-endian list may reference a host-order operand -----------
    alignas(8) int16_t hostVtx[8] = {0x1234, 0, 0, 0, 0, 0, 0, 0};
    const uint32_t hostVtxToken = 0x10007000u;
    fixture.tokens[hostVtxToken] = hostVtx;
    WritePacketBigEndian(bankC + 0x40, VtxPacket(1), hostVtxToken);
    WritePacketBigEndian(bankC + 0x48, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankC + 0x40, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian list with a host operand translates");
    if (ok) {
        Check(translated.words[1] == reinterpret_cast<uintptr_t>(hostVtx),
              "host-order operand is not byte-swapped");
    }

    // --- 16. a host list may reference a big-endian operand -----------------
    WritePacket(bankA + 0x200, VtxPacket(1), beVtxToken);
    WritePacket(bankA + 0x208, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x200, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "host list with a big-endian operand translates");
    if (ok) {
        auto* copied = reinterpret_cast<const int16_t*>(translated.words[1]);
        Check(copied != reinterpret_cast<const int16_t*>(beVtx),
              "big-endian operand from a host list is copied");
        Check(copied[0] == 0x1234, "host-list big-endian operand is host order");
    }

    // --- 17. unsupported opcodes fail in nested lists -----------------------
    // A renderer-side scan of the top-level list cannot see this command.
    fixture.tokens[0x10008000u] = bankA + 0x260;
    WritePacket(bankA + 0x240, Op(kGbiDl), 0x10008000u);
    WritePacket(bankA + 0x248, Op(kGbiEndDl), 0);
    WritePacket(bankA + 0x260, 0xF0000000u, 0);
    WritePacket(bankA + 0x268, Op(kGbiEndDl), 0);
    arena_used = 0;
    ok = TranslateList(bankA + 0x240, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(!ok, "nested unsupported opcode fails closed");
    Check(diag.opcode == 0xF0, "nested failure carries the child opcode");
    Check(diag.source_offset == 0, "nested failure carries the child offset");
    Check(std::strstr(diag.message, "not supported") != nullptr,
          "nested failure reason is explicit");

    // --- 18. big-endian G_VTX preserves bytewise RGBA/normal tail -----------
    // A vertex is six 16-bit fields followed by four independent 8-bit
    // fields. Only the six 16-bit fields may be byte-swapped.
    uint8_t* richBase = bankC + 0x180;
    const uint8_t tailV0[4] = {0x11, 0x22, 0x33, 0x44};
    const uint8_t tailV1[4] = {0x80, 0x7F, 0x01, 0xFE};
    const uint8_t tailV2[4] = {0x00, 0xFF, 0x7F, 0x80};
    WriteBeVertex(richBase + 0x00, 0x8001u, 0xFFFEu, 0x7FFFu, 0x1234u,
                  0x8000u, 0x002Au, tailV0);
    WriteBeVertex(richBase + 0x10, 0x1234u, 0xF830u, 0xFFFFu, 0xABCDu,
                  0x0100u, 0xFE00u, tailV1);
    WriteBeVertex(richBase + 0x20, 0x8000u, 0xFFFFu, 0x8001u, 0xFFFFu,
                  0x7FFFu, 0x8000u, tailV2);
    uint8_t richExpected[48];
    WriteHostVertex(richExpected + 0x00, 0x8001u, 0xFFFEu, 0x7FFFu, 0x1234u,
                    0x8000u, 0x002Au, tailV0);
    WriteHostVertex(richExpected + 0x10, 0x1234u, 0xF830u, 0xFFFFu, 0xABCDu,
                    0x0100u, 0xFE00u, tailV1);
    WriteHostVertex(richExpected + 0x20, 0x8000u, 0xFFFFu, 0x8001u, 0xFFFFu,
                    0x7FFFu, 0x8000u, tailV2);
    uint8_t richBackup[48];
    std::memcpy(richBackup, richBase, sizeof(richBackup));
    const uint32_t richToken = 0x1000D000u;
    fixture.tokens[richToken] = richBase;
    WritePacketBigEndian(bankC + 0x1C0, VtxPacket(3), richToken);
    WritePacketBigEndian(bankC + 0x1C8, Op(kGbiEndDl), 0);
    uint8_t richListBackup[16];
    std::memcpy(richListBackup, bankC + 0x1C0, sizeof(richListBackup));
    arena_used = 0;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    arena[10] = 0xA5A5A5A55A5A5A5AULL;
    ok = TranslateList(bankC + 0x1C0, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian G_VTX multi-vertex list translates");
    if (ok) {
        Check(translated.word_count == 4, "big-endian G_VTX multi-vertex command count");
        const auto* copy = reinterpret_cast<const uint8_t*>(translated.words[1]);
        Check(copy != richBase, "big-endian multi-vertex operand is copied");
        Check(arena_used == 10, "big-endian multi-vertex arena usage is 6 copy + 4 list");
        const uintptr_t arena_addr = reinterpret_cast<uintptr_t>(arena);
        const uintptr_t copy_addr = reinterpret_cast<uintptr_t>(copy);
        Check(copy_addr >= arena_addr &&
                  copy_addr + sizeof(richExpected) <= arena_addr + arena_used * 8,
              "vertex copy stays inside the used arena");
        Check((copy_addr & 7u) == 0u, "vertex copy is 8-byte aligned");
        Check(arena[10] == 0xA5A5A5A55A5A5A5AULL,
              "vertex copy does not clobber the arena guard word");
        Check(std::memcmp(richBase, richBackup, sizeof(richBackup)) == 0,
              "big-endian vertex source is unchanged");
        Check(std::memcmp(bankC + 0x1C0, richListBackup, sizeof(richListBackup)) == 0,
              "big-endian vertex list source is unchanged");
        Check(std::memcmp(copy + 0x00, richExpected + 0x00, 16) == 0,
              "vertex 0 all 16 bytes match host expectation");
        Check(std::memcmp(copy + 0x10, richExpected + 0x10, 16) == 0,
              "vertex 1 all 16 bytes match host expectation");
        Check(std::memcmp(copy + 0x20, richExpected + 0x20, 16) == 0,
              "vertex 2 all 16 bytes match host expectation");
        Check(ReadHostS16(copy + 0) == -32767 && ReadHostS16(copy + 2) == -2 &&
                  ReadHostS16(copy + 4) == 32767 &&
                  ReadHostS16(copy + 8) == -32768 && ReadHostS16(copy + 10) == 42,
              "vertex 0 signed coordinates and texture coordinates");
        Check(ReadHostS16(copy + 16) == 4660 && ReadHostS16(copy + 18) == -2000 &&
                  ReadHostS16(copy + 20) == -1 &&
                  ReadHostS16(copy + 24) == 256 && ReadHostS16(copy + 26) == -512,
              "vertex 1 signed coordinates and texture coordinates");
        Check(ReadHostS16(copy + 32) == -32768 && ReadHostS16(copy + 34) == -1 &&
                  ReadHostS16(copy + 36) == -32767 &&
                  ReadHostS16(copy + 40) == 32767 && ReadHostS16(copy + 42) == -32768,
              "vertex 2 signed coordinates and texture coordinates");
        Check(ReadHostU16(copy + 6) == 0x1234u && ReadHostU16(copy + 22) == 0xABCDu &&
                  ReadHostU16(copy + 38) == 0xFFFFu,
              "vertex flags are host order and unsigned");
        Check(std::memcmp(copy + 12, tailV0, 4) == 0,
              "vertex 0 RGBA bytes are preserved");
        Check(std::memcmp(copy + 28, tailV1, 4) == 0,
              "vertex 1 normal/alpha bytes are preserved");
        Check(std::memcmp(copy + 44, tailV2, 4) == 0,
              "vertex 2 RGBA bytes are preserved");
    }

    // --- 19. host-order list referencing a big-endian vertex ----------------
    WritePacket(bankA + 0x600, VtxPacket(1), richToken);
    WritePacket(bankA + 0x608, Op(kGbiEndDl), 0);
    arena_used = 0;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    ok = TranslateList(bankA + 0x600, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "host list referencing big-endian vertex translates");
    if (ok) {
        const auto* copy = reinterpret_cast<const uint8_t*>(translated.words[1]);
        Check(copy != richBase, "host-list big-endian vertex is copied");
        Check(arena_used == 6, "host-list single-vertex arena usage is 2 copy + 4 list");
        Check(std::memcmp(copy, richExpected, 16) == 0,
              "host-list big-endian vertex all 16 bytes match");
        Check(std::memcmp(copy + 12, tailV0, 4) == 0,
              "host-list big-endian RGBA bytes are preserved");
        Check(std::memcmp(richBase, richBackup, sizeof(richBackup)) == 0,
              "host-list translation leaves big-endian source unchanged");
    }

    // --- 20. native host-order operands remain unchanged --------------------
    alignas(16) uint8_t nativeVtx[16];
    const uint8_t tailHost[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    WriteHostVertex(nativeVtx, 0x0123u, 0x0456u, 0x0789u, 0x0ABCu,
                    0x0DEFu, 0x0FEDu, tailHost);
    uint8_t nativeBackup[16];
    std::memcpy(nativeBackup, nativeVtx, sizeof(nativeBackup));
    const uint32_t hostToken = 0x1000C000u;
    fixture.tokens[hostToken] = nativeVtx;
    WritePacketBigEndian(bankC + 0x1D0, VtxPacket(1), hostToken);
    WritePacketBigEndian(bankC + 0x1D8, Op(kGbiEndDl), 0);
    WritePacket(bankA + 0x620, VtxPacket(1), hostToken);
    WritePacket(bankA + 0x628, Op(kGbiEndDl), 0);
    for (int hostCase = 0; hostCase < 2; ++hostCase) {
        const uint8_t* hostList = hostCase == 0 ? bankC + 0x1D0 : bankA + 0x620;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(hostList, 0x10, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                           Microcode::F3DEX, &diag);
        Check(ok, hostCase == 0 ? "big-endian list with native vertex translates"
                                : "host list with native vertex translates");
        if (ok) {
            Check(translated.words[1] ==
                      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(nativeVtx)),
                  "native vertex operand is passed through unchanged");
            Check(arena_used == 4, "native vertex does not allocate a copy");
            Check(std::memcmp(nativeVtx, nativeBackup, sizeof(nativeBackup)) == 0,
                  "native vertex source is unchanged");
        }
    }

    // --- 21. full matrix and viewport conversions remain unchanged ----------
    uint8_t* richVp = bankC + 0x120;
    const uint16_t vpFields[8] = {
        0x0280u, 0x01E0u, 0xFFF0u, 0xFFE0u, 0x0001u, 0x0002u, 0x0003u, 0x0004u,
    };
    uint8_t vpExpected[16];
    for (int i = 0; i < 8; ++i) {
        WriteBeHalf(richVp + 2 * i, vpFields[i]);
        WriteHostHalf(vpExpected + 2 * i, vpFields[i]);
    }
    uint8_t vpBackup[16];
    std::memcpy(vpBackup, richVp, sizeof(vpBackup));
    const uint32_t vpToken = 0x1000E000u;
    fixture.tokens[vpToken] = richVp;
    WritePacket(bankA + 0x640, Op(kGbiMovemem) | (0x80u << 16) | 16u, vpToken);
    WritePacket(bankA + 0x648, Op(kGbiEndDl), 0);
    arena_used = 0;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    ok = TranslateList(bankA + 0x640, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian viewport still translates");
    if (ok) {
        const auto* copy = reinterpret_cast<const uint8_t*>(translated.words[1]);
        Check(copy != richVp, "big-endian viewport is copied");
        Check(arena_used == 6, "viewport arena usage is 2 copy + 4 list");
        Check(std::memcmp(copy, vpExpected, sizeof(vpExpected)) == 0,
              "all eight viewport 16-bit fields are swapped");
        Check(std::memcmp(richVp, vpBackup, sizeof(vpBackup)) == 0,
              "big-endian viewport source is unchanged");
    }

    uint8_t* richMtx = bankC + 0x130;
    uint32_t mtxWords[16];
    uint8_t mtxExpected[64];
    uint8_t mtxBackup[64];
    for (int i = 0; i < 16; ++i) {
        mtxWords[i] = 0x11223344u + static_cast<uint32_t>(i) * 0x01010101u;
        WriteBeWord(richMtx + 4 * i, mtxWords[i]);
        std::memcpy(mtxExpected + 4 * i, &mtxWords[i], 4);
    }
    std::memcpy(mtxBackup, richMtx, sizeof(mtxBackup));
    const uint32_t richMtxToken = 0x1000E100u;
    fixture.tokens[richMtxToken] = richMtx;
    WritePacket(bankA + 0x660, Op(kGbiMtx) | 64u, richMtxToken);
    WritePacket(bankA + 0x668, Op(kGbiEndDl), 0);
    arena_used = 0;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    ok = TranslateList(bankA + 0x660, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "big-endian matrix still translates");
    if (ok) {
        const auto* copy = reinterpret_cast<const uint8_t*>(translated.words[1]);
        Check(copy != richMtx, "big-endian matrix is copied");
        Check(arena_used == 12, "matrix arena usage is 8 copy + 4 list");
        Check(std::memcmp(copy, mtxExpected, sizeof(mtxExpected)) == 0,
              "all sixteen matrix words are swapped once");
        Check(std::memcmp(richMtx, mtxBackup, sizeof(mtxBackup)) == 0,
              "big-endian matrix source is unchanged");
    }

    // --- 22. invalid vertex counts fail closed ------------------------------
    auto checkInvalidCount = [&](const char* label, uint32_t w0, uint32_t token,
                                 const uint8_t* source, const uint8_t* backup,
                                 size_t backup_bytes) {
        uint8_t* list = bankA + 0x680;
        WritePacket(list, w0, token);
        WritePacket(list + 8, Op(kGbiEndDl), 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        const bool result = TranslateList(
            list, 0x10, fixture.Resolver(), arena,
            sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
            Microcode::F3DEX, &diag);
        char message[160];
        std::snprintf(message, sizeof(message), "%s fails closed", label);
        Check(!result, message);
        std::snprintf(message, sizeof(message), "%s sets diag.failed", label);
        Check(diag.failed, message);
        std::snprintf(message, sizeof(message), "%s carries opcode/offset", label);
        Check(diag.opcode == kGbiVtx && diag.source_offset == 0, message);
        std::snprintf(message, sizeof(message), "%s names count out of range", label);
        Check(std::strstr(diag.message, "vertex count") != nullptr &&
                  std::strstr(diag.message, "out of range") != nullptr, message);
        std::snprintf(message, sizeof(message), "%s restores arena_used", label);
        Check(arena_used == 0, message);
        std::snprintf(message, sizeof(message), "%s leaves no partial output", label);
        Check(translated.words == nullptr && translated.word_count == 0, message);
        std::snprintf(message, sizeof(message), "%s leaves source unchanged", label);
        Check(std::memcmp(source, backup, backup_bytes) == 0, message);
    };
    const uint32_t count33 = Op(kGbiVtx) | (33u << 10) | (16u * 33u - 1u);
    const uint32_t count63 = Op(kGbiVtx) | (63u << 10) | (16u * 63u - 1u);
    checkInvalidCount("G_VTX BE count 0", Op(kGbiVtx), richToken,
                      richBase, richBackup, 48);
    checkInvalidCount("G_VTX BE count 33", count33, richToken,
                      richBase, richBackup, 48);
    checkInvalidCount("G_VTX BE count 63", count63, richToken,
                      richBase, richBackup, 48);
    checkInvalidCount("G_VTX host count 0", Op(kGbiVtx), hostToken,
                      nativeVtx, nativeBackup, 16);
    checkInvalidCount("G_VTX host count 33", count33, hostToken,
                      nativeVtx, nativeBackup, 16);

    // --- 23. vertex copy capacity failures and exact fit --------------------
    WritePacket(bankA + 0x700, VtxPacket(1), richToken);
    WritePacket(bankA + 0x708, Op(kGbiEndDl), 0);
    struct CapacityCase {
        size_t words;
        bool shouldSucceed;
    };
    const CapacityCase capacity_cases[] = {{1, false}, {5, false}, {6, true}};
    for (const auto& capacity : capacity_cases) {
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        const bool result = TranslateList(
            bankA + 0x700, 0x10, fixture.Resolver(), arena, capacity.words,
            &arena_used, &translated, Microcode::F3DEX, &diag);
        if (capacity.shouldSucceed) {
            Check(result, "single vertex fits exact six-word arena");
            Check(arena_used == 6, "exact-fit vertex arena usage is six words");
            if (result) {
                const auto* copy =
                    reinterpret_cast<const uint8_t*>(translated.words[1]);
                Check(std::memcmp(copy, richExpected, 16) == 0,
                      "exact-fit vertex copy matches host expectation");
                Check(std::memcmp(richBase, richBackup, sizeof(richBackup)) == 0,
                      "exact-fit translation leaves source unchanged");
            }
        } else {
            Check(!result, "undersized vertex arena fails closed");
            Check(diag.failed, "undersized vertex arena sets diag.failed");
            Check(std::strstr(diag.message, "arena exhausted") != nullptr,
                  "undersized vertex arena names exhaustion");
            Check(arena_used == 0, "undersized vertex arena restores arena_used");
            Check(translated.words == nullptr && translated.word_count == 0,
                  "undersized vertex arena leaves no partial output");
            Check(std::memcmp(richBase, richBackup, sizeof(richBackup)) == 0,
                  "undersized vertex arena leaves source unchanged");
        }
    }

    // --- 24. 32-vertex maximum and nonzero arena alignment ------------------
    uint8_t* maxBase = bankC + 0x200;
    uint8_t maxExpected[512];
    uint8_t maxBackup[512];
    for (int i = 0; i < 32; ++i) {
        const uint16_t x = static_cast<uint16_t>(0x8000u + i * 37u);
        const uint16_t y = static_cast<uint16_t>(0xF000u + i * 11u);
        const uint16_t z = static_cast<uint16_t>(i * 0x0101u + 1u);
        const uint16_t flag = static_cast<uint16_t>(0xA000u + i);
        const uint16_t s = static_cast<uint16_t>(0x7000u - i * 3u);
        const uint16_t t = static_cast<uint16_t>(0x8000u + i * 5u);
        const uint8_t tail[4] = {
            static_cast<uint8_t>(i), static_cast<uint8_t>(0x80u ^ i),
            static_cast<uint8_t>(0xFFu - i), static_cast<uint8_t>(0x01u + i),
        };
        WriteBeVertex(maxBase + i * 16, x, y, z, flag, s, t, tail);
        WriteHostVertex(maxExpected + i * 16, x, y, z, flag, s, t, tail);
    }
    std::memcpy(maxBackup, maxBase, sizeof(maxBackup));
    const uint32_t maxToken = 0x1000D100u;
    fixture.tokens[maxToken] = maxBase;
    WritePacket(bankA + 0x720, VtxPacket(32), maxToken);
    WritePacket(bankA + 0x728, Op(kGbiEndDl), 0);
    arena_used = 0;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    arena[68] = 0xDEADBEEFCAFEBABEULL;
    ok = TranslateList(bankA + 0x720, 0x10, fixture.Resolver(), arena, 68,
                       &arena_used, &translated, Microcode::F3DEX, &diag);
    Check(ok, "G_VTX 32-vertex maximum translates in exact 68-word arena");
    if (ok) {
        const auto* copy = reinterpret_cast<const uint8_t*>(translated.words[1]);
        Check(copy != maxBase, "32-vertex operand is copied");
        Check(arena_used == 68, "32-vertex arena usage is 64 copy + 4 list");
        Check(std::memcmp(copy, maxExpected, sizeof(maxExpected)) == 0,
              "all 32 vertices match host expectation");
        Check(std::memcmp(maxBase, maxBackup, sizeof(maxBackup)) == 0,
              "32-vertex source is unchanged");
        Check(arena[68] == 0xDEADBEEFCAFEBABEULL,
              "32-vertex translation preserves arena guard word");
        Check(ReadHostS16(copy + 0) == static_cast<int16_t>(0x8000u) &&
                  ReadHostS16(copy + 496) == static_cast<int16_t>(0x8000u + 31u * 37u),
              "32-vertex first and last signed x match");
    }

    WritePacket(bankA + 0x740, VtxPacket(1), richToken);
    WritePacket(bankA + 0x748, Op(kGbiEndDl), 0);
    arena_used = 3;
    std::memset(&diag, 0, sizeof(diag));
    std::memset(&translated, 0, sizeof(translated));
    ok = TranslateList(bankA + 0x740, 0x10, fixture.Resolver(), arena,
                       sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
                       Microcode::F3DEX, &diag);
    Check(ok, "single vertex with nonzero incoming arena_used translates");
    if (ok) {
        Check(arena_used == 10, "nonzero arena_used aligns to even word then grows");
        Check(reinterpret_cast<uint8_t*>(translated.words[1]) ==
                  reinterpret_cast<uint8_t*>(arena) + 4 * 8,
              "vertex copy starts at aligned arena word 4");
        Check(std::memcmp(reinterpret_cast<const void*>(translated.words[1]),
                          richExpected, 16) == 0,
              "non-aligned incoming arena copy matches host expectation");
    }

    // --- 25. Session 47: OTR_G_INVALTEXCACHE range command -----------------
    {
        alignas(16) uint8_t mutableImage[0x280];
        std::memset(mutableImage, 0, sizeof(mutableImage));
        const uint32_t imageToken = 0x1000E000u;
        fixture.tokens[imageToken] = mutableImage;
        uint8_t* rangeList = bankA + 0x760;
        const uint32_t opcodeByte = 0x34u;
        const uint32_t rangeLength = 0x28000u;
        const uint32_t rangeW0 = (opcodeByte << 24) | rangeLength;
        WritePacket(rangeList + 0, rangeW0, imageToken);
        WritePacket(rangeList + 8, Op(kGbiEndDl), 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(rangeList, 0x10, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok, "OTR_G_INVALTEXCACHE range command translates");
        if (ok) {
            Check(translated.word_count == 4,
                  "invalidation list preserves two commands");
            Check(translated.words[0] == rangeW0,
                  "invalidation w0 preserves opcode and 24-bit range length");
            Check(translated.words[1] ==
                      reinterpret_cast<uintptr_t>(mutableImage),
                  "invalidation w1 resolves the token to the mutable buffer");
            Check(translated.words[2] == Op(kGbiEndDl),
                  "invalidation list terminates");
        }
        Check(std::strcmp(Gbi1OpcodeName(0x34u, Microcode::F3DEX),
                          "G_INVALTEXCACHE") == 0,
              "invalidation opcode has a diagnostic name");

        // Full clear (w1 == 0, length 0) passes through unchanged.
        WritePacket(rangeList + 0, opcodeByte << 24, 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(rangeList, 0x10, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.words[0] == (opcodeByte << 24) &&
                  translated.words[1] == 0,
              "OTR_G_INVALTEXCACHE full clear passes through");

        // A range without a base pointer fails closed.
        WritePacket(rangeList + 0, rangeW0, 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(rangeList, 0x10, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(!ok && diag.failed && diag.opcode == 0x34u &&
                  std::strstr(diag.message, "requires a base") != nullptr,
              "range invalidation without a base fails closed");

        // An unresolved token fails closed.
        WritePacket(rangeList + 0, rangeW0, 0x1000EFFFu);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(rangeList, 0x10, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(!ok && diag.failed && diag.opcode == 0x34u,
              "unresolved invalidation base fails closed");
    }

    // --- 26. Optional HD texture replacement path ---------------------------
    {
        alignas(16) uint8_t sourceImage[0x800];
        std::memset(sourceImage, 0x5A, sizeof(sourceImage));
        const uint32_t imageToken = 0x1000F000u;
        fixture.tokens[imageToken] = sourceImage;
        uint8_t* texList = bankA + 0x780;
        const uint32_t setTimgW0 = (kGbiSetTImg << 24) | (2u << 19);
        WritePacket(texList + 0, setTimgW0, imageToken);
        WritePacket(texList + 8, Op(kGbiEndDl), 0);
        const char* replacement = "__OTR__hdtex/test_replacement";
        ReplacementContext replacement_ctx{nullptr, 0, replacement, 0};
        g_replacement_ctx = &replacement_ctx;

        TokenResolver stock = fixture.Resolver();
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(texList, 0x10, stock, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.word_count == 4 &&
                  translated.words[1] ==
                      reinterpret_cast<uintptr_t>(sourceImage),
              "G_SETIMG without replacement keeps the stock operand");

        TokenResolver hd = fixture.Resolver();
        hd.texture_replacement = &ReplacementCallback;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(texList, 0x10, hd, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.word_count == 4,
              "G_SETIMG with replacement still translates");
        if (ok && translated.word_count == 4) {
            Check(translated.words[0] == setTimgW0,
                  "replacement keeps format/size/width in w0");
            Check(translated.words[1] ==
                      reinterpret_cast<uintptr_t>(replacement),
                  "replacement substitutes the SDK OTR path operand");
            Check(replacement_ctx.calls == 1 &&
                      replacement_ctx.image == sourceImage &&
                      replacement_ctx.w0 == setTimgW0,
                  "replacement callback sees resolved image and w0");
        }

        replacement_ctx.result = nullptr;
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(texList, 0x10, hd, arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.words[1] ==
                        reinterpret_cast<uintptr_t>(sourceImage),
              "null replacement falls back to the stock operand");
        g_replacement_ctx = nullptr;
    }

    // --- 27. Wide texture rectangle (3-packet OTR_G_TEXRECT_WIDE) ----------
    {
        alignas(16) uint8_t wideList[64];
        std::memset(wideList, 0, sizeof(wideList));
        for (uint32_t tile = 0; tile < 8; ++tile) {
            const int32_t xh = 300 + (int32_t)tile;
            const int32_t yh = -20 - (int32_t)tile;
            const int32_t xl = -170 - (int32_t)tile;
            const int32_t yl = 9000 + (int32_t)tile;
            const uint32_t w0_0 = (0x37u << 24) | ((uint32_t)xh & 0xFFFFFFu);
            const uint32_t w1_0 = (uint32_t)yh & 0xFFFFFFu;
            const uint32_t w0_1 = (tile << 24) | ((uint32_t)xl & 0xFFFFFFu);
            const uint32_t w1_1 = (uint32_t)yl & 0xFFFFFFu;
            const uint32_t w0_2 = (0x1234u << 16) | 0xABCDu;
            const uint32_t w1_2 = (0xFEDCu << 16) | 0x0123u;
            WritePacket(wideList + 0, w0_0, w1_0);
            WritePacket(wideList + 8, w0_1, w1_1);
            WritePacket(wideList + 16, w0_2, w1_2);
            WritePacket(wideList + 24, Op(kGbiEndDl), 0);
            arena_used = 0;
            std::memset(&diag, 0, sizeof(diag));
            std::memset(&translated, 0, sizeof(translated));
            ok = TranslateList(wideList, 32, fixture.Resolver(), arena,
                               sizeof(arena) / sizeof(arena[0]), &arena_used,
                               &translated, Microcode::F3DEX, &diag);
            Check(ok, "wide texrect translates");
            if (ok) {
                Check(translated.word_count == 8,
                      "wide texrect keeps three commands plus ENDDL");
                Check(translated.words[0] == w0_0 && translated.words[1] == w1_0 &&
                          translated.words[2] == w0_1 && translated.words[3] == w1_1 &&
                          translated.words[4] == w0_2 && translated.words[5] == w1_2,
                      "wide texrect preserves signed coords, tile, UV and derivatives");
                Check(translated.words[6] == Op(kGbiEndDl) && translated.words[7] == 0,
                      "wide texrect ends at the next command boundary");
            }
        }
        Check(std::strcmp(Gbi1OpcodeName(0x37u, Microcode::F3DEX),
                          "G_TEXRECT_WIDE") == 0,
              "wide texrect opcode has a diagnostic name");

        // Truncated: only two of the three required packets are present.
        WritePacket(wideList + 0, (0x37u << 24), 0xFFFFFFu);
        WritePacket(wideList + 8, (3u << 24), 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(wideList, 16, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(!ok && diag.failed && diag.opcode == 0x37u &&
                  std::strstr(diag.message, "three packets") != nullptr,
              "truncated wide texrect fails closed");

        // Wide fill (2-packet OTR_G_FILLWIDERECT) preserves both packets.
        WritePacket(wideList + 0, (0x38u << 24) | 0xFFFFF2u, 0xFFFFFFECu);
        WritePacket(wideList + 8, 0x00000010u, 0x00000020u);
        WritePacket(wideList + 16, Op(kGbiEndDl), 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(wideList, 24, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.word_count == 6,
              "wide fill translates as two commands plus ENDDL");
        if (ok && translated.word_count == 6) {
            Check(translated.words[0] == ((0x38u << 24) | 0xFFFFF2u) &&
                      translated.words[1] == 0xFFFFFFECu &&
                      translated.words[2] == 0x00000010u &&
                      translated.words[3] == 0x00000020u &&
                      translated.words[4] == Op(kGbiEndDl),
                  "wide fill preserves both packets and boundary");
            (void)diag;
        }

        // Big-endian wide texrect: all three packets swap to host order once.
        WritePacketBigEndian(bankC + 0x300, 0x37123456u, 0x0000ABCDu);
        WritePacketBigEndian(bankC + 0x308, 0x040000EFu, 0x00000012u);
        WritePacketBigEndian(bankC + 0x310, 0x11223344u, 0x55667788u);
        WritePacketBigEndian(bankC + 0x318, Op(kGbiEndDl), 0);
        arena_used = 0;
        std::memset(&diag, 0, sizeof(diag));
        std::memset(&translated, 0, sizeof(translated));
        ok = TranslateList(bankC + 0x300, 0x20, fixture.Resolver(), arena,
                           sizeof(arena) / sizeof(arena[0]), &arena_used,
                           &translated, Microcode::F3DEX, &diag);
        Check(ok && translated.word_count == 8,
              "big-endian wide texrect translates");
        if (ok && translated.word_count == 8) {
            Check(translated.words[0] == 0x37123456u &&
                      translated.words[1] == 0x0000ABCDu &&
                      translated.words[2] == 0x040000EFu &&
                      translated.words[3] == 0x00000012u &&
                      translated.words[4] == 0x11223344u &&
                      translated.words[5] == 0x55667788u &&
                      translated.words[6] == Op(kGbiEndDl),
                  "big-endian wide texrect words swap once and keep boundaries");
        }
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;}
