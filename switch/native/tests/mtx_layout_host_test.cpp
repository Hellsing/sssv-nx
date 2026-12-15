/*
 * Fixed-point matrix layout and translator regression.
 *
 * Compiles the pinned producer function bodies from core/mtx.c with synthetic
 * inputs and the real staged structs.h, decodes every packed matrix with the
 * fixed-point branch extracted from pinned Interpreter::GfxSpMatrix, and runs
 * the same sixteen words through the production gfx_translate.cpp for both
 * native host-order and big-endian ROM operands.
 */

#include "../src/gfx_translate.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>

using namespace sssv_native;

namespace {

int g_checks = 0;
int g_failures = 0;

void Check(bool condition, const char *what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

struct Fixture {
    std::map<uint32_t, void *> tokens;
    const uint8_t *be_begin = nullptr;
    const uint8_t *be_end = nullptr;

    static void *Resolve(void *user, uint32_t token) {
        auto *self = static_cast<Fixture *>(user);
        auto it = self->tokens.find(token);
        return it == self->tokens.end() ? nullptr : it->second;
    }

    static int IsBigEndian(void *user, const void *target) {
        auto *self = static_cast<Fixture *>(user);
        const auto *p = static_cast<const uint8_t *>(target);
        return (self->be_begin != nullptr && p >= self->be_begin && p < self->be_end) ? 1 : 0;
    }

    static int Accept(void *, uint32_t, Microcode) {
        return 1;
    }

    TokenResolver Resolver() {
        TokenResolver resolver{};
        resolver.user = this;
        resolver.resolve = &Fixture::Resolve;
        resolver.is_big_endian = &Fixture::IsBigEndian;
        resolver.accept_opcode = &Fixture::Accept;
        return resolver;
    }
};

void WritePacket(uint8_t *at, uint32_t w0, uint32_t w1) {
    std::memcpy(at, &w0, 4);
    std::memcpy(at + 4, &w1, 4);
}

uint32_t Op(uint32_t opcode) {
    return opcode << 24;
}

static void DecodeFixedPoint(const int32_t *addr, float matrix[4][4]) {
#include "decode.inc"
}

}  // namespace

extern "C" int mtx_produce(int which, uint32_t *out, float *decoded);
extern "C" int mtx_layout_mismatches(void);
extern "C" int mtx_layout_write_mismatches(void);
extern "C" void mtx_layout_offsets(int *offsets, int *sizes);

int main() {
    static constexpr float kIdentity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    static constexpr float kJoints[16] = {
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.0f,
        0.25f, 0.375f, 0.375f, 1.0f,
    };
    static constexpr float kZWindow[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, -1.0f, 0.0f,
        0.0f, 0.0f, 16.0f, 1.0f,
    };
    static constexpr float kXWindow[16] = {
        -1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        16.0f, 0.0f, 0.0f, 1.0f,
    };
    static constexpr float kGuIdentity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };

    const char *names[] = {"axis", "joints", "z-window", "x-window", "gu-control"};
    const float *references[] = {kIdentity, kJoints, kZWindow, kXWindow, kGuIdentity};

    int offsets[6] = {};
    int sizes[2] = {};
    mtx_layout_offsets(offsets, sizes);
    std::printf("layout sizeof=%d align=%d h=%d,%d,%d,%d w=%d,%d\n",
                sizes[0], sizes[1], offsets[0], offsets[1], offsets[2],
                offsets[3], offsets[4], offsets[5]);
    Check(sizes[0] == 8, "FracIntHelper size is 8");
    Check(sizes[1] == 4, "FracIntHelper alignment is 4");
    Check(offsets[4] == 0, "FracIntHelper.w.unk0 offset is 0");
    Check(offsets[5] == 4, "FracIntHelper.w.unk4 offset is 4");
    Check(offsets[0] == 2, "FracIntHelper.h.unk0 offset is 2");
    Check(offsets[1] == 0, "FracIntHelper.h.unk2 offset is 0");
    Check(offsets[2] == 6, "FracIntHelper.h.unk4 offset is 6");
    Check(offsets[3] == 4, "FracIntHelper.h.unk6 offset is 4");

    int layout_bad = mtx_layout_mismatches();
    int layout_write_bad = mtx_layout_write_mismatches();
    std::printf("layout_alias read_mismatches=%d/65536 write_mismatches=%d/65536\n",
                layout_bad, layout_write_bad);
    Check(layout_bad == 0, "all 65536 FracIntHelper read aliases match big-endian halves");
    Check(layout_write_bad == 0, "all 65536 FracIntHelper write aliases match big-endian halves");

