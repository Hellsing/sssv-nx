/*
 * Producer-to-translator regression for the intro sheep wool morph (S47-V04).
 *
 * The real staged src.us/sssv/animals/sheep.c (or pinned source for the RED /
 * negative control) is compiled as C and called through
 * func_803622DC_77398C(). The template/target Vtx arrays live in a synthetic
 * big-endian gfxanim fixture allocated by this test; no ROM-derived geometry
 * or game assets are embedded. The fixture mirrors the runtime data flow:
 *
 *   big-endian template/target bytes in gfxanim (registered BE)
 *     -> func_803622DC_77398C mutates all 52 target vertices
 *     -> staged GBI producer list (G_MOVEWORD segment 4 + 32/20 vertex
 *        gsSPVertex commands; the exact tokens of data/sheep_body.c)
 *     -> real gfx_token.c registry + production gfx_translate.cpp
 *     -> G_VTX CopyBigEndianVertices host-order operands
 *
 * The independent reference implements the original integer morph formula
 * from the sine table without calling any production helper. It checks the
 * tick-zero guard, ticks 1/2/8/16 and phases 0/1/8/16, all 52 vertices,
 * big-endian raw storage after mutation, decoded coordinates after the real
 * G_VTX translation, derived coordinate bounds, normal bytes, preserved
 * flags/tc/alpha/template/adjacent bytes, repeated updates, same-tick guard,
 * and a separate host-native little-endian pool control.
 *
 * Build/run through build_sheep_morph_host_test.py (WSL GCC ASan+UBSan).
 */

#include "sheep_morph_producer.h"

#include "../compat/sssvnx_gfx_token.h"
#include "../src/f3dex_accept.h"
#include "../src/gfx_translate.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
void func_803622DC_77398C(void);
extern int16_t gSineTable256[256];

int16_t D_803D5540 = 0;
uint16_t gGameplayTick = 0;
unsigned char* D_801D9EC4 = nullptr;
unsigned char D_040029D0_CA400[16] = {};
unsigned char D_04002F28_CA958[16] = {};
}

using namespace sssv_native;

