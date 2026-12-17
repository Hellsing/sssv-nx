/*
 * Producer-to-consumer regression for the dynamic billboard texture pointer.
 *
 * Exercises the exact staged overlay2_6AE5A0.c G_SETIMG statement through:
 *   staged 2.0I gDPSetTextureImage + production sssvnx_gbi_compat.h
 *   -> real gfx_token.c registry (sssvnx_gfx_token_from_ptr / resolve)
 *   -> production gfx_translate.cpp (ResolveToken + F3DGfx emission)
 *
 * A controlled legacy-bias producer (+ 0x80000000 on the LP64 host pointer)
 * proves the contract detects the Session 45 defect without dereferencing the
 * bogus pointer. The real image lives in a host allocation above 4 GiB so
 * full-width pointer preservation is exercised.
 */

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include "billboard_pointer_producer.h"

#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
void sssvnx_gfx_token_init(void);
uint32_t sssvnx_gfx_token_from_ptr(const void* ptr);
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

constexpr uint32_t kSetTimgWord = 0xFD88001Fu; /* I / 8b / width 32 */
constexpr uint32_t kLegacyKsegBias = 0x80000000u;
constexpr uintptr_t kTextureOffset = 0x1000u;
constexpr uintptr_t kImageSize = 0x2000u;

/* Deterministic host allocation above 4 GiB (mirrors the lookat fixture). */
struct HostBlock {
    static constexpr size_t kSize = 0x40000;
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
        void* p = std::aligned_alloc(4096, kSize);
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
    const void* source = nullptr;
};

alignas(16) uint64_t g_arena[256];
/* Translation provenance keeps a pointer to the source list; keep the source
   storage static for the lifetime of the returned Translation. */
alignas(16) uint32_t g_source_list[4];

Translation TranslateSetTimg(const SssvnxBillboardPacket& packet) {
    g_source_list[0] = packet.w0;
    g_source_list[1] = packet.w1;
    g_source_list[2] = 0xB8000000u; /* G_ENDDL */
    g_source_list[3] = 0;

    TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveReal;
    resolver.classify_ucode = nullptr;
    resolver.is_big_endian = &IsBigEndianReal;
    resolver.accept_opcode = &AcceptReal;

    Translation out;
    std::memset(&out.diag, 0, sizeof(out.diag));
    std::memset(&out.list, 0, sizeof(out.list));
    out.source = g_source_list;
    out.ok = TranslateList(g_source_list, sizeof(g_source_list), resolver,
                           g_arena, sizeof(g_arena) / sizeof(g_arena[0]),
                           &out.arena_used, &out.list, Microcode::F3DEX,
                           &out.diag, false);
    return out;
}

/* Numerical guard contract of the pinned SDK gfx_check_image_signature:
   odd, null/<0x10000, and >48-bit values are filtered; every plausible
   36-bit value (including the Session 45 bogus pointer) passes. */
bool PassesSdkNumericalSignatureGuard(uintptr_t value) {
    if ((value & 1u) == 1u) {
        return false;
    }
    if (value == 0 || value < 0x10000u) {
        return false;
    }
    if (value > 0x0000FFFFFFFFFFFFull) {
        return false;
    }
    return true;
}

}  // namespace

