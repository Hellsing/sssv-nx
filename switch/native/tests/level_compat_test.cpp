/*
 * Portable serialized level-data boundary tests (no ROM data).
 *
 * Exercises the production switch/native/src/level_compat.c decoders with
 * synthetic big-endian wire fixtures and malformed inputs: framing, .dat
 * field/opaque handling, commands, counted sections, .paf padding, .geo cell
 * terminator, .cam, type 14/15, texture bank/level plans and span checks.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sssvnx_level.h"

static int g_checks;
static int g_failures;

static void check(int condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        if (g_failures <= 60) {
            printf("FAIL: %s\n", what);
        }
    }
}

static void put_be16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put_le16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static uint16_t get_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint16_t get_le16(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void test_chunk_info() {
    uint8_t data[64];
    SssvLevelChunkInfo info;
    char reason[32];
    memset(data, 0, sizeof(data));
    data[0] = 'R'; data[1] = 'N'; data[2] = 'C'; data[3] = 1;
    put_be32(data + 4, 32);
    put_be32(data + 8, 10);
    check(sssv_native_level_chunk_info(data, 28, 32, &info, reason,
                                       sizeof(reason)) == 0, "valid rnc chunk");
    check(info.is_rnc == 1 && info.method == 1 &&
          info.compressed_total == 28 && info.uncompressed_size == 32,
          "rnc chunk fields");
    check(sssv_native_level_chunk_info(data, 28, 31, &info, reason,
                                       sizeof(reason)) != 0,
          "rnc usize above destination capacity rejected");
    check(sssv_native_level_chunk_info(data, 27, 32, &info, reason,
                                       sizeof(reason)) != 0,
          "rnc csize past source rejected");
    data[3] = 2;
    check(sssv_native_level_chunk_info(data, 28, 32, &info, reason,
                                       sizeof(reason)) != 0,
          "rnc method 2 rejected for level boundary");
    data[3] = 1; put_be32(data + 4, 0);
    check(sssv_native_level_chunk_info(data, 28, 32, &info, reason,
                                       sizeof(reason)) != 0,
          "rnc zero usize rejected");
    put_be32(data + 4, 32); put_be32(data + 8, 0);
    check(sssv_native_level_chunk_info(data, 28, 32, &info, reason,
                                       sizeof(reason)) != 0,
          "rnc zero csize rejected");
    check(sssv_native_level_chunk_info(data, 17, 32, &info, reason,
                                       sizeof(reason)) != 0,
          "short rnc header rejected");

    memset(data, 0, sizeof(data));
    put_be32(data, 12);
    check(sssv_native_level_chunk_info(data, 16, 12, &info, reason,
                                       sizeof(reason)) == 0, "valid raw chunk");
    check(info.is_rnc == 0 && info.method == 0 &&
          info.compressed_total == 16 && info.uncompressed_size == 12,
          "raw chunk fields");
    check(sssv_native_level_chunk_info(data, 15, 12, &info, reason,
                                       sizeof(reason)) != 0,
          "raw length past source rejected");
    check(sssv_native_level_chunk_info(data, 16, 11, &info, reason,
                                       sizeof(reason)) != 0,
          "raw length above capacity rejected");
    check(sssv_native_level_chunk_info(data, 3, 12, &info, reason,
                                       sizeof(reason)) != 0,
          "short raw header rejected");
    check(sssv_native_level_chunk_info(nullptr, 16, 12, &info, reason,
                                       sizeof(reason)) != 0,
          "chunk null source rejected");
    check(sssv_native_level_chunk_info(data, 16, 12, nullptr, reason,
                                       sizeof(reason)) != 0,
          "chunk null info rejected");
}

static void test_dat_decode() {
    uint8_t wire[SSSVNX_LEVEL_CONFIG_WIRE_BYTES];
    uint8_t dst[SSSVNX_LEVEL_CONFIG_WIRE_BYTES + 16];
    char reason[32];
    for (size_t i = 0; i < sizeof(wire); ++i) {
        wire[i] = (uint8_t)(0x40u + i);
    }
    static const size_t field_offsets[] = {
        0x00, 0x02, 0x04, 0x06, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
        0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E, 0x20, 0x22, 0x40, 0x42,
        0x4C, 0x4E, 0x50, 0x52
    };
    for (size_t i = 0; i < sizeof(field_offsets) / sizeof(field_offsets[0]); ++i) {
        put_be16(wire + field_offsets[i], (uint16_t)(0x1200u + i));
    }
    memset(dst, 0xA5, sizeof(dst));
    check(sssv_native_decode_level_dat(wire, sizeof(wire), dst,
                                       SSSVNX_LEVEL_CONFIG_WIRE_BYTES,
                                       reason, sizeof(reason)) == 0,
          "dat decode success");
    for (size_t i = 0; i < sizeof(field_offsets) / sizeof(field_offsets[0]); ++i) {
        const size_t off = field_offsets[i];
        check(get_le16(dst + off) == (uint16_t)(0x1200u + i),
              "dat defined field host order");
    }
    for (size_t i = SSSVNX_LEVEL_CONFIG_WIRE_BYTES; i < sizeof(dst); ++i) {
        check(dst[i] == 0xA5, "dat runtime field beyond 0xA0 untouched");
    }
    /* Every byte that is not a defined field must be copied verbatim. */
    for (size_t i = 0; i < sizeof(wire); ++i) {
        int defined = 0;
        for (size_t k = 0; k < sizeof(field_offsets) / sizeof(field_offsets[0]); ++k) {
            if (i == field_offsets[k] || i == field_offsets[k] + 1) {
                defined = 1;
            }
        }
        if (!defined) {
            check(dst[i] == wire[i], "dat opaque byte preserved");
        }
    }
    check(sssv_native_decode_level_dat(wire, sizeof(wire) - 1, dst,
                                       sizeof(dst), reason, sizeof(reason)) != 0,
          "dat short payload rejected");
    check(sssv_native_decode_level_dat(wire, sizeof(wire) + 1, dst,
                                       sizeof(dst), reason, sizeof(reason)) != 0,
          "dat long payload rejected");
    check(sssv_native_decode_level_dat(wire, sizeof(wire), dst,
                                       SSSVNX_LEVEL_CONFIG_WIRE_BYTES - 1,
                                       reason, sizeof(reason)) != 0,
          "dat short destination rejected");
    check(sssv_native_decode_level_dat(nullptr, sizeof(wire), dst,
                                       sizeof(dst), reason, sizeof(reason)) != 0,
          "dat null source rejected");
}