namespace {

constexpr size_t kVtxBytes = 16;
constexpr size_t kTargetCount = 52;
constexpr size_t kTargetOffset = 0x29D0;
constexpr size_t kTargetBytes = kTargetCount * kVtxBytes;
constexpr size_t kAdjacentOffset = kTargetOffset + kTargetBytes; /* 0x2D10 */
constexpr size_t kAdjacentCount = 8;
constexpr size_t kTemplateOffset = 0x2F28;
constexpr size_t kGfxanimBytes = 95520;
constexpr uint32_t kTargetFirstToken = 0x040029D0u;
constexpr uint32_t kTargetSecondToken = 0x04002BD0u;
constexpr uint32_t kTargetFirstCount = 32;
constexpr uint32_t kTargetSecondCount = 20;

int g_checks = 0;
int g_failures = 0;
int g_raw_details = 0;
int g_host_details = 0;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct SyntheticVtx {
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t flag;
    int16_t tc0;
    int16_t tc1;
    int8_t n0;
    int8_t n1;
    int8_t n2;
    uint8_t alpha;
};

alignas(16) uint8_t g_gfxanim[kGfxanimBytes];
alignas(16) uint8_t g_initial[kGfxanimBytes];
alignas(16) uint64_t g_arena[8192];

SyntheticVtx MakeTemplate(size_t i) {
    static const int16_t kExplicit[8][3] = {
        { 258, -311, 19 },
        { -1024, 0, 512 },
        { 0, 2048, -17 },
        { -1500, 1300, 0 },
        { 333, 333, -777 },
        { -45, 4100, -64 },
        { 12000, -9000, 1500 },
        { -513, -257, 1025 },
    };
    SyntheticVtx v{};
    if (i < 8) {
        v.x = kExplicit[i][0];
        v.y = kExplicit[i][1];
        v.z = kExplicit[i][2];
    } else {
        v.x = static_cast<int16_t>(static_cast<int>((i * 73u) % 1001u) - 500);
        v.y = static_cast<int16_t>(static_cast<int>((i * 41u) % 801u) - 400);
        v.z = static_cast<int16_t>(static_cast<int>((i * 29u) % 601u) - 300);
    }
    v.flag = static_cast<uint16_t>(0x1200u + i * 13u);
    v.tc0 = static_cast<int16_t>(static_cast<int>(i * 37u) - 700);
    v.tc1 = static_cast<int16_t>(1500 - static_cast<int>(i * 23u));
    int n0 = static_cast<int>((i * 19u) % 181u) - 90;
    int n1 = static_cast<int>((i * 43u) % 181u) - 90;
    int n2 = static_cast<int>((i * 67u) % 181u) - 90;
    if (i == kTargetCount - 1) {
        n0 = 100;
        n1 = 0;
        n2 = -50;
    }
    v.n0 = static_cast<int8_t>(n0);
    v.n1 = static_cast<int8_t>(n1);
    v.n2 = static_cast<int8_t>(n2);
    v.alpha = static_cast<uint8_t>(230u - (i % 7u));
    return v;
}

/* The initial target is intentionally distinct from the template in every
   field, so preservation checks cannot pass by copying the source vertex. */
SyntheticVtx MakeTargetInitial(size_t i) {
    SyntheticVtx v{};
    v.x = static_cast<int16_t>(-9000 + static_cast<int>(i * 11u));
    v.y = static_cast<int16_t>(8000 - static_cast<int>(i * 19u));
    v.z = static_cast<int16_t>((i & 1u) ? 7000 : -7000);
    v.flag = static_cast<uint16_t>(0x0042u + i);
    v.tc0 = static_cast<int16_t>(static_cast<int>(i * 7u) - 3000);
    v.tc1 = static_cast<int16_t>(2500 - static_cast<int>(i * 5u));
    v.n0 = static_cast<int8_t>(40 - static_cast<int>(i * 3u));
    v.n1 = static_cast<int8_t>(static_cast<int>(i * 5u) - 100);
    v.n2 = static_cast<int8_t>(120 - static_cast<int>(i * 2u));
    v.alpha = static_cast<uint8_t>(200u + (i % 11u));
    return v;
}

uint16_t StoreBe16(uint8_t* p, uint16_t value) {
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
    return value;
}

int16_t LoadBe16(const uint8_t* p) {
    const uint16_t raw = static_cast<uint16_t>(
        (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
    return (raw & 0x8000u) ? static_cast<int16_t>(
                                 static_cast<int32_t>(raw) - 0x10000)
                           : static_cast<int16_t>(raw);
}

uint16_t LoadBeU16(const uint8_t* p) {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

int16_t LoadHost16(const uint8_t* p) {
    const uint16_t raw = static_cast<uint16_t>(
        static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8));
    return (raw & 0x8000u) ? static_cast<int16_t>(
                                 static_cast<int32_t>(raw) - 0x10000)
                           : static_cast<int16_t>(raw);
}

uint16_t LoadHostU16(const uint8_t* p) {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(p[0]) |
        (static_cast<uint16_t>(p[1]) << 8));
}

int8_t DecodeS8(uint8_t value) {
    return value < 0x80u ? static_cast<int8_t>(value)
                         : static_cast<int8_t>(static_cast<int>(value) - 256);
}

void StoreRawVtx(uint8_t* p, const SyntheticVtx& v) {
    StoreBe16(p + 0, static_cast<uint16_t>(v.x));
    StoreBe16(p + 2, static_cast<uint16_t>(v.y));
    StoreBe16(p + 4, static_cast<uint16_t>(v.z));
    StoreBe16(p + 6, v.flag);
    StoreBe16(p + 8, static_cast<uint16_t>(v.tc0));
    StoreBe16(p + 10, static_cast<uint16_t>(v.tc1));
    p[12] = static_cast<uint8_t>(v.n0);
    p[13] = static_cast<uint8_t>(v.n1);
    p[14] = static_cast<uint8_t>(v.n2);
    p[15] = v.alpha;
}

SyntheticVtx LoadRawVtx(const uint8_t* p) {
    SyntheticVtx v{};
    v.x = LoadBe16(p + 0);
    v.y = LoadBe16(p + 2);
    v.z = LoadBe16(p + 4);
    v.flag = LoadBeU16(p + 6);
    v.tc0 = LoadBe16(p + 8);
    v.tc1 = LoadBe16(p + 10);
    v.n0 = DecodeS8(p[12]);
    v.n1 = DecodeS8(p[13]);
    v.n2 = DecodeS8(p[14]);
    v.alpha = p[15];
    return v;
}

void StoreHostVtx(uint8_t* p, const SyntheticVtx& v) {
    /* The host-native control writes 16-bit fields little-endian explicitly. */
    p[0] = static_cast<uint8_t>(static_cast<uint16_t>(v.x) & 0xFFu);
    p[1] = static_cast<uint8_t>(static_cast<uint16_t>(v.x) >> 8);
    p[2] = static_cast<uint8_t>(static_cast<uint16_t>(v.y) & 0xFFu);
    p[3] = static_cast<uint8_t>(static_cast<uint16_t>(v.y) >> 8);
    p[4] = static_cast<uint8_t>(static_cast<uint16_t>(v.z) & 0xFFu);
    p[5] = static_cast<uint8_t>(static_cast<uint16_t>(v.z) >> 8);
    p[6] = static_cast<uint8_t>(v.flag & 0xFFu);
    p[7] = static_cast<uint8_t>(v.flag >> 8);
    p[8] = static_cast<uint8_t>(static_cast<uint16_t>(v.tc0) & 0xFFu);
    p[9] = static_cast<uint8_t>(static_cast<uint16_t>(v.tc0) >> 8);
    p[10] = static_cast<uint8_t>(static_cast<uint16_t>(v.tc1) & 0xFFu);
    p[11] = static_cast<uint8_t>(static_cast<uint16_t>(v.tc1) >> 8);
    p[12] = static_cast<uint8_t>(v.n0);
    p[13] = static_cast<uint8_t>(v.n1);
    p[14] = static_cast<uint8_t>(v.n2);
    p[15] = v.alpha;
}

SyntheticVtx LoadHostVtx(const uint8_t* p) {
    SyntheticVtx v{};
    v.x = LoadHost16(p + 0);
    v.y = LoadHost16(p + 2);
    v.z = LoadHost16(p + 4);
    v.flag = LoadHostU16(p + 6);
    v.tc0 = LoadHost16(p + 8);
    v.tc1 = LoadHost16(p + 10);
    v.n0 = DecodeS8(p[12]);
    v.n1 = DecodeS8(p[13]);
    v.n2 = DecodeS8(p[14]);
    v.alpha = p[15];
    return v;
}

int FloorShift(int value, int shift) {
    if (value >= 0) {
        return value >> shift;
    }
    return -(((-value) + ((1 << shift) - 1)) >> shift);
}

int16_t WrapS16(int32_t value) {
    const uint16_t raw = static_cast<uint16_t>(
        static_cast<uint32_t>(value) & 0xFFFFu);
    return (raw & 0x8000u) ? static_cast<int16_t>(
                                 static_cast<int32_t>(raw) - 0x10000)
                           : static_cast<int16_t>(raw);
}

int16_t ReferencePhase(int16_t x, int16_t timer) {
    const uint8_t temp_a3 = static_cast<uint8_t>(
        (static_cast<uint32_t>(static_cast<int32_t>(x)) * 2u) & 0xFFu);
    const uint32_t bits = (static_cast<uint32_t>(temp_a3) << 3) +
                          (static_cast<uint32_t>(
                               static_cast<uint16_t>(timer)) << 3);
    const uint16_t raw = static_cast<uint16_t>(bits & 0xFFFFu);
    return (raw & 0x8000u) ? static_cast<int16_t>(
                                 static_cast<int32_t>(raw) - 0x10000)
                           : static_cast<int16_t>(raw);
}

int16_t ReferenceSine(int16_t phase) {
    const uint32_t index =
        (static_cast<uint32_t>(static_cast<int32_t>(phase))) & 0xFFu;
    return gSineTable256[index];
}

int16_t ReferenceCosine(int16_t phase) {
    const uint32_t index =
        (static_cast<uint32_t>(static_cast<int32_t>(phase)) + 0x40u) & 0xFFu;
    return gSineTable256[index];
}

SyntheticVtx ReferenceMorph(const SyntheticVtx& src, int16_t phase_timer) {
    const int16_t phase = ReferencePhase(src.x, phase_timer);
    const int sin_scaled = FloorShift(ReferenceSine(phase), 7);
    const int cos_scaled = FloorShift(ReferenceCosine(phase), 7);

    SyntheticVtx out = src;
    const int16_t xs[3] = { src.x, src.y, src.z };
    int16_t* dsts[3] = { &out.x, &out.y, &out.z };
    for (int k = 0; k < 3; ++k) {
        const int32_t value = static_cast<int32_t>(xs[k]) +
            FloorShift(static_cast<int32_t>(xs[k]) * sin_scaled, 12);
        *dsts[k] = WrapS16(value);
    }

    int t0 = static_cast<int>(src.n0) + FloorShift(sin_scaled, 2);
    int t1 = static_cast<int>(src.n1) + FloorShift(cos_scaled, 2);
    int t2 = static_cast<int>(src.n2) - FloorShift(sin_scaled, 2);
    const int sum = t0 * t0 + t1 * t1 + t2 * t2;
    const int16_t length = static_cast<int16_t>(
        std::sqrt(static_cast<float>(sum)));
    if (length != 0) {
        out.n0 = static_cast<int8_t>((t0 * 0x7F) / length);
        out.n1 = static_cast<int8_t>((t1 * 0x7F) / length);
        out.n2 = static_cast<int8_t>((t2 * 0x7F) / length);
    }
    return out;
}

bool AllowedMutationByte(size_t offset) {
    if (offset < kTargetOffset || offset >= kTargetOffset + kTargetBytes) {
        return false;
    }
    const size_t within = (offset - kTargetOffset) % kVtxBytes;
    return within < 6u || (within >= 12u && within <= 14u);
}

void InitGfxanim() {
    for (size_t i = 0; i < kGfxanimBytes; ++i) {
        g_gfxanim[i] = static_cast<uint8_t>((i * 37u + 0xA5u) & 0xFFu);
    }
    for (size_t i = 0; i < kTargetCount; ++i) {
        StoreRawVtx(g_gfxanim + kTemplateOffset + i * kVtxBytes,
                    MakeTemplate(i));
        StoreRawVtx(g_gfxanim + kTargetOffset + i * kVtxBytes,
                    MakeTargetInitial(i));
    }
    std::memcpy(g_initial, g_gfxanim, sizeof(g_gfxanim));
}

void* ResolveReal(void* /*user*/, uint32_t token) {
    return sssvnx_gfx_resolve(token);
}

int IsBigEndianReal(void* /*user*/, const void* target) {
    return sssvnx_gfx_is_big_endian(target);
}

int AcceptReal(void* /*user*/, uint32_t opcode, Microcode /*microcode*/) {
    return AcceptF3dexOpcode(static_cast<int8_t>(opcode));
}

TokenResolver MakeResolver() {
    TokenResolver resolver{};
    resolver.user = nullptr;
    resolver.resolve = &ResolveReal;
    resolver.is_big_endian = &IsBigEndianReal;
    resolver.accept_opcode = &AcceptReal;
    return resolver;
}

struct TranslationResult {
    bool ok = false;
    size_t arena_used = 0;
    Diagnostics diag{};
    TranslatedList translated{};
};

TranslationResult TranslateListWords(const uint32_t* source,
                                     size_t byte_count) {
    std::memset(g_arena, 0, sizeof(g_arena));
    TranslationResult out;
    const TokenResolver resolver = MakeResolver();
    out.ok = TranslateList(source, byte_count, resolver, g_arena,
                           sizeof(g_arena) / sizeof(g_arena[0]),
                           &out.arena_used, &out.translated, Microcode::F3DEX,
                           &out.diag, false);
    return out;
}

TranslationResult TranslateSheepBody() {
    SssvnxSheepPacket packets[8] = {};
    const unsigned int packet_count =
        sssvnx_test_emit_sheep_body_list(packets, g_gfxanim);
    if (packet_count == 0 || packet_count > 8) {
        return TranslationResult{};
    }
    uint32_t source[16] = {};
    for (unsigned int i = 0; i < packet_count; ++i) {
        source[2 * i] = packets[i].w0;
        source[2 * i + 1] = packets[i].w1;
    }
    return TranslateListWords(source, static_cast<size_t>(packet_count) * 8u);
}

void PrintRawDetail(int phase, size_t index, const SyntheticVtx& got,
                    const SyntheticVtx& expected) {
    if (g_raw_details >= 6) {
        return;
    }
    ++g_raw_details;
    std::printf(
        "DETAIL raw phase=%d vertex=%zu expected=(%d,%d,%d) got=(%d,%d,%d)\n",
        phase, index, expected.x, expected.y, expected.z,
        got.x, got.y, got.z);
}

void PrintHostDetail(int phase, size_t index, const SyntheticVtx& got,
                     const SyntheticVtx& expected) {
    if (g_host_details >= 6) {
        return;
    }
    ++g_host_details;
    std::printf(
        "DETAIL translated phase=%d vertex=%zu expected=(%d,%d,%d) got=(%d,%d,%d)\n",
        phase, index, expected.x, expected.y, expected.z,
        got.x, got.y, got.z);
}

bool HostVtxMatches(const SyntheticVtx& got, const SyntheticVtx& expected,
                    const SyntheticVtx& initial) {
    return got.x == expected.x && got.y == expected.y &&
           got.z == expected.z && got.flag == initial.flag &&
           got.tc0 == initial.tc0 && got.tc1 == initial.tc1 &&
           got.n0 == expected.n0 && got.n1 == expected.n1 &&
           got.n2 == expected.n2 && got.alpha == initial.alpha;
}

struct TickScenario {
    uint16_t tick;
    int16_t phase;
};

void CheckScenario(const TickScenario& scenario, bool check_bounds) {
    gGameplayTick = scenario.tick;
    D_803D5540 = scenario.phase;
    func_803622DC_77398C();

    const TranslationResult tr = TranslateSheepBody();
    char label[160];
    std::snprintf(label, sizeof(label), "tick %u phase %d: sheep body list translates",
                  scenario.tick, scenario.phase);
    Check(tr.ok, label);
    if (!tr.ok) {
        std::printf("DETAIL translate failed: %s\n", tr.diag.message);
        return;
    }

    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: translated list keeps 4 packets / 8 words",
                  scenario.tick, scenario.phase);
    Check(tr.translated.word_count == 8, label);
    if (tr.translated.word_count != 8) {
        return;
    }
    const uint32_t vtx0_w0 = static_cast<uint32_t>(tr.translated.words[2]);
    const void* vtx0_ptr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(
            tr.translated.words[3]));
    const uint32_t vtx1_w0 = static_cast<uint32_t>(tr.translated.words[4]);
    const void* vtx1_ptr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(
            tr.translated.words[5]));
    bool shape = static_cast<uint32_t>(tr.translated.words[0]) ==
                     0xBC001006u &&
                 tr.translated.words[1] ==
                     reinterpret_cast<uintptr_t>(g_gfxanim) &&
                 ((vtx0_w0 >> 24) & 0xFFu) == 0x04u &&
                 ((vtx0_w0 >> 10) & 0x3Fu) == kTargetFirstCount &&
                 ((vtx1_w0 >> 24) & 0xFFu) == 0x04u &&
                 ((vtx1_w0 >> 10) & 0x3Fu) == kTargetSecondCount &&
                 vtx0_ptr != nullptr && vtx1_ptr != nullptr &&
                 static_cast<uint32_t>(tr.translated.words[6]) ==
                     0xB8000000u;
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: segment/G_VTX32/G_VTX20/ENDDL shape preserved",
                  scenario.tick, scenario.phase);
    Check(shape, label);
    if (!shape || vtx0_ptr == nullptr || vtx1_ptr == nullptr) {
        return;
    }

    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: both G_VTX operands are copied into the arena",
                  scenario.tick, scenario.phase);
    Check(vtx0_ptr != g_gfxanim + kTargetOffset &&
              vtx1_ptr != g_gfxanim + kTargetOffset + 32 * kVtxBytes,
          label);

    bool raw_coords_ok = true;
    bool raw_normals_ok = true;
    bool raw_fields_ok = true;
    bool host_coords_ok = true;
    bool host_tail_ok = true;
    bool bounds_ok = true;
    bool animation_moved = false;

    for (size_t i = 0; i < kTargetCount; ++i) {
        const SyntheticVtx tmpl = MakeTemplate(i);
        const SyntheticVtx initial = MakeTargetInitial(i);
        const SyntheticVtx expected = ReferenceMorph(tmpl, scenario.phase);
        const uint8_t* raw_ptr =
            g_gfxanim + kTargetOffset + i * kVtxBytes;
        const SyntheticVtx raw = LoadRawVtx(raw_ptr);
        if (raw.x != expected.x || raw.y != expected.y ||
            raw.z != expected.z) {
            raw_coords_ok = false;
            PrintRawDetail(scenario.phase, i, raw, expected);
        }
        if (raw.n0 != expected.n0 || raw.n1 != expected.n1 ||
            raw.n2 != expected.n2) {
            raw_normals_ok = false;
        }
        if (raw.flag != initial.flag || raw.tc0 != initial.tc0 ||
            raw.tc1 != initial.tc1 || raw.alpha != initial.alpha) {
            raw_fields_ok = false;
        }
        if (raw.x != tmpl.x || raw.y != tmpl.y || raw.z != tmpl.z) {
            animation_moved = true;
        }

        const uint8_t* host_ptr =
            i < kTargetFirstCount
                ? static_cast<const uint8_t*>(vtx0_ptr) + i * kVtxBytes
                : static_cast<const uint8_t*>(vtx1_ptr) +
                      (i - kTargetFirstCount) * kVtxBytes;
        const SyntheticVtx host = LoadHostVtx(host_ptr);
        if (host.x != tmpl.x || host.y != tmpl.y || host.z != tmpl.z) {
            animation_moved = true;
        }
        if (host.x != expected.x || host.y != expected.y ||
            host.z != expected.z || host.flag != initial.flag ||
            host.tc0 != initial.tc0 || host.tc1 != initial.tc1) {
            host_coords_ok = false;
            PrintHostDetail(scenario.phase, i, host, expected);
        }
        if (host.n0 != expected.n0 || host.n1 != expected.n1 ||
            host.n2 != expected.n2 || host.alpha != initial.alpha) {
            host_tail_ok = false;
        }

        if (check_bounds) {
            const int16_t src[3] = { tmpl.x, tmpl.y, tmpl.z };
            const int16_t raw_coords[3] = { raw.x, raw.y, raw.z };
            const int16_t host_coords[3] = { host.x, host.y, host.z };
            for (int k = 0; k < 3; ++k) {
                const int abs_src = src[k] < 0 ? -static_cast<int>(src[k])
                                               : static_cast<int>(src[k]);
                const int bound = (abs_src * 256 + 4095) / 4096;
                const int raw_delta = static_cast<int>(raw_coords[k]) -
                                      static_cast<int>(src[k]);
                const int host_delta = static_cast<int>(host_coords[k]) -
                                       static_cast<int>(src[k]);
                const int abs_raw = raw_delta < 0 ? -raw_delta : raw_delta;
                const int abs_host = host_delta < 0 ? -host_delta : host_delta;
                if (abs_raw > bound || abs_host > bound) {
                    bounds_ok = false;
                }
            }
        }
    }

    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: all 52 raw target coordinates are BE and match reference",
                  scenario.tick, scenario.phase);
    Check(raw_coords_ok, label);
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: all 52 raw target normal bytes match reference",
                  scenario.tick, scenario.phase);
    Check(raw_normals_ok, label);
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: target flags/tc/alpha preserved",
                  scenario.tick, scenario.phase);
    Check(raw_fields_ok, label);
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: translated coordinates/flags/tc match reference",
                  scenario.tick, scenario.phase);
    Check(host_coords_ok, label);
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: translated normals/alpha match reference",
                  scenario.tick, scenario.phase);
    Check(host_tail_ok, label);
    if (check_bounds) {
        std::snprintf(label, sizeof(label),
                      "tick %u phase %d: observed coordinates stay within derived morph bounds",
                      scenario.tick, scenario.phase);
        Check(bounds_ok, label);
    }
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: observed morph moves coordinates from the rest pose",
                  scenario.tick, scenario.phase);
    Check(animation_moved, label);

    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: source template bytes are unchanged",
                  scenario.tick, scenario.phase);
    Check(std::memcmp(g_gfxanim + kTemplateOffset,
                      g_initial + kTemplateOffset,
                      kTargetCount * kVtxBytes) == 0,
          label);

    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: adjacent 8 vertices and pre-target bytes unchanged",
                  scenario.tick, scenario.phase);
    Check(std::memcmp(g_gfxanim + kAdjacentOffset,
                      g_initial + kAdjacentOffset,
                      kAdjacentCount * kVtxBytes) == 0 &&
              std::memcmp(g_gfxanim + kTargetOffset - 16,
                          g_initial + kTargetOffset - 16, 16) == 0,
          label);

    bool mask_ok = true;
    for (size_t off = 0; off < kGfxanimBytes; ++off) {
        if (AllowedMutationByte(off)) {
            continue;
        }
        if (g_gfxanim[off] != g_initial[off]) {
            mask_ok = false;
            break;
        }
    }
    std::snprintf(label, sizeof(label),
                  "tick %u phase %d: no writes outside target coord/normal bytes",
                  scenario.tick, scenario.phase);
    Check(mask_ok, label);
}

}  // namespace

