/*
 * Producer-to-consumer regression for the native LookAt pointer path.
 *
 * Exercises:
 *   staged 2.0I gSPLookAtX/Y + production sssvnx_gbi_compat.h
 *   -> real gfx_token.c registry (sssvnx_gfx_token_from_ptr / resolve)
 *   -> production gfx_translate.cpp (ResolveToken + F3DGfx emission)
 * and checks the full-width host pointer survives, LOOKATX/Y resolve to
 * .l[0]/.l[1] (including a nonzero usedHilites index), the 16-byte Light
 * source stays valid and unchanged, two contexts stay distinguishable, and
 * legitimate low-address/token behavior is preserved. A controlled legacy
 * masked-pointer producer proves the same contract detects the historical
 * defect (without dereferencing the truncated result).
 */

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include "lookat_pointer_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
void sssvnx_gfx_token_init(void);
uint32_t sssvnx_gfx_token_from_ptr(const void* ptr);
uint32_t sssvnx_gfx_token_from_ptr_exact(const void* ptr);
void* sssvnx_gfx_resolve(uint32_t token);
void sssvnx_gfx_register_static(uint32_t vram, const void* host, size_t size);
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

constexpr uint32_t kGbiMovememOpcode = 0x03u;
constexpr uint32_t kLookAtXIndex = 0x84u;
constexpr uint32_t kLookAtYIndex = 0x82u;
constexpr uint32_t kLength = 16u;
constexpr uint32_t kLookAtXWord = (kGbiMovememOpcode << 24) |
                                  (kLookAtXIndex << 16) | kLength;
constexpr uint32_t kLookAtYWord = (kGbiMovememOpcode << 24) |
                                  (kLookAtYIndex << 16) | kLength;

/* Deterministic real host storage above 4 GiB. VirtualAlloc uses a high
   address hint on the Windows/MSVC host; the low16 = 0x2340 placement keeps
   the historical mask's low value nonzero and away from 0x1FFFFFF0 (+16 =
   0x20000000 dynamic-token boundary) so the legacy control is well-defined. */
struct HostBlock {
    static constexpr size_t kSize = 0x40000;
    static constexpr size_t kContextOffset = 0x12340;
    unsigned char* base = nullptr;

    bool Allocate(uintptr_t hint) {
#ifdef _WIN32
        for (int attempt = 0; attempt < 32 && base == nullptr; ++attempt) {
            uintptr_t candidate =
                hint + static_cast<uintptr_t>(attempt) * 0x100000ULL;
            void* p = VirtualAlloc(reinterpret_cast<void*>(candidate), kSize,
                                   MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p == nullptr) {
                continue;
            }
            if (reinterpret_cast<uintptr_t>(p) > 0xFFFFFFFFULL) {
                base = static_cast<unsigned char*>(p);
            } else {
                VirtualFree(p, 0, MEM_RELEASE);
            }
        }
#else
        void* p = std::aligned_alloc(16, kSize);
        if (p != nullptr && reinterpret_cast<uintptr_t>(p) > 0xFFFFFFFFULL) {
            base = static_cast<unsigned char*>(p);
        } else if (p != nullptr) {
            std::free(p);
        }
#endif
        return base != nullptr;
    }

    unsigned char* context() const { return base + kContextOffset; }

    ~HostBlock() {
#ifdef _WIN32
        if (base != nullptr) {
            VirtualFree(base, 0, MEM_RELEASE);
        }
#else
        if (base != nullptr) {
            std::free(base);
        }
#endif
    }
};

/* Real token registry resolver and production acceptance table. */
void* ResolveReal(void* /*user*/, uint32_t token) {
    return sssvnx_gfx_resolve(token);
}

int IsBigEndianReal(void* /*user*/, const void* target) {
    return sssvnx_gfx_is_big_endian(target);
}

int AcceptReal(void* /*user*/, uint32_t opcode, Microcode /*microcode*/) {
    return AcceptF3dexOpcode(static_cast<int8_t>(opcode));
}

struct Translation {
    bool ok = false;
    size_t arena_used = 0;
    Diagnostics diag{};
    TranslatedList list{};
};

alignas(16) uint64_t g_arena[4096];