typedef struct {
    uint8_t type;
    uint8_t subtypes[24];
    int subtype_count;
    uint8_t swaps[4];
    int swap_count;
} CommandExpect;

/* Independent oracle table for all 92 command types present in the US ROM
   plus the remaining union-defined types. swap offsets are payload byte
   offsets (0,2,4,6) whose big-endian 16-bit fields become host order. */
static const CommandExpect kCommandExpect[] = {
    {0x01, {0,2,3,9,17,18,19,20,21,23}, 10, {6}, 1},
    {0x02, {0,2,3,9,17,18,19,20,21,23}, 10, {6}, 1},
    {0x03, {0,2,3,9,17,18,19,20,21,23}, 10, {6}, 1},
    {0x04, {0}, 1, {0}, 1}, {0x05, {0}, 1, {0}, 1},
    {0x06, {0}, 1, {0}, 1}, {0x08, {0}, 1, {0}, 1},
    {0x0B, {0}, 1, {0}, 1}, {0x1F, {0}, 1, {0}, 1},
    {0x20, {0}, 1, {0}, 1}, {0x21, {0}, 1, {0}, 1},
    {0x22, {0}, 1, {0}, 1}, {0x24, {0}, 1, {0}, 1},
    {0x0F, {0}, 1, {0,2,4,6}, 4}, {0x19, {0}, 1, {0,2,4,6}, 4},
    {0x1A, {0}, 1, {0,2,4,6}, 4}, {0x1B, {0}, 1, {0,2,4,6}, 4},
    {0x1C, {0}, 1, {0,2,4,6}, 4}, {0x2B, {0}, 1, {0,2,4,6}, 4},
    {0x2C, {0}, 1, {0,2,4,6}, 4}, {0x2E, {0}, 1, {0,2,4,6}, 4},
    {0x2F, {0}, 1, {0,2,4,6}, 4}, {0x31, {0}, 1, {0,2,4,6}, 4},
    {0x39, {0}, 1, {0,2,4,6}, 4}, {0x3A, {0}, 1, {0,2,4,6}, 4},
    {0x3E, {0}, 1, {0,2,4,6}, 4}, {0x3F, {0}, 1, {0,2,4,6}, 4},
    {0x40, {0}, 1, {0,2,4,6}, 4}, {0x42, {0}, 1, {0,2,4,6}, 4},
    {0x43, {0}, 1, {0,2,4,6}, 4}, {0x45, {0}, 1, {0,2,4,6}, 4},
    {0x46, {0}, 1, {0,2,4,6}, 4}, {0x4B, {0}, 1, {0,2,4,6}, 4},
    {0x4C, {0}, 1, {0,2,4,6}, 4}, {0x51, {0}, 1, {0,2,4,6}, 4},
    {0x54, {0}, 1, {0,2,4,6}, 4}, {0x56, {0}, 1, {0,2,4,6}, 4},
    {0x57, {0}, 1, {0,2,4,6}, 4}, {0x58, {0}, 1, {0,2,4,6}, 4},
    {0x5B, {0}, 1, {0,2,4,6}, 4}, {0x5C, {0}, 1, {0,2,4,6}, 4},
    {0x5E, {0}, 1, {0,2,4,6}, 4}, {0x61, {0}, 1, {0,2,4,6}, 4},
    {0x62, {0}, 1, {0,2,4,6}, 4}, {0x63, {0}, 1, {0,2,4,6}, 4},
    {0x00, {0}, 1, {0}, 0}, {0x07, {0}, 1, {0}, 0},
    {0x09, {0}, 1, {0}, 0}, {0x0A, {0}, 1, {0}, 0},
    {0x12, {0}, 1, {0}, 0}, {0x13, {0}, 1, {0}, 0},
    {0x28, {0}, 1, {0}, 0}, {0x2D, {0}, 1, {0}, 0},
    {0x30, {0}, 1, {0}, 0}, {0x37, {0}, 1, {0}, 0},
    {0x38, {0}, 1, {0}, 0}, {0x3B, {0}, 1, {0}, 0},
    {0x3C, {0}, 1, {0}, 0}, {0x41, {0}, 1, {0}, 0},
    {0x49, {0}, 1, {0}, 0}, {0x55, {0}, 1, {0}, 0},
    {0x5A, {0}, 1, {0}, 0}, {0x5D, {0}, 1, {0}, 0},
    {0x0C, {0}, 1, {4}, 1}, {0x0D, {0}, 1, {0,2,4}, 3},
    {0x0E, {0}, 1, {0}, 1}, {0x10, {0}, 1, {0}, 0},
    {0x11, {0}, 1, {2,4,6}, 3}, {0x14, {0}, 1, {0,2}, 2},
    {0x15, {0}, 1, {0}, 0}, {0x16, {0}, 1, {0}, 0},
    {0x17, {0}, 1, {0,6}, 2}, {0x18, {0}, 1, {0,6}, 2},
    {0x1D, {0}, 1, {0,2}, 2}, {0x1E, {0}, 1, {0,2,4}, 3},
    {0x23, {0}, 1, {0}, 1}, {0x25, {0}, 1, {6}, 1},
    {0x26, {0}, 1, {0,2,4}, 3}, {0x27, {0}, 1, {0}, 0},
    {0x29, {0}, 1, {0}, 1}, {0x2A, {0}, 1, {0}, 1},
    {0x32, {0}, 1, {2,4,6}, 3}, {0x33, {0}, 1, {0}, 1},
    {0x34, {0}, 1, {0}, 0}, {0x35, {0}, 1, {4}, 1},
    {0x36, {0}, 1, {0}, 1}, {0x3D, {0}, 1, {0,2,4}, 3},
    {0x44, {0}, 1, {0,2}, 2}, {0x47, {0}, 1, {0}, 1},
    {0x48, {0}, 1, {0}, 1}, {0x4A, {0}, 1, {0}, 1},
    {0x4D, {0}, 1, {0}, 0}, {0x4E, {0}, 1, {0}, 0},
    {0x4F, {0}, 1, {0}, 0}, {0x50, {0}, 1, {0}, 0},
    {0x52, {0}, 1, {0,2}, 2}, {0x53, {0}, 1, {0}, 1},
    {0x59, {0}, 1, {0}, 0}, {0x5F, {0}, 1, {0}, 0},
    {0x60, {0}, 1, {2,4,6}, 3}, {0x64, {0}, 1, {0}, 0},
    {0x65, {0}, 1, {2,4}, 2},
};

