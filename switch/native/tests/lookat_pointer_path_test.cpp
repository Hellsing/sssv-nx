/*
 * Producer-to-consumer regression for the native LookAt pointer path.
 *
 * Exercises:
 *   staged 2.0I gSPLookAtX/Y + production sssvnx_gbi_compat.h
 *   -> real gfx_token.c registry (sssvnx_gfx_token_from_ptr / resolve)
 *   -> production gfx_translate.cpp (ResolveToken + F3DGfx emission)
 * and checks the full-width host pointer survives, LOOKATX/Y resolve to
 * .l[0]/.l[1], the 16-byte Light source stays valid and unchanged, two
 * contexts stay distinguishable, and legitimate low-address/token behavior is
 * preserved. A controlled legacy masked-pointer producer proves the same
 * contract detects the historical defect (without dereferencing it).
 */

#include "lookat_pointer_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" {
void sssvnx_gfx_token_init(void);
uint32_t sssvnx_gfx_token_from_ptr(const void* ptr);
uint32_t sssvnx_gfx_token_from_ptr_exact(const void* ptr);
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

constexpr uint32_t kGbiMovememOpcode = 0x03u;
constexpr uint32_t kLookAtXIndex = 0x84u;
constexpr uint32_t kLookAtYIndex = 0x82u;
constexpr uint32_t kLength = 16u;
constexpr uint32_t kLookAtXWord = (kGbiMovememOpcode << 24) |
                                  (kLookAtXIndex << 16) | kLength;
constexpr uint32_t kLookAtYWord = (kGbiMovememOpcode << 24) |
                                  (kLookAtYIndex << 16) | kLength;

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
    uint32_t source[16];
    if (count == 0 || count > 6) {
        return Translation{};
    }
    for (unsigned int i = 0; i < count; ++i) {
        source[2 * i] = packets[i].w0;
        source[2 * i + 1] = packets[i].w1;
    }
    source[2 * count] = 0xB8000000u; /* G_ENDDL */
    source[2 * count + 1] = 0;
    const size_t bytes = static_cast<size_t>(2 * count + 1) * 8;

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
    if (reinterpret_cast<uintptr_t>(light0) <= 0xFFFFFFFFULL ||
        reinterpret_cast<uintptr_t>(light1) <= 0xFFFFFFFFULL) {
        return false;
    }
    if (sssvnx_gfx_resolve(packets[0].w1) != light0 ||
        sssvnx_gfx_resolve(packets[1].w1) != light1) {
        return false;
    }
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
    unsigned char from_light0[16];
    unsigned char from_light1[16];
    std::memcpy(from_light0, light0, sizeof(from_light0));
    std::memcpy(from_light1, light1, sizeof(from_light1));
    unsigned char expected0[16];
    unsigned char expected1[16];
    sssvnx_test_lookat_bytes(storage, index, 0, expected0);
    sssvnx_test_lookat_bytes(storage, index, 1, expected1);
    return std::memcmp(from_light0, expected0, 12) == 0 &&
           std::memcmp(from_light1, expected1, 12) == 0;
}

}  // namespace