Translation TranslatePackets(const SssvnxLookAtPacket* packets,
                             unsigned int count) {
    uint32_t source[16] = {};
    if (count == 0 || count > 6) {
        return Translation{};
    }
    for (unsigned int i = 0; i < count; ++i) {
        source[2 * i] = packets[i].w0;
        source[2 * i + 1] = packets[i].w1;
    }
    source[2 * count] = 0xB8000000u; /* G_ENDDL */
    source[2 * count + 1] = 0;
    const size_t bytes =
        (static_cast<size_t>(count) + 1) * sizeof(uint64_t);

    TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveReal;
    resolver.classify_ucode = nullptr;
    resolver.is_big_endian = &IsBigEndianReal;
    resolver.accept_opcode = &AcceptReal;

    Translation out;
    std::memset(&out.diag, 0, sizeof(out.diag));
    std::memset(&out.list, 0, sizeof(out.list));
    out.ok = TranslateList(source, bytes, resolver, g_arena,
                           sizeof(g_arena) / sizeof(g_arena[0]),
                           &out.arena_used, &out.list, Microcode::F3DEX,
                           &out.diag, false);
    return out;
}

/* Returns true only if the whole LookAt producer/consumer contract holds. */
bool ContractHolds(const SssvnxLookAtPacket* packets, unsigned int count,
                   const void* storage, unsigned int index) {
    const void* light0 = sssvnx_test_lookat_light(storage, index, 0);
    const void* light1 = sssvnx_test_lookat_light(storage, index, 1);
    if (packets == nullptr || count != 2 || light0 == nullptr ||
        light1 == nullptr) {
        return false;
    }
    if (packets[0].w0 != kLookAtXWord || packets[1].w0 != kLookAtYWord) {
        return false;
    }
    if (sssvnx_gfx_resolve(packets[0].w1) != light0 ||
        sssvnx_gfx_resolve(packets[1].w1) != light1) {
        return false;
    }
    unsigned char before0[16];
    unsigned char before1[16];
    sssvnx_test_lookat_bytes(storage, index, 0, before0);
    sssvnx_test_lookat_bytes(storage, index, 1, before1);

    const Translation translated = TranslatePackets(packets, count);
    if (!translated.ok || translated.list.word_count != 6) {
        return false;
    }
    if (translated.list.words[1] !=
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(light0)) ||
        translated.list.words[3] !=
            static_cast<uint64_t>(reinterpret_cast<uintptr_t>(light1))) {
        return false;
    }
    unsigned char after0[16];
    unsigned char after1[16];
    std::memcpy(after0, sssvnx_gfx_resolve(packets[0].w1), sizeof(after0));
    std::memcpy(after1, sssvnx_gfx_resolve(packets[1].w1), sizeof(after1));
    return std::memcmp(before0, after0, sizeof(before0)) == 0 &&
           std::memcmp(before1, after1, sizeof(before1)) == 0;
}

}  // namespace