static void test_commands() {
    uint8_t wire[5000];
    uint8_t out[16660];
    uint32_t count = 0;
    char reason[32];
    uint32_t total_records = 0;
    for (size_t t = 0; t < sizeof(kCommandExpect) / sizeof(kCommandExpect[0]); ++t) {
        const CommandExpect* e = &kCommandExpect[t];
        total_records += (uint32_t)(e->type <= 3 ? e->subtype_count : 1);
    }
    check(total_records <= 1666, "command oracle fits table");
    memset(wire, 0, sizeof(wire));
    size_t pos = 2;
    for (size_t t = 0; t < sizeof(kCommandExpect) / sizeof(kCommandExpect[0]); ++t) {
        const CommandExpect* e = &kCommandExpect[t];
        const int variants = (e->type <= 3) ? e->subtype_count : 1;
        for (int v = 0; v < variants; ++v) {
            uint8_t* rec = wire + pos;
            put_be16(rec, e->type);
            for (int i = 0; i < 8; ++i) {
                rec[2 + i] = (uint8_t)(0x10 + (int)t + i * 3 + v);
            }
            if (e->type <= 3) {
                rec[2] = (uint8_t)((rec[2] & 0xC0) | (e->subtypes[v] & 0x3F));
            }
            pos += 10;
        }
    }
    put_be16(wire, (uint16_t)pos);
    memset(out, 0xCC, sizeof(out));
    check(sssv_native_decode_level_commands(wire, pos, out, sizeof(out),
                                            &count, reason, sizeof(reason)) == 0,
          "commands decode all types");
    check(count == total_records, "command count exact");
    size_t src = 2;
    size_t dst = 0;
    for (size_t t = 0; t < sizeof(kCommandExpect) / sizeof(kCommandExpect[0]); ++t) {
        const CommandExpect* e = &kCommandExpect[t];
        const int variants = (e->type <= 3) ? e->subtype_count : 1;
        for (int v = 0; v < variants; ++v) {
            uint8_t raw[10];
            uint8_t expected[10];
            memcpy(raw, wire + src, 10);
            memcpy(expected, raw, 10);
            put_le16(expected, get_be16(raw));
            for (int k = 0; k < e->swap_count; ++k) {
                const int off = 2 + e->swaps[k];
                put_le16(expected + off, get_be16(raw + off));
            }
            if (e->type <= 3) {
                const int sub = raw[2] & 0x3F;
                if (sub == 2 || sub == 3 || sub == 9 || sub == 23 ||
                    (sub >= 17 && sub <= 21)) {
                    put_le16(expected + 4, get_be16(raw + 4));
                }
                if (sub >= 17 && sub <= 21) {
                    put_le16(expected + 6, get_be16(raw + 6));
                }
            }
            check(memcmp(out + dst, expected, 10) == 0, "command conversion exact");
            src += 10;
            dst += 10;
        }
    }
    for (size_t i = total_records * 10; i < sizeof(out); ++i) {
        if (out[i] != 0xCC) {
            check(0, "command tail beyond records untouched");
            break;
        }
    }

    uint8_t small[20];
    memset(small, 0, sizeof(small));
    put_be16(small, 12);
    put_be16(small + 2, 0x00FF);
    check(sssv_native_decode_level_commands(small, 12, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "unknown command type rejected");
    put_be16(small, 1);
    check(sssv_native_decode_level_commands(small, 2, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "command byte count below header rejected");
    put_be16(small, 10);
    check(sssv_native_decode_level_commands(small, 10, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "command non-record remainder rejected");
    put_be16(small, 12);
    check(sssv_native_decode_level_commands(small, 11, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "command byte count mismatch rejected");
    uint8_t badrem[14];
    memset(badrem, 0, sizeof(badrem));
    put_be16(badrem, 14);
    check(sssv_native_decode_level_commands(badrem, 14, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "command non-record remainder rejected");
    uint8_t cap[12];
    memset(cap, 0, sizeof(cap));
    put_be16(cap, 12); put_be16(cap + 2, 0);
    check(sssv_native_decode_level_commands(cap, 12, cap, 9, &count,
                                            reason, sizeof(reason)) != 0,
          "command destination capacity rejected");
    check(sssv_native_decode_level_commands(nullptr, 12, out, sizeof(out),
                                            &count, reason, sizeof(reason)) != 0,
          "command null source rejected");
}

static void test_counted_records() {
    uint8_t buf[256];
    uint32_t count = 0;
    char reason[32];

    /* .cob: 2 records * 22, swap bytes 0..19, preserve 20..21 */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 2);
    for (int r = 0; r < 2; ++r) {
        for (int i = 0; i < 22; ++i) {
            buf[2 + r * 22 + i] = (uint8_t)(0x20 + r * 22 + i);
        }
    }
    uint8_t cob_before[46];
    memcpy(cob_before, buf, 46);
    check(sssv_native_decode_level_cob(buf, 46, &count, reason, sizeof(reason)) == 0,
          "cob decode");
    check(get_le16(buf) == 2 && count == 2, "cob count");
    for (int r = 0; r < 2; ++r) {
        for (int off = 0; off < 20; off += 2) {
            check(get_le16(buf + 2 + r * 22 + off) ==
                      (uint16_t)((cob_before[2 + r * 22 + off] << 8) |
                                 cob_before[2 + r * 22 + off + 1]),
                  "cob field order");
        }
        check(buf[2 + r * 22 + 20] == cob_before[2 + r * 22 + 20] &&
              buf[2 + r * 22 + 21] == cob_before[2 + r * 22 + 21],
              "cob trailing bytes preserved");
    }
    check(sssv_native_decode_level_cob(buf, 44, &count, reason, sizeof(reason)) != 0,
          "cob truncated rejected");
    check(sssv_native_decode_level_cob(buf, 45, &count, reason, sizeof(reason)) != 0,
          "cob partial record rejected");

    /* .can */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 1);
    for (int i = 0; i < 16; ++i) buf[2 + i] = (uint8_t)(0x70 + i);
    check(sssv_native_decode_level_can(buf, 18, &count, reason, sizeof(reason)) == 0,
          "can decode");
    check(count == 1 && get_le16(buf + 2) == (0x70u << 8 | 0x71u) &&
          get_le16(buf + 16) == (0x7Eu << 8 | 0x7Fu), "can fields");
    /* .joi */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 1);
    buf[2] = 0x12; buf[3] = 0x34; buf[4] = 0x56; buf[5] = 0x78;
    buf[6] = 0x9A; buf[7] = 0xBC;
    check(sssv_native_decode_level_joi(buf, 8, &count, reason, sizeof(reason)) == 0,
          "joi decode");
    check(count == 1 && get_le16(buf + 2) == 0x1234 &&
          get_le16(buf + 4) == 0x5678 && get_le16(buf + 6) == 0x9ABC,
          "joi fields");
    /* .cha */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 1);
    for (int i = 0; i < 26; ++i) buf[2 + i] = (uint8_t)(0x90 + i);
    check(sssv_native_decode_level_cha(buf, 28, &count, reason, sizeof(reason)) == 0,
          "cha decode");
    check(count == 1 && get_le16(buf + 2) == 0x9091 &&
          get_le16(buf + 24) == (uint16_t)((0x90 + 22) << 8 | (0x90 + 23)) &&
          buf[26] == (uint8_t)(0x90 + 24) && buf[27] == (uint8_t)(0x90 + 25),
          "cha fields and trailing bytes");
    check(sssv_native_decode_level_cha(buf, 27, &count, reason, sizeof(reason)) != 0,
          "cha truncated rejected");
    check(sssv_native_decode_level_can(nullptr, 18, &count, reason, sizeof(reason)) != 0,
          "can null rejected");

    /* .rng */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 2);
    for (int i = 0; i < 16; ++i) buf[2 + i] = (uint8_t)(0x30 + i);
    uint8_t rng_before[18];
    memcpy(rng_before, buf, 18);
    check(sssv_native_decode_level_rng(buf, 18, &count, reason, sizeof(reason)) == 0,
          "rng decode");
    check(count == 2 && get_le16(buf) == 2 &&
          buf[2] == rng_before[2] && buf[3] == rng_before[3] &&
          get_le16(buf + 2 + 6) == (uint16_t)((rng_before[2 + 6] << 8) | rng_before[2 + 7]) &&
          get_le16(buf + 2 + 8 + 6) == (uint16_t)((rng_before[2 + 8 + 6] << 8) | rng_before[2 + 8 + 7]),
          "rng fields only alignment swapped");
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 65);
    check(sssv_native_decode_level_rng(buf, 2 + 65 * 8, &count, reason, sizeof(reason)) != 0,
          "rng count above 64 rejected");
    check(sssv_native_decode_level_rng(buf, 2, &count, reason, sizeof(reason)) != 0,
          "rng truncated rejected");
}