int main() {
    Check(sssvnx_test_lookat_light_size() == 16,
          "staged Light element is 16 bytes (consumer copies 12 bytes)");

    /* Two independent real host allocations, separated by >64 KiB so each
       gets its own dynamic token range like the game's alternating contexts. */
    std::vector<unsigned char> storage_a(0x40000);
    std::vector<unsigned char> storage_b(0x40000);
    void* ctx_a = storage_a.data();
    void* ctx_b = storage_b.data();
    sssvnx_test_lookat_context_init(ctx_a, 0x11u);
    sssvnx_test_lookat_context_init(ctx_b, 0x5Au);

    const void* a0 = sssvnx_test_lookat_light(ctx_a, 0, 0);
    const void* a1 = sssvnx_test_lookat_light(ctx_a, 0, 1);
    const void* b0 = sssvnx_test_lookat_light(ctx_b, 0, 0);
    const void* b1 = sssvnx_test_lookat_light(ctx_b, 0, 1);

    Check(a0 != nullptr && a1 != nullptr && b0 != nullptr && b1 != nullptr,
          "both LookAt contexts expose valid host light addresses");
    Check((static_cast<const unsigned char*>(a1) -
           static_cast<const unsigned char*>(a0)) == 16,
          "LookAt.l[1] is exactly 16 bytes after LookAt.l[0]");
    Check(reinterpret_cast<uintptr_t>(a0) % 8 == 0 &&
              reinterpret_cast<uintptr_t>(b0) % 8 == 0,
          "LookAt Light elements are at least 8-byte aligned");
    Check(reinterpret_cast<uintptr_t>(a0) > 0xFFFFFFFFULL &&
              reinterpret_cast<uintptr_t>(b0) > 0xFFFFFFFFULL,
          "real host LookAt pointers are full-width (>4 GiB)");
    Check(a0 != b0 && a1 != b1,
          "the two independent contexts have distinct light addresses");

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
    Check(sssvnx_test_tokenize_ptr(a0) == token_a0 &&
              sssvnx_test_tokenize_ptr(a0) == token_a0,
          "re-tokenizing an existing host pointer returns the same token");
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
    std::memcpy(after_a0, sssvnx_gfx_resolve(token_a0), sizeof(after_a0));
    std::memcpy(after_a1, sssvnx_gfx_resolve(token_a1), sizeof(after_a1));
    sssvnx_test_lookat_bytes(ctx_a, 0, 0, before_a0);
    sssvnx_test_lookat_bytes(ctx_a, 0, 1, before_a1);
    Check(std::memcmp(before_a0, after_a0, 12) == 0 &&
              std::memcmp(before_a1, after_a1, 12) == 0,
          "resolved source memory stays valid and its first 12 bytes unchanged");
    Check(ContractHolds(a_packets, a_count, ctx_a, 0),
          "corrected LookAt path satisfies the producer-to-consumer contract");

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
          "registering the second context leaves the first context intact");

    /* Existing project tokens are not retokenized; legitimate low host
       pointers remain accepted (representation-only round trip, no deref). */
    Check(sssvnx_test_tokenize_ptr(
              reinterpret_cast<const void*>(static_cast<uintptr_t>(token_a0))) ==
              token_a0,
          "an existing dynamic token is passed through unchanged");
    Check(sssvnx_test_tokenize_ptr(
              reinterpret_cast<const void*>(static_cast<uintptr_t>(0x80400000u))) ==
              0x80400000u,
          "an original absolute N64 KSEG token is passed through unchanged");
    {
        const void* low = reinterpret_cast<const void*>(
            static_cast<uintptr_t>(0x1ABCDE00u));
        const uint32_t low_token = sssvnx_gfx_token_from_ptr(low);
        Check(low_token >= 0x20000000u && low_token < 0x30000000u,
              "a legitimate low host pointer is interned, not rejected");
        Check(sssvnx_gfx_resolve(low_token) == low,
              "a legitimate low token round-trips to its exact value");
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
    Check(sssvnx_gfx_resolve(legacy[0].w1) != a0 &&
              sssvnx_gfx_resolve(legacy[1].w1) != a1,
          "regression detects historical mask: operands are not live Lights");
    Check(reinterpret_cast<uintptr_t>(sssvnx_gfx_resolve(legacy[0].w1)) <=
                  0x1FFFFFFFULL &&
              reinterpret_cast<uintptr_t>(sssvnx_gfx_resolve(legacy[1].w1)) <=
                  0x1FFFFFFFULL,
          "historical 0x1FFFFFFF mask truncates host pointers to low addresses");
    const Translation tl = TranslatePackets(legacy, legacy_count);
    Check(tl.ok && tl.list.word_count == 6 &&
              tl.list.words[1] !=
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(a0)) &&
              tl.list.words[1] <= 0x1FFFFFFFULL,
          "translator exposes the legacy truncated operand, proving detection");
    Check(!ContractHolds(legacy, legacy_count, ctx_a, 0),
          "the LookAt contract fails for the historical masked producer");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
