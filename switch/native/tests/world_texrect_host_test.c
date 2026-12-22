#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sssvnx_world_texrect.h"

static int g_checks;
static int g_failures;

static void check(int condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static void test_in_range_uses_standard_texrect(void) {
    Gfx packets[4];
    memset(packets, 0xCC, sizeof(packets));
    Gfx* dl = packets;
    sssvnx_world_texrect(&dl, 12, 34, 1234, 567, 3,
                         0x1234, 0x5678, 0x9ABC, 0xDEF0);
    check(dl == packets + 3, "in-range path advances cursor by three packets");
    check(packets[0].words.w0 == ((0xE4u << 24) | (1234u << 12) | 567u),
          "in-range TEXRECT encodes 12-bit xh/yh");
    check(packets[0].words.w1 == ((3u << 24) | (12u << 12) | 34u),
          "in-range TEXRECT encodes tile and xl/yl");
    check(packets[1].words.w0 == (0xB4u << 24) &&
              packets[1].words.w1 == 0x12345678u,
          "in-range G_RDPHALF_1 carries S/T");
    check(packets[2].words.w0 == (0xB3u << 24) &&
              packets[2].words.w1 == 0x9ABCDEF0u,
          "in-range G_RDPHALF_2 carries derivatives");
    check(packets[3].words.w0 == 0xCCCCCCCCu &&
              packets[3].words.w1 == 0xCCCCCCCCu,
          "in-range path does not overrun the cursor");
}

static void test_negative_coords_use_wide_texrect(void) {
    Gfx packets[4];
    memset(packets, 0xCC, sizeof(packets));
    Gfx* dl = packets;
    sssvnx_world_texrect(&dl, -170, -20, 1450, 950, 5,
                         -1, -2, -3, 4);
    check(dl == packets + 3, "wide path advances cursor by three packets");
    check(packets[0].words.w0 == ((0x37u << 24) | 1450u),
          "wide packet 0 carries opcode 0x37 and unsigned xh");
    check(packets[0].words.w1 == 950u, "wide packet 0 carries yh");
    check(packets[1].words.w0 == ((5u << 24) | 0x00FFFF56u),
          "wide packet 1 carries tile and sign-extended 24-bit xl");
    check(packets[1].words.w1 == 0x00FFFFECu,
          "wide packet 1 carries sign-extended 24-bit yl");
    check(packets[2].words.w0 == 0xFFFFFFFEu &&
              packets[2].words.w1 == 0xFFFD0004u,
          "wide packet 2 carries signed S/T and derivatives");
    check(packets[3].words.w0 == 0xCCCCCCCCu &&
              packets[3].words.w1 == 0xCCCCCCCCu,
          "wide path does not overrun the cursor");
}

static void test_out_of_12bit_and_s24_clamp(void) {
    Gfx packets[4];
    Gfx* dl = packets;
    sssvnx_world_texrect(&dl, 0, 1, 5000, 2, 7,
                         0, 0, 0x400, 0x400);
    check(dl == packets + 3, "high-coordinate path advances cursor by three");
    check(packets[0].words.w0 == ((0x37u << 24) | 5000u) &&
              packets[0].words.w1 == 2u,
          "coordinates above 4095 stay 24-bit instead of wrapping");
    check(packets[1].words.w0 == ((7u << 24) | 0u) &&
              packets[1].words.w1 == 1u,
          "high-coordinate path preserves low coords and tile");

    dl = packets;
    sssvnx_world_texrect(&dl, -9000000, 0, 9000000, 100, 1, 0, 0, 0, 0);
    check(dl == packets + 3, "clamped wide path advances cursor by three");
    check(packets[0].words.w0 == ((0x37u << 24) | 0x7FFFFFu),
          "positive coordinate clamps to signed 24-bit max");
    check(packets[1].words.w0 == ((1u << 24) | 0x800000u),
          "negative coordinate clamps to signed 24-bit min");
}

int main(void) {
    test_in_range_uses_standard_texrect();
    test_negative_coords_use_wide_texrect();
    test_out_of_12bit_and_s24_clamp();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