static void test_paf() {
    uint8_t buf[1300];
    uint32_t count = 0, used = 0;
    char reason[32];
    /* two paths: lengths 2 and 3 -> used = 1+6 + 1+9 = 17; total 19, odd pad 1 -> 20 */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 2);
    size_t p = 2;
    buf[p++] = 2;
    for (int i = 0; i < 6; ++i) buf[p++] = (uint8_t)(0x10 + i);
    buf[p++] = 3;
    for (int i = 0; i < 9; ++i) buf[p++] = (uint8_t)(0x30 + i);
    check(p == 19, "paf fixture length before pad");
    buf[p++] = 0;
    check(sssv_native_decode_level_paf(buf, p, &count, &used,
                                       reason, sizeof(reason)) == 0,
          "paf decode padded");
    check(count == 2 && used == 17 && get_le16(buf) == 2, "paf count/used");
    check(buf[2] == 2 && buf[9] == 3, "paf records raw");

    /* even total length: one path length 1 -> used 4; total 6 even */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 1);
    buf[2] = 1; buf[3] = 0xAA; buf[4] = 0xBB; buf[5] = 0xCC;
    check(sssv_native_decode_level_paf(buf, 6, &count, &used,
                                       reason, sizeof(reason)) == 0,
          "paf decode even");
    /* capacity > 1100: two paths of length 200 -> used=1202, total 1204 */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 2);
    buf[2] = 200; buf[603] = 200;
    check(sssv_native_decode_level_paf(buf, 1204, &count, &used,
                                       reason, sizeof(reason)) != 0 &&
          strcmp(reason, "paf-capacity") == 0,
          "paf used capacity rejected");
    check(count == 1 && used == 4, "paf even used");

    /* zero paths */
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 0);
    check(sssv_native_decode_level_paf(buf, 2, &count, &used,
                                       reason, sizeof(reason)) == 0,
          "paf zero paths");
    check(count == 0 && used == 0 && get_le16(buf) == 0, "paf zero fields");

    uint8_t bad[300];
    memset(bad, 0, sizeof(bad));
    put_be16(bad, 65);
    check(sssv_native_decode_level_paf(bad, 2, &count, &used,
                                       reason, sizeof(reason)) != 0,
          "paf count above 64 rejected");
    put_be16(bad, 1); bad[2] = 2; bad[3] = 1; /* missing bytes */
    check(sssv_native_decode_level_paf(bad, 4, &count, &used,
                                       reason, sizeof(reason)) != 0,
          "paf truncated record rejected");
    memset(bad, 0, sizeof(bad));
    put_be16(bad, 1); bad[2] = 1; bad[3] = 1; bad[4] = 2; bad[5] = 3; bad[6] = 1;
    check(sssv_native_decode_level_paf(bad, 7, &count, &used,
                                       reason, sizeof(reason)) != 0,
          "paf nonzero pad rejected");
    check(sssv_native_decode_level_paf(bad, 5, &count, &used,
                                       reason, sizeof(reason)) != 0,
          "paf wrong total rejected");
    check(sssv_native_decode_level_paf(nullptr, 2, &count, &used,
                                       reason, sizeof(reason)) != 0,
          "paf null rejected");
}

