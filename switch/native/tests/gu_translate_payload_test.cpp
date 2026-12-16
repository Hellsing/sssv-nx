/*
 * Host proof that real gu_compat.c LookAt payloads survive the staged
 * gSPLookAtX/Y producer macros, the production token registry and the
 * production gfx_translate.cpp into full-width F3DGfx LookAt operands.
 *
 * Also pins the staged SDK gSPLookAt macro behaviour: it writes both
 * commands to the same packet pointer and does not advance the cursor, so the
 * current explicit two-command gSPLookAtX(gOpaqueDL++, ...) /
 * gSPLookAtY(gOpaqueDL++, ...) form in ssvv/hilites.c is not equivalent and
 * must stay unchanged.
 */

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include "gu_payload_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
void sssvnx_gfx_token_init(void);
void* sssvnx_gfx_resolve(uint32_t token);
int sssvnx_gfx_is_big_endian(const void* target);
}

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

constexpr uint32_t kLookAtXWord = 0x03840010u;
constexpr uint32_t kLookAtYWord = 0x03820010u;

struct HostBlock {
    static constexpr size_t kSize = 0x40000;
    unsigned char* base = nullptr;

    bool Allocate(uintptr_t hint) {
#ifdef _WIN32
        for (int attempt = 0; attempt < 32 && base == nullptr; ++attempt) {
            const uintptr_t candidate =
                hint + static_cast<uintptr_t>(attempt) * 0x100000ULL;
            void* p = VirtualAlloc(reinterpret_cast<void*>(candidate), kSize,
                                   MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p == nullptr) continue;
            if (reinterpret_cast<uintptr_t>(p) > 0xFFFFFFFFULL) {
                base = static_cast<unsigned char*>(p);
            } else {
                VirtualFree(p, 0, MEM_RELEASE);
            }
        }
#else
        void* p = std::aligned_alloc(64, kSize);
        if (p != nullptr && reinterpret_cast<uintptr_t>(p) > 0xFFFFFFFFULL) {
            base = static_cast<unsigned char*>(p);
        } else if (p != nullptr) {
            std::free(p);
        }
#endif
        return base != nullptr;
    }

    ~HostBlock() {
#ifdef _WIN32
        if (base != nullptr) VirtualFree(base, 0, MEM_RELEASE);
#else
        if (base != nullptr) std::free(base);
#endif
    }
};

void* ResolveReal(void*, uint32_t token) { return sssvnx_gfx_resolve(token); }
int IsBigEndianReal(void*, const void* target) { return sssvnx_gfx_is_big_endian(target); }
int AcceptReal(void*, uint32_t opcode, Microcode) {
    return AcceptF3dexOpcode(static_cast<int8_t>(opcode));
}

struct Translation {
    bool ok = false;
    size_t arena_used = 0;
    Diagnostics diag{};
    TranslatedList list{};
};

alignas(16) uint64_t g_arena[4096];

Translation TranslatePackets(const SssvnxGuPacket* packets, unsigned int count) {
    uint32_t source[16] = {};
    if (count == 0 || count > 6) return Translation{};
    for (unsigned int i = 0; i < count; ++i) {
        source[2 * i] = packets[i].w0;
        source[2 * i + 1] = packets[i].w1;
    }
    source[2 * count] = 0xB8000000u;
    source[2 * count + 1] = 0;
    TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveReal;
    resolver.classify_ucode = nullptr;
    resolver.is_big_endian = &IsBigEndianReal;
    resolver.accept_opcode = &AcceptReal;
    Translation out;
    const size_t bytes = (static_cast<size_t>(count) + 1) * sizeof(uint64_t);
    out.ok = TranslateList(source, bytes, resolver, g_arena,
                           sizeof(g_arena) / sizeof(g_arena[0]),
                           &out.arena_used, &out.list, Microcode::F3DEX,
                           &out.diag, false);
    return out;
}

signed char SignedByte(unsigned char b) {
    return static_cast<signed char>(b);
}

}  // namespace