int main() {
    Check(sssvnx_test_lookat_light_size() == 16,
          "staged Light element is 16 bytes (consumer copies 12 bytes)");
    Check(sssvnx_test_lookat_context_size() <=
              HostBlock::kSize - HostBlock::kContextOffset,
          "context storage fits inside each host allocation");

    /* Two independent real host allocations above 4 GiB, separated by
       >64 KiB so each gets its own dynamic token range like the game's
       alternating FrameContexts. */
    HostBlock block_a;
    HostBlock block_b;
    const bool allocated = block_a.Allocate(0x0000000200000000ULL) &&
                           block_b.Allocate(0x0000000300000000ULL);
    Check(allocated, "two deterministic >4 GiB host allocations succeed");
    if (!allocated) {
        std::printf("RESULT: %s checks=%d failures=%d\n", "FAIL", g_checks,
                    g_failures);
        return 1;
    }
    void* ctx_a = block_a.context();
    void* ctx_b = block_b.context();
    sssvnx_test_lookat_context_init(ctx_a, 0x11u);
    sssvnx_test_lookat_context_init(ctx_b, 0x5Au);

    const void* a0 = sssvnx_test_lookat_light(ctx_a, 0, 0);
    const void* a1 = sssvnx_test_lookat_light(ctx_a, 0, 1);
    const void* b0 = sssvnx_test_lookat_light(ctx_b, 0, 0);
    const void* b1 = sssvnx_test_lookat_light(ctx_b, 0, 1);
    const void* a3_0 = sssvnx_test_lookat_light(ctx_a, 3, 0);
    const void* a3_1 = sssvnx_test_lookat_light(ctx_a, 3, 1);

    Check(a0 != nullptr && a1 != nullptr && b0 != nullptr && b1 != nullptr &&
              a3_0 != nullptr && a3_1 != nullptr,
          "both LookAt contexts expose valid host light addresses");
    Check((static_cast<const unsigned char*>(a1) -
           static_cast<const unsigned char*>(a0)) == 16,
          "LookAt.l[1] is exactly 16 bytes after LookAt.l[0]");
    Check((static_cast<const unsigned char*>(a3_0) -
           static_cast<const unsigned char*>(a0)) == 3 * 32,
          "LookAt stride is 32 bytes for a nonzero usedHilites index");
    Check(reinterpret_cast<uintptr_t>(a0) % 8 == 0 &&
              reinterpret_cast<uintptr_t>(b0) % 8 == 0,
          "LookAt Light elements are at least 8-byte aligned");
    Check(reinterpret_cast<uintptr_t>(a0) > 0xFFFFFFFFULL &&
              reinterpret_cast<uintptr_t>(b0) > 0xFFFFFFFFULL,
          "real host LookAt pointers are full-width (>4 GiB)");
    Check(a0 != b0 && a1 != b1,
          "the two independent contexts have distinct light addresses");
    {
        const uintptr_t masked_x =
            reinterpret_cast<uintptr_t>(a0) & 0x1FFFFFFFULL;
        Check(masked_x != 0 && masked_x + 16 != 0x20000000ULL,
              "host placement gives a well-defined legacy masked operand");
    }

    sssvnx_gfx_token_init();

    /* Corrected staged producer: full-width host pointers. */
    SssvnxLookAtPacket a_packets[2] = {};
    const unsigned int a_count =
        sssvnx_test_emit_lookat(a_packets, ctx_a, 0, 0);
    Check(a_count == 2, "corrected producer emits LOOKATX and LOOKATY");
    Check(a_packets[0].w0 == kLookAtXWord &&
              a_packets[1].w0 == kLookAtYWord,
          "LOOKATX/Y retain G_MOVEMEM opcode 0x03, index 0x84/0x82, length 0x10");
    const uint32_t token_a0 = a_packets[0].w1;
    const uint32_t token_a1 = a_packets[1].w1;
    Check(token_a0 >= 0x20000000u && token_a0 < 0x30000000u,
          "LOOKATX w1 is a project dynamic token, not a truncated pointer");
    Check(token_a1 == token_a0 + 16u,
          "LOOKATY token carries the +16 byte interior Light offset");
    Check(sssvnx_test_tokenize_ptr(a0) == token_a0,
          "re-tokenizing the existing l[0] host pointer returns the same token");
    Check(sssvnx_test_tokenize_ptr(a1) == token_a1,
          "LOOKATY pointer maps to the same interior token on re-tokenize");
    Check(sssvnx_gfx_resolve(token_a0) == a0 &&
              sssvnx_gfx_resolve(token_a1) == a1,
          "token resolution yields the exact full-width l[0]/l[1] pointers");

    /* Translation emits full-width F3DGfx operands and preserves source
       bytes for the synchronous Fast3D consumer copy. */
    unsigned char before_a0[16];
    unsigned char before_a1[16];
    unsigned char after_a0[16];
    unsigned char after_a1[16];
    sssvnx_test_lookat_bytes(ctx_a, 0, 0, before_a0);
    sssvnx_test_lookat_bytes(ctx_a, 0, 1, before_a1);
    const Translation ta = TranslatePackets(a_packets, a_count);
    Check(ta.ok, "corrected LookAt list translates with the production resolver");
    if (!ta.ok) {
        std::printf("  translate diagnostic: %s offset=0x%X token=0x%08X\n",
                    ta.diag.message, (unsigned)ta.diag.source_offset,
                    (unsigned)ta.diag.token);
    } else {
        Check(ta.list.word_count == 6,
              "translated list has LOOKATX, LOOKATY and ENDDL packets");
        Check(ta.list.words[0] == static_cast<uint64_t>(kLookAtXWord) &&
                  ta.list.words[2] == static_cast<uint64_t>(kLookAtYWord),
              "translated w0 words preserve opcode/index/length");
        Check(ta.list.words[1] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a0)),
              "translated LOOKATX operand is the full-width l[0] host pointer");
        Check(ta.list.words[3] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a1)),
              "translated LOOKATY operand is the full-width l[1] host pointer");
    }
    void* resolved_a0 = sssvnx_gfx_resolve(token_a0);
    void* resolved_a1 = sssvnx_gfx_resolve(token_a1);
    bool unchanged = false;
    if (resolved_a0 == a0 && resolved_a1 == a1) {
        std::memcpy(after_a0, resolved_a0, sizeof(after_a0));
        std::memcpy(after_a1, resolved_a1, sizeof(after_a1));
        unchanged =
            std::memcmp(before_a0, after_a0, sizeof(before_a0)) == 0 &&
            std::memcmp(before_a1, after_a1, sizeof(before_a1)) == 0;
    }
    Check(resolved_a0 != nullptr && resolved_a1 != nullptr,
          "resolved LookAt source pointers remain accessible");
    Check(unchanged,
          "resolved source memory stays valid with all 16 bytes unchanged");
    Check(ContractHolds(a_packets, a_count, ctx_a, 0),
          "corrected LookAt path satisfies the producer-to-consumer contract");

    /* Nonzero usedHilites index: exercises LookAt stride and l[1] offset. */
    SssvnxLookAtPacket a3_packets[2] = {};
    const unsigned int a3_count =
        sssvnx_test_emit_lookat(a3_packets, ctx_a, 3, 0);
    Check(a3_count == 2 && a3_packets[0].w0 == kLookAtXWord &&
              a3_packets[1].w0 == kLookAtYWord,
          "nonzero index emits the same LOOKATX/Y encoding");
    Check(sssvnx_gfx_resolve(a3_packets[0].w1) == a3_0 &&
              sssvnx_gfx_resolve(a3_packets[1].w1) == a3_1 &&
              a3_packets[1].w1 == a3_packets[0].w1 + 16u,
          "nonzero index resolves to lookAts[3].l[0]/l[1] with +16 token");
    const Translation ta3 = TranslatePackets(a3_packets, a3_count);
    Check(ta3.ok && ta3.list.word_count == 6 &&
              ta3.list.words[1] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a3_0)) &&
              ta3.list.words[3] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a3_1)),
          "nonzero index translates to its own full-width Light pointers");
    Check(ContractHolds(a3_packets, a3_count, ctx_a, 3),
          "nonzero index satisfies the producer-to-consumer contract");

    /* Second independent context: distinguishable tokens and operands. */
    SssvnxLookAtPacket b_packets[2] = {};
    const unsigned int b_count =
        sssvnx_test_emit_lookat(b_packets, ctx_b, 0, 0);
    Check(b_count == 2 && b_packets[0].w0 == kLookAtXWord &&
              b_packets[1].w0 == kLookAtYWord,
          "second context emits the same LOOKATX/Y encoding");
    Check(b_packets[0].w1 != a_packets[0].w1 &&
              sssvnx_gfx_resolve(b_packets[0].w1) == b0 &&
              sssvnx_gfx_resolve(b_packets[1].w1) == b1,
          "second FrameContext tokens resolve to its own l[0]/l[1]");
    const Translation tb = TranslatePackets(b_packets, b_count);
    Check(tb.ok && tb.list.word_count == 6 &&
              tb.list.words[1] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(b0)) &&
              tb.list.words[3] ==
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(b1)),
          "second context translates to its own full-width Light pointers");
    Check(ContractHolds(b_packets, b_count, ctx_b, 0),
          "second context satisfies the producer-to-consumer contract");
    Check(sssvnx_gfx_resolve(a_packets[0].w1) == a0 &&
              sssvnx_gfx_resolve(a_packets[1].w1) == a1,
          "registering other contexts leaves the first context intact");

    /* Existing project tokens are not retokenized; legitimate low host
       pointers remain accepted (representation-only round trip, no deref). */
    Check(sssvnx_test_tokenize_ptr(
              reinterpret_cast<const void*>(static_cast<uintptr_t>(token_a0))) ==
              token_a0,
          "an existing dynamic token is passed through unchanged");
    {
        alignas(16) uint8_t staticBlock[0x100];
        sssvnx_gfx_register_static(0x80400000u, staticBlock,
                                   sizeof(staticBlock));
        Check(sssvnx_test_tokenize_ptr(
                  reinterpret_cast<const void*>(
                      static_cast<uintptr_t>(0x80400010u))) ==
                  0x80400010u,
              "a registered absolute N64 KSEG token is passed through unchanged");
        Check(sssvnx_gfx_resolve(0x80400010u) == staticBlock + 0x10,
              "registered static KSEG token resolves to its host range");
    }
    {
        /* Regression: a host pointer below 4 GiB with the high bit set must
           be interned dynamically, not mistaken for an N64 KSEG address. */
        const void* high = reinterpret_cast<const void*>(
            static_cast<uintptr_t>(0xCE37A9B0u));
        const uint32_t high_token = sssvnx_gfx_token_from_ptr(high);
        Check(high_token >= 0x20000000u && high_token < 0x30000000u,
              "a high-bit low host pointer is interned as a dynamic token");
        Check(sssvnx_gfx_resolve(high_token) == high,
              "a high-bit low host pointer token round-trips exactly");
    }
    {
        const void* low = reinterpret_cast<const void*>(
            static_cast<uintptr_t>(0x1ABCDE00u));
        const uint32_t low_token = sssvnx_gfx_token_from_ptr(low);
        Check(low_token >= 0x20000000u && low_token < 0x30000000u,
              "a legitimate low host pointer is interned, not rejected");
        Check(sssvnx_gfx_resolve(low_token) == low,
              "a legitimate low token round-trips to its exact value");
        SssvnxLookAtPacket low_packets[2] = {
            {kLookAtXWord, low_token},
            {kLookAtYWord, low_token + 16u},
        };
        const Translation low_translated = TranslatePackets(low_packets, 2);
        Check(low_translated.ok && low_translated.list.word_count == 6 &&
                  low_translated.list.words[1] ==
                      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(low)) &&
                  low_translated.list.words[3] ==
                      static_cast<uint64_t>(
                          reinterpret_cast<uintptr_t>(low) + 16u),
              "legitimate low-address tokens translate to exact low pointers");
    }
    Check(sssvnx_gfx_token_from_ptr_exact(a0) == token_a0,
          "exact interning reuses the existing dynamic range");

    /* Controlled historical masked-pointer producer: same macros, same
       translator, but must be detected as truncated (never dereferenced). */
    SssvnxLookAtPacket legacy[2] = {};
    const unsigned int legacy_count =
        sssvnx_test_emit_lookat(legacy, ctx_a, 0, 1);
    Check(legacy_count == 2 && legacy[0].w0 == kLookAtXWord &&
              legacy[1].w0 == kLookAtYWord,
          "legacy masked producer keeps the command encoding");
    void* legacy_x = sssvnx_gfx_resolve(legacy[0].w1);
    void* legacy_y = sssvnx_gfx_resolve(legacy[1].w1);
    Check(legacy_x != nullptr && legacy_y != nullptr &&
              legacy_x != a0 && legacy_y != a1,
          "regression detects historical mask: operands are not live Lights");
    const uintptr_t legacy_x_value = reinterpret_cast<uintptr_t>(legacy_x);
    const uintptr_t legacy_y_value = reinterpret_cast<uintptr_t>(legacy_y);
    Check(legacy_x_value <= 0x1FFFFFFFULL &&
              legacy_y_value <= 0x1FFFFFFFULL &&
              legacy_y_value == legacy_x_value + 16u,
          "historical 0x1FFFFFFF mask truncates host pointers to low addresses");
    const Translation tl = TranslatePackets(legacy, legacy_count);
    Check(tl.ok && tl.list.word_count == 6 &&
              tl.list.words[0] == static_cast<uint64_t>(kLookAtXWord) &&
              tl.list.words[2] == static_cast<uint64_t>(kLookAtYWord) &&
              tl.list.words[1] == static_cast<uint64_t>(legacy_x_value) &&
              tl.list.words[3] == static_cast<uint64_t>(legacy_y_value) &&
              tl.list.words[1] !=
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a0)) &&
              tl.list.words[3] !=
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a1)) &&
              tl.list.words[1] <= 0x1FFFFFFFULL &&
              tl.list.words[3] <= 0x1FFFFFFFULL,
          "translator exposes legacy truncated LOOKATX/Y operands, proving detection");
    Check(!ContractHolds(legacy, legacy_count, ctx_a, 0),
          "the LookAt contract fails for the historical masked producer");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