static void test_geo() {
    uint8_t geo[24 * 52 + 4];
    char reason[32];
    uint32_t faces = 0;
    memset(geo, 0, sizeof(geo));
    for (int i = 0; i < 24; ++i) {
        uint8_t* rec = geo + i * 52;
        put_be16(rec, (uint16_t)(0x0002 | 0x0100 | i));
        for (int k = 0; k < 4; ++k) {
            uint8_t* v = rec + 4 + k * 12;
            put_be16(v + 0, (uint16_t)(0x1000 + i * 16 + k));
            put_be16(v + 2, (uint16_t)(0x2000 + i * 16 + k));
            v[4] = 1; v[5] = 2; v[6] = 3; v[7] = 4;
            put_be16(v + 8, (uint16_t)(0x3000 + i * 16 + k));
            v[10] = 5; v[11] = 6;
        }
    }
    uint8_t before[24 * 52];
    memcpy(before, geo, sizeof(before));
    check(sssv_native_decode_level_geo(geo, sizeof(geo), &faces,
                                       reason, sizeof(reason)) == 0,
          "geo decode");
    check(faces == 24, "geo face count");
    for (int i = 0; i < 24; ++i) {
        uint8_t* rec = geo + i * 52;
        check(get_le16(rec) == (uint16_t)(0x0002 | 0x0100 | i),
              "geo flags host order");
        for (int k = 0; k < 4; ++k) {
            uint8_t* v = rec + 4 + k * 12;
            const uint8_t* b = before + i * 52 + 4 + k * 12;
            check(get_le16(v + 0) == (uint16_t)((b[0] << 8) | b[1]) &&
                  get_le16(v + 2) == (uint16_t)((b[2] << 8) | b[3]) &&
                  get_le16(v + 8) == (uint16_t)((b[8] << 8) | b[9]) &&
                  v[4] == b[4] && v[11] == b[11],
                  "geo vertex fields host order/opaque preserved");
        }
    }
    memcpy(geo, before, sizeof(before));
    memset(geo + sizeof(before), 0, 4);
    check(sssv_native_decode_level_geo(geo, sizeof(geo) - 1, &faces,
                                       reason, sizeof(reason)) != 0 &&
          strcmp(reason, "geo-tail") == 0,
          "geo truncated tail rejected");
    memcpy(geo, before, sizeof(before));
    memset(geo + sizeof(before), 0, 4);
    geo[sizeof(before) + 3] = 1;
    check(sssv_native_decode_level_geo(geo, sizeof(geo), &faces,
                                       reason, sizeof(reason)) != 0 &&
          strcmp(reason, "geo-tail") == 0,
          "geo nonzero tail rejected");
    memcpy(geo, before, sizeof(before));
    memset(geo + sizeof(before), 0, 4);
    check(sssv_native_decode_level_geo(geo, 24 * 52, &faces,
                                       reason, sizeof(reason)) != 0 &&
          strcmp(reason, "geo-tail") == 0,
          "geo missing 4-byte tail rejected");
    /* no cell-end flags: runs out before 24 cells */
    memset(geo, 0, sizeof(geo));
    check(sssv_native_decode_level_geo(geo, sizeof(before), &faces,
                                       reason, sizeof(reason)) != 0 &&
          strcmp(reason, "geo-truncated") == 0,
          "geo missing cell ends rejected");
    check(sssv_native_decode_level_geo(nullptr, sizeof(geo), &faces,
                                       reason, sizeof(reason)) != 0,
          "geo null rejected");
    static uint8_t huge_geo[(SSSVNX_LEVEL_GEO_MAX_FACES + 1) * 52 + 4];
    memset(huge_geo, 0, sizeof(huge_geo));
    check(sssv_native_decode_level_geo(huge_geo, sizeof(huge_geo),
                                       &faces, reason, sizeof(reason)) != 0,
          "geo face count above verified maximum rejected");
}