    for (int sample = 0; sample < 5; ++sample) {
        const float *ref = references[sample];
        const char *name = names[sample];
        uint32_t src[16] = {};
        float gu_decoded[16] = {};
        char label[128];

        Check(mtx_produce(sample, src, gu_decoded) == 1,
              "producer succeeded");
        if (g_failures != 0 && sample == 0) {
            /* Keep going so every word/value is reported in a RED run. */
        }

        uint32_t expected[16] = {};
        for (int i = 0; i < 8; ++i) {
            const uint32_t a = static_cast<uint32_t>(
                static_cast<int32_t>(ref[2 * i] * 65536.0f));
            const uint32_t b = static_cast<uint32_t>(
                static_cast<int32_t>(ref[2 * i + 1] * 65536.0f));
            expected[i] = (a & 0xFFFF0000u) | (b >> 16);
            expected[i + 8] = (a << 16) | (b & 0xFFFFu);
        }

        for (int i = 0; i < 16; ++i) {
            std::snprintf(label, sizeof(label), "%s word[%d]=0x%08X expected=0x%08X",
                          name, i, static_cast<unsigned>(src[i]),
                          static_cast<unsigned>(expected[i]));
            Check(src[i] == expected[i], label);
        }

        int32_t native_words[16];
        std::memcpy(native_words, src, sizeof(native_words));
        float decoded[4][4];
        DecodeFixedPoint(native_words, decoded);
        for (int i = 0; i < 16; ++i) {
            std::snprintf(label, sizeof(label), "%s decoded[%d]=%.12g expected=%.12g",
                          name, i, decoded[i / 4][i % 4], ref[i]);
            Check(decoded[i / 4][i % 4] == ref[i], label);
        }

        /* Native operand: translated list keeps the host pointer unchanged. */
        Fixture native_fixture;
        alignas(16) uint8_t native_list[16] = {};
        const uint32_t native_token = 0x10009000u;
        native_fixture.tokens[native_token] = src;
        WritePacket(native_list, Op(kGbiMtx) | 64u, native_token);
        WritePacket(native_list + 8, Op(0xB8u), 0);

        alignas(16) uint64_t arena[4096] = {};
        size_t arena_used = 0;
        Diagnostics diag{};
        TranslatedList translated{};
        const bool native_ok = TranslateList(
            native_list, sizeof(native_list), native_fixture.Resolver(), arena,
            sizeof(arena) / sizeof(arena[0]), &arena_used, &translated,
            Microcode::F3DEX, &diag);
        Check(native_ok, "native matrix list translates");
        if (native_ok) {
            Check(translated.words[1] ==
                      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(src)),
                  "native matrix operand is not copied or byte-swapped");
            uint32_t native_out[16];
            std::memcpy(native_out,
                        reinterpret_cast<const void *>(
                            static_cast<uintptr_t>(translated.words[1])),
                        sizeof(native_out));
            int native_word_bad = 0;
            for (int i = 0; i < 16; ++i) {
                native_word_bad += native_out[i] != expected[i];
            }
            Check(native_word_bad == 0, "native translated matrix words match");
        }

        /* Big-endian operand from a host-order list: independent encoding. */
        Fixture be_fixture;
        alignas(16) uint8_t be_bank[64] = {};
        alignas(16) uint8_t be_backup[64] = {};
        for (int i = 0; i < 16; ++i) {
            for (int j = 0; j < 4; ++j) {
                be_bank[4 * i + j] =
                    static_cast<uint8_t>(expected[i] >> (24 - 8 * j));
            }
        }
        std::memcpy(be_backup, be_bank, sizeof(be_bank));
        be_fixture.be_begin = be_bank;
        be_fixture.be_end = be_bank + sizeof(be_bank);
        const uint32_t be_token = 0x1000A000u;
        be_fixture.tokens[be_token] = be_bank;

        alignas(16) uint8_t be_list[16] = {};
        WritePacket(be_list, Op(kGbiMtx) | 64u, be_token);
        WritePacket(be_list + 8, Op(0xB8u), 0);

        alignas(16) uint64_t be_arena[4096] = {};
        size_t be_used = 0;
        Diagnostics be_diag{};
        TranslatedList be_translated{};
        const bool be_ok = TranslateList(
            be_list, sizeof(be_list), be_fixture.Resolver(), be_arena,
            sizeof(be_arena) / sizeof(be_arena[0]), &be_used, &be_translated,
            Microcode::F3DEX, &be_diag);
        Check(be_ok, "big-endian matrix operand list translates");
        if (be_ok) {
            const void *operand = reinterpret_cast<const void *>(
                static_cast<uintptr_t>(be_translated.words[1]));
            Check(operand != reinterpret_cast<const void *>(be_bank),
                  "big-endian matrix operand is copied into the arena");
            Check(std::memcmp(be_bank, be_backup, sizeof(be_bank)) == 0,
                  "big-endian matrix source is unchanged");
            uint32_t be_out[16] = {};
            std::memcpy(be_out, operand, sizeof(be_out));
            int be_word_bad = 0;
            for (int i = 0; i < 16; ++i) {
                be_word_bad += be_out[i] != expected[i];
            }
            std::snprintf(label, sizeof(label),
                          "%s big-endian translated words match", name);
            Check(be_word_bad == 0, label);

            int32_t be_words[16];
            std::memcpy(be_words, be_out, sizeof(be_words));
            float be_decoded[4][4];
            DecodeFixedPoint(be_words, be_decoded);
            int be_value_bad = 0;
            for (int i = 0; i < 16; ++i) {
                be_value_bad += be_decoded[i / 4][i % 4] != ref[i];
            }
            std::snprintf(label, sizeof(label),
                          "%s big-endian decoded values match", name);
            Check(be_value_bad == 0, label);
        }

        if (sample == 4) {
            for (int i = 0; i < 16; ++i) {
                Check(gu_decoded[i] == kGuIdentity[i],
                      "guMtxF2L/guMtxL2F control stays identity");
            }
        }
        std::printf("%s w0=%08X w8=%08X d00=%.12g d22=%.12g d32=%.12g d33=%.12g\n",
                    name, static_cast<unsigned>(src[0]),
                    static_cast<unsigned>(src[8]), decoded[0][0],
                    decoded[2][2], decoded[3][2], decoded[3][3]);
    }

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
