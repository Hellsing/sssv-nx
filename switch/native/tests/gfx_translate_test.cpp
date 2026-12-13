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

    static void* Resolve(void* user, uint32_t token) {
        auto* self = static_cast<Fixture*>(user);
        auto it = self->tokens.find(token);
        return it == self->tokens.end() ? nullptr : it->second;
    }

    static bool IsS2D(void* user, const void* text) {
        auto* self = static_cast<Fixture*>(user);
        return self->s2dex_text != nullptr && self->s2dex_text == text;
    }

    TokenResolver Resolver() {
        return TokenResolver{this, &Fixture::Resolve, &Fixture::IsS2D};
    }
};

void WritePacket(uint8_t* at, uint32_t w0, uint32_t w1) {
    std::memcpy(at, &w0, 4);
    std::memcpy(at + 4, &w1, 4);
}

uint32_t MoveWordSegment(uint32_t segment) {
    /* GBI1 gImmp21: offset = segment * 4 in bits 8..23, index 0x06 in 0..7. */
    return (0xBCu << 24) | ((segment * 4) << 8) | 0x06u;
}

uint32_t Op(uint32_t opcode) {
    return opcode << 24;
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
    WritePacket(list + 0x08, Op(kGbiVtx), 0x01000010u);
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
    WritePacket(bankB + 0x08, Op(kGbiVtx), 0x01000010u);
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
    WritePacket(bankA + 0x48, Op(kGbiVtx), 0x01000010u);
    WritePacket(bankA + 0x50, MoveWordSegment(1), tokenB);
    WritePacket(bankA + 0x58, Op(kGbiVtx), 0x01000010u);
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
    WritePacket(bankA + 0x80, Op(kGbiVtx), absoluteVram);
    WritePacket(bankA + 0x88, Op(kGbiVtx), absoluteVram2);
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
    WritePacket(bankA + 0xC0, Op(kGbiVtx), fullWidthToken);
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
    WritePacket(bankA + 0xD0, Op(kGbiVtx), 0x02000010u);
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

    // --- 9. S2DEX switch and S2D address operand ----------------------------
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
    Check(ok, "S2DEX switch list translates");
    if (ok) {
        Check(translated.final_microcode == Microcode::S2DEX, "final microcode is S2DEX");
        Check(translated.microcode_changed, "microcode change is reported");
        Check(translated.word_count == 6, "ucode load packets are consumed");
        Check(translated.words[3] == reinterpret_cast<uintptr_t>(bankB + 0x10),
              "S2DEX BG operand resolves through segment 1");
    }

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
    WritePacket(bankA + 0x190, Op(kGbiVtx), 0x01000010u);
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

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;}