static void test_cam() {
    uint8_t cam[2 + 2 * 8 + 2 * 20];
    uint32_t count = 0;
    char reason[32];
    memset(cam, 0, sizeof(cam));
    put_be16(cam, 2);
    for (int i = 0; i < 16; ++i) cam[2 + i] = (uint8_t)(0x40 + i);
    size_t b = 2 + 16;
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 20; ++j) cam[b + i * 20 + j] = (uint8_t)(0x80 + i * 20 + j);
    }
    uint8_t before[sizeof(cam)];
    memcpy(before, cam, sizeof(cam));
    check(sssv_native_decode_level_cam(cam, sizeof(cam), &count,
                                       reason, sizeof(reason)) == 0,
          "cam decode");
    check(count == 2 && get_le16(cam) == 2, "cam count");
    check(memcmp(cam + 2, before + 2, 16) == 0, "cam struct105 bytes unchanged");
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 4; ++j) {
            check(cam[b + i * 20 + j] == before[b + i * 20 + j],
                  "cam struct074 pad bytes preserved");
        }
        for (int off = 4; off < 20; off += 2) {
            check(get_le16(cam + b + i * 20 + off) ==
                      (uint16_t)((before[b + i * 20 + off] << 8) |
                                 before[b + i * 20 + off + 1]),
                  "cam struct074 field order");
        }
    }
    memset(cam, 0, sizeof(cam));
    put_be16(cam, 129);
    check(sssv_native_decode_level_cam(cam, 2, &count, reason, sizeof(reason)) != 0,
          "cam count above 128 rejected");
    check(sssv_native_decode_level_cam(cam, 2 + 128 * 28, &count, reason,
                                       sizeof(reason)) != 0,
          "cam wrong length rejected");
    check(sssv_native_decode_level_cam(nullptr, sizeof(cam), &count,
                                       reason, sizeof(reason)) != 0,
          "cam null rejected");
}