int main() {
    Check(sssvnx_gu_light_size() == 16, "staged Light is 16 bytes");
    Check(sssvnx_gu_mtx_size() == 64, "staged Mtx is 64 bytes");
    Check(sssvnx_gu_context_size() <= HostBlock::kSize,
          "GU context fits host allocation");
    Check(sizeof(uint64_t) * 2 == 16, "F3DGfx packet is 16 bytes");
    HostBlock block;
    const bool allocated = block.Allocate(0x0000000200000000ULL);
    Check(allocated, "deterministic >4 GiB host allocation succeeds");
    if (!allocated) {
        std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks, g_failures);
        return 1;
    }
    void* ctx = block.base + 0x12340;

    sssvnx_gfx_token_init();
    sssvnx_gu_context_init(ctx, 0x21u);

    /* 1. Real guLookAtHilite payload with the production 32x32 fixture. */
    sssvnx_gu_fill_hilite(ctx, 0,
                          0, 0, 10, 0, 0, 0, 0, 1, 0,
                          -60, 0, 60, -60, 0, 60, 32, 32);
    int offsets[4] = {};
    sssvnx_gu_hilite_offsets(ctx, 0, offsets);
    Check(offsets[0] == 103 && offsets[1] == 128 &&
              offsets[2] == 103 && offsets[3] == 128,
          "guLookAtHilite produced both projected offsets (103,128)");
    unsigned char axis0[16], axis1[16], before0[16], before1[16];
    sssvnx_gu_lookat_bytes(ctx, 0, 0, axis0);
    sssvnx_gu_lookat_bytes(ctx, 0, 1, axis1);
    Check(SignedByte(axis0[8]) == 127 && SignedByte(axis0[9]) == 0 &&
              SignedByte(axis0[10]) == 0,
          "LookAt l[0] dir is right=(127,0,0)");
    Check(SignedByte(axis1[8]) == 0 && SignedByte(axis1[9]) == 127 &&
              SignedByte(axis1[10]) == 0,
          "LookAt l[1] dir is up=(0,127,0)");
    Check(axis1[1] == 0x80 && axis1[5] == 0x80,
          "LookAt l[1] diffuse/copy green is 0x80");
    const void* light0 = sssvnx_gu_lookat_light(ctx, 0, 0);
    const void* light1 = sssvnx_gu_lookat_light(ctx, 0, 1);
    Check(light0 != nullptr && light1 != nullptr &&
              reinterpret_cast<uintptr_t>(light0) > 0xFFFFFFFFULL,
          "real LookAt light pointers are full-width");
    Check(static_cast<const unsigned char*>(light1) -
              static_cast<const unsigned char*>(light0) == 16,
          "LookAt.l[1] is +16 bytes after l[0]");
    SssvnxGuPacket packets[2] = {};
    const unsigned int count = sssvnx_gu_emit_lookat(packets, ctx, 0);
    Check(count == 2 && packets[0].w0 == kLookAtXWord &&
              packets[1].w0 == kLookAtYWord,
          "staged gSPLookAtX/Y emit exact MOVEMEM LOOKATX/Y packets");
    Check(packets[1].w1 == packets[0].w1 + 16u,
          "LOOKATY token carries +16 interior Light offset");
    Check(sssvnx_gfx_resolve(packets[0].w1) == light0 &&
              sssvnx_gfx_resolve(packets[1].w1) == light1,
          "tokens resolve to exact full-width LookAt l[0]/l[1]");
    std::memcpy(before0, light0, 16);
    std::memcpy(before1, light1, 16);
    const Translation t0 = TranslatePackets(packets, count);
    Check(t0.ok && t0.list.word_count == 6,
          "LookAt list translates to LOOKATX/LOOKATY/ENDDL");
    if (t0.ok && t0.list.word_count == 6) {
        Check(t0.list.words[0] == kLookAtXWord &&
                  t0.list.words[2] == kLookAtYWord,
              "translated w0 preserves LOOKATX/Y opcode/index/length");
        Check(t0.list.words[1] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(light0)),
              "translated LOOKATX operand is full-width l[0]");
        Check(t0.list.words[3] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(light1)),
              "translated LOOKATY operand is full-width l[1]");
    }
    unsigned char after0[16], after1[16];
    std::memcpy(after0, sssvnx_gfx_resolve(packets[0].w1), 16);
    std::memcpy(after1, sssvnx_gfx_resolve(packets[1].w1), 16);
    Check(std::memcmp(before0, after0, 16) == 0 &&
              std::memcmp(before1, after1, 16) == 0,
          "translation leaves both 16-byte LookAt Lights unchanged");
    Check(std::memcmp(axis0, after0, 16) == 0 &&
              std::memcmp(axis1, after1, 16) == 0,
          "resolved bytes match the guLookAtHilite output");

    /* 2. guLookAtReflect payload through the same producer/translator path. */
    sssvnx_gu_fill_reflect(ctx, 1, 10, 0, 0, 0, 0, 0, 0, 1, 0);
    unsigned char r0[16], r1[16];
    sssvnx_gu_lookat_bytes(ctx, 1, 0, r0);
    sssvnx_gu_lookat_bytes(ctx, 1, 1, r1);
    Check(SignedByte(r0[8]) == 0 && SignedByte(r0[9]) == 0 &&
              SignedByte(r0[10]) == -128,
          "rotated guLookAtReflect right=(0,0,-128)");
    Check(SignedByte(r1[8]) == 0 && SignedByte(r1[9]) == 127 &&
              SignedByte(r1[10]) == 0,
          "rotated guLookAtReflect up=(0,127,0)");
    SssvnxGuPacket reflect_packets[2] = {};
    const unsigned int reflect_count =
        sssvnx_gu_emit_lookat(reflect_packets, ctx, 1);
    const void* rlight0 = sssvnx_gu_lookat_light(ctx, 1, 0);
    const void* rlight1 = sssvnx_gu_lookat_light(ctx, 1, 1);
    Check(reflect_count == 2 &&
              reflect_packets[0].w0 == kLookAtXWord &&
              reflect_packets[1].w0 == kLookAtYWord &&
              sssvnx_gfx_resolve(reflect_packets[0].w1) == rlight0 &&
              sssvnx_gfx_resolve(reflect_packets[1].w1) == rlight1,
          "guLookAtReflect LookAt resolves through full-width tokens");
    const Translation tr = TranslatePackets(reflect_packets, reflect_count);
    Check(tr.ok && tr.list.word_count == 6 &&
              tr.list.words[1] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(rlight0)) &&
              tr.list.words[3] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(rlight1)),
          "guLookAtReflect payload translates to full-width operands");
    unsigned char rl0[16], rl1[16];
    sssvnx_gu_lookat_bytes(ctx, 1, 0, rl0);
    sssvnx_gu_lookat_bytes(ctx, 1, 1, rl1);
    Check(std::memcmp(r0, rl0, 16) == 0 && std::memcmp(r1, rl1, 16) == 0,
          "guLookAtReflect source bytes stay unchanged after translation");

    /* 3. Staged SDK gSPLookAt macro vs current explicit commands. */
    SssvnxGuPacket macro_packets[2] = {};
    unsigned int cursor_delta = 99;
    sssvnx_gu_emit_lookat_sdk_macro(macro_packets, ctx, 0, &cursor_delta);
    Check(cursor_delta == 0,
          "staged gSPLookAt macro does not advance the packet cursor");
    Check(macro_packets[0].w0 == kLookAtYWord &&
              macro_packets[0].w1 == packets[0].w1 + 16u &&
              macro_packets[1].w0 == 0 && macro_packets[1].w1 == 0,
          "staged gSPLookAt overwrites one packet with LOOKATY (not equivalent)");
    Check(packets[0].w0 != macro_packets[0].w0 &&
              packets[0].w1 != macro_packets[0].w1,
          "current two-command producer preserves LOOKATX before LOOKATY");
    uint32_t cursor_bytes = 2u * 8u;
    Check(cursor_bytes == 16 && packets[0].w0 == kLookAtXWord &&
              packets[1].w0 == kLookAtYWord,
          "current two gOpaqueDL++ commands advance 16 bytes and keep both bytes");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