int main() {
    Check(sssvnx_test_sheep_sizeof_vtx() == 16,
          "staged Vtx is 16 bytes");
    Check(sssvnx_test_sheep_vtx_layout() == 1,
          "staged host Vtx layout is six LE 16-bit fields plus four tail bytes");
    Check(sssvnx_test_sheep_sizeof_gfx() == 8,
          "staged Gfx is an 8-byte packet");

    sssvnx_gfx_token_init();
    sssvnx_gfx_register_symbol_host(
        reinterpret_cast<uintptr_t>(D_040029D0_CA400), 0x040029D0u);
    sssvnx_gfx_register_symbol_host(
        reinterpret_cast<uintptr_t>(D_04002F28_CA958), 0x04002F28u);
    sssvnx_gfx_register_be_range(g_gfxanim, sizeof(g_gfxanim));

    Check(sssvnx_segment_offset(reinterpret_cast<uintptr_t>(
              D_040029D0_CA400)) == 0x29D0u,
          "target symbol host maps to segment offset 0x29D0");
    Check(sssvnx_segment_offset(reinterpret_cast<uintptr_t>(
              D_04002F28_CA958)) == 0x2F28u,
          "template symbol host maps to segment offset 0x2F28");
    Check(sssvnx_gfx_is_big_endian(g_gfxanim) == 1 &&
              sssvnx_gfx_is_big_endian(g_gfxanim + kTargetOffset) == 1 &&
              sssvnx_gfx_is_big_endian(g_gfxanim + kTemplateOffset) == 1,
          "gfxanim target and template ranges are registered big-endian");

    InitGfxanim();
    D_801D9EC4 = g_gfxanim;

    SssvnxSheepPacket probe[8] = {};
    const unsigned int probe_count =
        sssvnx_test_emit_sheep_body_list(probe, g_gfxanim);
    Check(probe_count == 4 &&
              probe[0].w0 == 0xBC001006u &&
              probe[0].w1 == sssvnx_gfx_token_from_ptr(g_gfxanim) &&
              probe[1].w1 == kTargetFirstToken &&
              ((probe[1].w0 >> 10) & 0x3Fu) == kTargetFirstCount &&
              probe[2].w1 == kTargetSecondToken &&
              ((probe[2].w0 >> 10) & 0x3Fu) == kTargetSecondCount &&
              probe[3].w0 == 0xB8000000u,
          "producer emits segment bind plus target G_VTX 32/20 and ENDDL");

    bool has_pos[3] = { false, false, false };
    bool has_neg[3] = { false, false, false };
    bool has_zero[3] = { false, false, false };
    bool has_asymmetric = false;
    bool normals_nonzero = true;
    for (size_t i = 0; i < kTargetCount; ++i) {
        const SyntheticVtx v = MakeTemplate(i);
        const int16_t coords[3] = { v.x, v.y, v.z };
        for (int k = 0; k < 3; ++k) {
            has_pos[k] = has_pos[k] || coords[k] > 0;
            has_neg[k] = has_neg[k] || coords[k] < 0;
            has_zero[k] = has_zero[k] || coords[k] == 0;
        }
        has_asymmetric = has_asymmetric ||
            (v.x != v.y && v.y != v.z && v.x != v.z);
        if (v.n0 == 0 && v.n1 == 0 && v.n2 == 0) {
            normals_nonzero = false;
        }
    }
    bool coverage = has_asymmetric && normals_nonzero;
    for (int k = 0; k < 3; ++k) {
        coverage = coverage && has_pos[k] && has_neg[k] && has_zero[k];
    }
    Check(coverage,
          "synthetic template covers positive/negative/zero/asymmetric coordinates and nonzero normals");

    /* Tick zero: the static guard starts at 0, so the first tick-0 call is a
       no-op and must not touch the mutable target. */
    gGameplayTick = 0;
    D_803D5540 = 0;
    func_803622DC_77398C();
    Check(std::memcmp(g_gfxanim, g_initial, sizeof(g_gfxanim)) == 0,
          "tick 0 guard skips the morph and leaves the whole buffer unchanged");

    /* Tick 1, phase 0: covers the initial tick-zero skip followed by the
       first real update. */
    CheckScenario(TickScenario{1, 0}, true);

    alignas(16) uint8_t after_tick1[kGfxanimBytes];
    std::memcpy(after_tick1, g_gfxanim, sizeof(g_gfxanim));
    D_803D5540 = 1;
    func_803622DC_77398C(); /* same gGameplayTick = 1: guard must skip */
    Check(std::memcmp(g_gfxanim, after_tick1, sizeof(g_gfxanim)) == 0,
          "same-tick repeat call is skipped even with a changed phase");

    /* Tick 2 phase 1, tick 8 phase 8, tick 16 phase 16. */
    CheckScenario(TickScenario{2, 1}, true);
    alignas(16) uint8_t after_phase1[kGfxanimBytes];
    std::memcpy(after_phase1, g_gfxanim, sizeof(g_gfxanim));
    CheckScenario(TickScenario{8, 8}, true);
    Check(std::memcmp(g_gfxanim, after_phase1, sizeof(g_gfxanim)) != 0,
          "phase 1 to phase 8 update changes the animated target");
    CheckScenario(TickScenario{16, 16}, true);

    alignas(16) uint8_t after_tick16[kGfxanimBytes];
    std::memcpy(after_tick16, g_gfxanim, sizeof(g_gfxanim));
    D_803D5540 = 0;
    func_803622DC_77398C(); /* same gGameplayTick = 16: guard must skip */
    Check(std::memcmp(g_gfxanim, after_tick16, sizeof(g_gfxanim)) == 0,
          "repeated call at tick 16 leaves the target unchanged");

    /* Host-native little-endian vertex-pool control: a world-cell/particle-style
       host pool is outside the registered BE range and must pass through the
       real translator without a BE copy or byte swap. */
    alignas(16) uint8_t le_pool[2 * kVtxBytes];
    SyntheticVtx le_expected[2] = {};
    le_expected[0] = SyntheticVtx{
        -1234, 567, 0, 0xBEEFu, -77, 321, 12, -34, 56, 200
    };
    le_expected[1] = SyntheticVtx{
        890, -12, 3456, 0x1234u, 222, -333, -1, 2, -3, 77
    };
    StoreHostVtx(le_pool + 0, le_expected[0]);
    StoreHostVtx(le_pool + kVtxBytes, le_expected[1]);
    alignas(16) uint8_t le_backup[2 * kVtxBytes];
    std::memcpy(le_backup, le_pool, sizeof(le_pool));
    Check(sssvnx_gfx_is_big_endian(le_pool) == 0,
          "host-native LE vertex pool is not classified big-endian");

    const uint32_t le_token = sssvnx_gfx_token_from_ptr(le_pool);
    const uint32_t le_list[4] = {
        (0x04u << 24) | (2u << 10) | (16u * 2u - 1u),
        le_token,
        0xB8000000u,
        0u,
    };
    const TranslationResult le_tr =
        TranslateListWords(le_list, sizeof(le_list));
    Check(le_tr.ok, "host-native LE vertex pool list translates");
    if (le_tr.ok) {
        Check(le_tr.translated.word_count == 4,
              "LE pool translated list has two packets");
        Check(le_tr.translated.word_count == 4 &&
                  le_tr.translated.words[1] ==
                      reinterpret_cast<uintptr_t>(le_pool),
              "LE pool operand is passed through without a BE copy");
        Check(std::memcmp(le_pool, le_backup, sizeof(le_pool)) == 0,
              "LE pool source bytes are unchanged");
        const SyntheticVtx got0 = LoadHostVtx(le_pool + 0);
        const SyntheticVtx got1 = LoadHostVtx(le_pool + kVtxBytes);
        Check(HostVtxMatches(got0, le_expected[0], le_expected[0]) &&
                  HostVtxMatches(got1, le_expected[1], le_expected[1]),
              "LE pool host coordinates/fields/tail are unswapped");
    }

    if (g_failures != 0) {
        std::printf("RESULT: FAIL checks=%d failures=%d\n", g_checks,
                    g_failures);
        return 1;
    }
    std::printf("RESULT: PASS checks=%d failures=0\n", g_checks);
    return 0;
}