static void test_type14_15() {
    uint8_t buf[2048];
    char reason[32];
    for (size_t i = 0; i < sizeof(buf); ++i) buf[i] = (uint8_t)i;
    uint8_t before[sizeof(buf)];
    memcpy(before, buf, sizeof(buf));
    check(sssv_native_decode_level_type14(buf, sizeof(buf),
                                          reason, sizeof(reason)) == 0,
          "type14 decode");
    for (size_t i = 0; i < sizeof(buf); i += 4) {
        check(get_le32(buf + i) ==
                  (((uint32_t)before[i] << 24) | ((uint32_t)before[i + 1] << 16) |
                   ((uint32_t)before[i + 2] << 8) | (uint32_t)before[i + 3]),
              "type14 word swapped");
    }
    check(sssv_native_decode_level_type14(buf, 2047, reason, sizeof(reason)) != 0,
          "type14 short rejected");
    check(sssv_native_decode_level_type14(nullptr, sizeof(buf), reason,
                                          sizeof(reason)) != 0,
          "type14 null rejected");

    memset(buf, 0, sizeof(buf));
    uint32_t count = 0;
    put_be16(buf, 2);
    for (int i = 0; i < 16; ++i) buf[2 + i] = (uint8_t)(0xA0 + i);
    check(sssv_native_decode_level_type15(buf, 18, &count,
                                          reason, sizeof(reason)) == 0,
          "type15 decode");
    check(count == 2 && get_le16(buf) == 2 && buf[2] == 0xA0 && buf[17] == 0xAF,
          "type15 count and opaque bytes");
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 65);
    check(sssv_native_decode_level_type15(buf, 2 + 65 * 8, &count,
                                          reason, sizeof(reason)) != 0,
          "type15 count above 64 rejected");
    memset(buf, 0, sizeof(buf));
    put_be16(buf, 1);
    check(sssv_native_decode_level_type15(buf, 9, &count,
                                          reason, sizeof(reason)) != 0,
          "type15 wrong length rejected");
    check(sssv_native_decode_level_type15(nullptr, 18, &count,
                                          reason, sizeof(reason)) != 0,
          "type15 null rejected");
}