int main() {
    HostBlock block;
    Check(block.Allocate(0x0000000500000000ULL),
          "deterministic >4 GiB host image allocation succeeds");
    if (block.base == nullptr) {
        std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks,
                    g_failures);
        return 1;
    }
    unsigned char* const image = block.base;
    for (uintptr_t i = 0; i < kImageSize; ++i) {
        image[i] = static_cast<unsigned char>((i * 37u + 11u) & 0xFFu);
    }
    const uintptr_t image_addr = reinterpret_cast<uintptr_t>(image);
    const uintptr_t expected_addr = image_addr + kTextureOffset;
    Check(image_addr > 0xFFFFFFFFULL,
          "real host image address is full-width (>4 GiB)");
    Check(kTextureOffset < kImageSize &&
              expected_addr == image_addr + 0x1000u,
          "staged category-48 offset 0x1000 stays inside the 8 KiB image");

    sssvnx_test_billboard_init(image);
    sssvnx_gfx_token_init();

    SssvnxBillboardPacket packet[1] = {};
    const unsigned int count = sssvnx_test_billboard_emit(packet);
    Check(count == 1, "staged billboard statement emits one G_SETIMG packet");
    Check(packet[0].w0 == kSetTimgWord,
          "G_SETIMG w0 encodes I / 8b / width 32 (0xFD88001F)");
    Check(packet[0].w1 >= 0x20000000u && packet[0].w1 < 0x30000000u,
          "w1 is a project dynamic token, not a truncated pointer");

    void* const resolved = sssvnx_gfx_resolve(packet[0].w1);
    const uintptr_t resolved_addr =
        reinterpret_cast<uintptr_t>(resolved);
    Check(resolved == reinterpret_cast<void*>(expected_addr),
          "token resolves to the exact in-object host pointer (no KSEG bias)");
    if (resolved_addr != expected_addr) {
        std::printf("  expected=0x%llX resolved=0x%llX delta=0x%llX\n",
                    static_cast<unsigned long long>(expected_addr),
                    static_cast<unsigned long long>(resolved_addr),
                    static_cast<unsigned long long>(resolved_addr - expected_addr));
    }
    const bool legacy_bias_present =
        resolved_addr == expected_addr + kLegacyKsegBias;
    Check(!legacy_bias_present,
          "staged expression does not add the legacy N64 0x80000000 KSEG bias");
    Check(sssvnx_test_billboard_tokenize_ptr(
              reinterpret_cast<const void*>(expected_addr)) == packet[0].w1,
          "re-tokenizing the host image pointer returns the same token");
    Check(PassesSdkNumericalSignatureGuard(expected_addr),
          "the corrected in-image pointer passes the SDK signature guard");
    Check(PassesSdkNumericalSignatureGuard(
              expected_addr + kLegacyKsegBias),
          "the bogus +0x80000000 pointer also passed the numerical guard");

    const Translation translated = TranslateSetTimg(packet[0]);
    Check(translated.ok,
          "staged G_SETIMG list translates with the production resolver");
    if (!translated.ok) {
        std::printf("  translate diagnostic: %s offset=0x%X token=0x%08X\n",
                    translated.diag.message,
                    (unsigned)translated.diag.source_offset,
                    (unsigned)translated.diag.token);
    } else {
        Check(translated.list.word_count == 4,
              "translated list has G_SETIMG and ENDDL packets");
        Check(translated.list.words[0] == kSetTimgWord,
              "translated w0 preserves G_SETIMG/format/size/width");
        Check(translated.list.words[1] ==
                  static_cast<uint64_t>(expected_addr),
              "translated w1 is the full-width in-image host pointer");
    }
#if defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC
    Check(translated.list.texture_origin_count == 1,
          "diagnostic translation records one bounded G_SETIMG origin");
    if (translated.list.texture_origin_count >= 1) {
        const TextureOrigin& origin = translated.list.texture_origins[0];
        Check(origin.list == translated.source,
              "G_SETIMG origin identifies the source display list");
        Check(origin.source_offset == 0,
              "G_SETIMG origin records the exact source command offset");
        Check(origin.opcode == 0xFD && origin.token == packet[0].w1,
              "G_SETIMG origin records opcode 0xFD and the original token");
        Check(origin.resolved == static_cast<uintptr_t>(expected_addr),
              "G_SETIMG origin records the resolved host pointer");
        Check(origin.w0 == kSetTimgWord,
              "G_SETIMG origin records the emitted format/width word");
    }
#endif

    /* If the legacy expression is compiled, read the actual resolved value
       and verify the fixture does not accidentally dereference it. */
    if (legacy_bias_present) {
        Check(resolved != reinterpret_cast<void*>(expected_addr),
              "legacy bias path is detectable without dereference");
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