static void test_plans_and_spans() {
    SssvLevelTexturePlan plan;
    char reason[32];
    for (int bank = 0; bank <= 5; ++bank) {
        const int max_level = (bank == 0 || bank >= 4) ? 11 : 10;
        for (int level = 1; level <= max_level; ++level) {
            check(sssv_native_level_texture_plan(bank, level, &plan,
                                                 reason, sizeof(reason)) == 0,
                  "valid texture plan");
            const int expected_lut = (bank >= 4) ? 0 : bank;
            const int expected_tex = (bank >= 4) ? 5 : bank;
            const int expected_regular = (bank >= 4) ? 0 : bank;
            check(plan.lut_bank == expected_lut &&
                  plan.biome_mipmap_bank == expected_tex &&
                  plan.biome_ia16_pair == (uint32_t)expected_tex &&
                  plan.biome_regular_bank == expected_regular &&
                  plan.level_index == level - 1,
                  "texture plan remap");
            check(plan.level_mipmap_pair >= 0u && plan.level_mipmap_pair < 41u &&
                  plan.level_regular_pair < 41u && plan.level_objects_pair < 41u,
                  "texture plan pair range");
        }
        check(sssv_native_level_texture_plan(bank, max_level + 1, &plan,
                                             reason, sizeof(reason)) != 0,
              "texture plan level above bank range rejected");
    }
    check(sssv_native_level_texture_plan(-1, 1, &plan, reason, sizeof(reason)) != 0,
          "texture plan negative bank rejected");
    check(sssv_native_level_texture_plan(6, 1, &plan, reason, sizeof(reason)) != 0,
          "texture plan bank above 5 rejected");
    check(sssv_native_level_texture_plan(0, 0, &plan, reason, sizeof(reason)) != 0,
          "texture plan level zero rejected");
    check(sssv_native_level_texture_plan(0, 1, nullptr, reason, sizeof(reason)) != 0,
          "texture plan null rejected");
    check(sssv_native_level_texture_plan(2, 10, &plan, reason, sizeof(reason)) == 0 &&
          plan.lut_bank == 2 && plan.level_index == 9 &&
          plan.level_mipmap_pair == 30 && plan.level_regular_pair == 40 &&
          plan.level_objects_pair == 40,
          "bank 2 swapped regular/object base");
    check(sssv_native_level_texture_plan(3, 2, &plan, reason, sizeof(reason)) == 0 &&
          plan.lut_bank == 3 && plan.level_index == 1 &&
          plan.level_mipmap_pair == 32 && plan.level_regular_pair == 22 &&
          plan.level_objects_pair == 22,
          "bank 3 LUT bases");
    check(SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET == 0u &&
          SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET == 20u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET == 32u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET == 40u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET ==
              (40u * SSSVNX_LEVEL_BA16_SLOT + 5u * SSSVNX_LEVEL_BA8_SLOT) &&
          SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_BYTES == 21u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_BYTES == 12u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_BIOME_IA16_BYTES == 8u * SSSVNX_LEVEL_BA16_SLOT &&
          SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_BYTES == 5u * SSSVNX_LEVEL_BA8_SLOT &&
          SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_BYTES == 10u * SSSVNX_LEVEL_BA8_SLOT,
          "texture region offset/capacity constants");

    uint32_t bytes = 0;
    const void* base = (const void*)(uintptr_t)0x1000;
    const void* exact = (const void*)(uintptr_t)(0x1000u + 0x9C40u);
    const void* over = (const void*)(uintptr_t)(0x1000u + 0x9C41u);
    const void* empty = (const void*)(uintptr_t)0x1000u;
    const void* below = (const void*)(uintptr_t)0x0F00u;
    check(sssv_native_level_span_valid(base, exact, 0x9C40, &bytes, reason,
                                       sizeof(reason)) == 0 && bytes == 0x9C40,
          "span exact capacity");
    check(sssv_native_level_span_valid(base, over, 0x9C40, &bytes, reason,
                                       sizeof(reason)) != 0,
          "span above capacity rejected");
    check(sssv_native_level_span_valid(base, empty, 0x9C40, &bytes, reason,
                                       sizeof(reason)) != 0,
          "span empty rejected");
    check(sssv_native_level_span_valid(base, below, 0x9C40, &bytes, reason,
                                       sizeof(reason)) != 0,
          "span reversed rejected");
    check(sssv_native_level_span_valid(nullptr, base, 0x9C40, &bytes, reason,
                                       sizeof(reason)) != 0,
          "span null rejected");
}

static void test_validators() {
    char reason[32];
    check(sssv_native_validate_level_mat(3072, 3072, reason, sizeof(reason)) == 0,
          "mat valid");
    check(sssv_native_validate_level_mat(3071, 3072, reason, sizeof(reason)) != 0,
          "mat short rejected");
    check(sssv_native_validate_level_mat(3072, 3071, reason, sizeof(reason)) != 0,
          "mat capacity rejected");
    check(sssv_native_validate_level_map(50440, 50440, reason, sizeof(reason)) == 0,
          "map valid");
    check(sssv_native_validate_level_map(50439, 50440, reason, sizeof(reason)) != 0,
          "map short rejected");
    check(sssv_native_validate_level_map(50440, 50439, reason, sizeof(reason)) != 0,
          "map capacity rejected");
}

int main() {
    test_chunk_info();
    test_dat_decode();
    test_commands();
    test_counted_records();
    test_paf();
    test_geo();
    test_cam();
    test_type14_15();
    test_plans_and_spans();
    test_validators();
    printf("RESULT %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
