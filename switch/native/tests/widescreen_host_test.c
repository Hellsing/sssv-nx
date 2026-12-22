#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "sssvnx_widescreen.h"

static int g_checks;
static int g_failures;

static void check(int condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static void check_near(float actual, float expected, const char* what) {
    if (fabsf(actual - expected) > 0.02f) {
        ++g_checks;
        ++g_failures;
        printf("FAIL: %s actual=%f expected=%f\n", what,
               (double)actual, (double)expected);
    } else {
        ++g_checks;
    }
}

static SssvWidescreenSurface surface(float vp_center, float vp_width,
                                     float sc_l, float sc_r,
                                     float out_w, float out_h, float adj) {
    SssvWidescreenSurface s;
    s.valid = 1;
    s.viewport_center_x = vp_center;
    s.viewport_width = vp_width;
    s.scissor_left_x = sc_l;
    s.scissor_right_x = sc_r;
    s.output_width = out_w;
    s.output_height = out_h;
    s.adj_x = adj;
    return s;
}

static void test_304_16_9(void) {
    SssvWidescreenSurface s = surface(608.0f, 1216.0f, 32.0f, 1184.0f,
                                      1280.0f, 720.0f, 0.75f);
    float lo3, hi3, lo2, hi2;
    sssv_widescreen_compute_bounds(&s, 304, &lo3, &hi3, &lo2, &hi2);
    check_near(lo3, -160.0f, "304 16:9 3D min");
    check_near(hi3, 1376.0f, "304 16:9 3D max");
    check_near(lo2, -170.6667f, "304 16:9 2D min");
    check_near(hi2, 1365.3333f, "304 16:9 2D max");
}

static void test_320_16_9(void) {
    SssvWidescreenSurface s = surface(640.0f, 1280.0f, 32.0f, 1248.0f,
                                      1280.0f, 720.0f, 0.75f);
    float lo3, hi3, lo2, hi2;
    sssv_widescreen_compute_bounds(&s, 320, &lo3, &hi3, &lo2, &hi2);
    check_near(lo3, -170.6667f, "320 16:9 3D min");
    check_near(hi3, 1450.6667f, "320 16:9 3D max");
    check_near(lo2, -170.6667f, "320 16:9 2D min");
    check_near(hi2, 1450.6667f, "320 16:9 2D max");
}

static void test_4_3_never_narrows(void) {
    SssvWidescreenSurface s = surface(456.0f, 912.0f, 24.0f, 888.0f,
                                      960.0f, 720.0f, 1.0f);
    float lo3, hi3, lo2, hi2;
    sssv_widescreen_compute_bounds(&s, 304, &lo3, &hi3, &lo2, &hi2);
    check_near(lo3, 0.0f, "4:3 3D min keeps original interval");
    check_near(hi3, 1216.0f, "4:3 3D max keeps original interval");
    check_near(lo2, 0.0f, "4:3 2D min keeps original interval");
    check_near(hi2, 1216.0f, "4:3 2D max keeps original interval");
}

static void test_bounded_original_framing(void) {
    /* 320-wide canvas, scissor compressed through AdjX to [184,1096] at
       1280x720: the original [0,1280] interval is fully visible. */
    SssvWidescreenSurface s = surface(640.0f, 1280.0f, 184.0f, 1096.0f,
                                      1280.0f, 720.0f, 0.75f);
    float lo3, hi3, lo2, hi2;
    sssv_widescreen_compute_bounds(&s, 320, &lo3, &hi3, &lo2, &hi2);
    check_near(lo3, 0.0f, "bounded original 3D min");
    check_near(hi3, 1280.0f, "bounded original 3D max");
    check_near(lo2, 0.0f, "bounded original 2D min");
    check_near(hi2, 1280.0f, "bounded original 2D max");
}

static void test_mismatched_snapshot_falls_back(void) {
    SssvWidescreenSurface s = surface(640.0f, 1280.0f, 32.0f, 1248.0f,
                                      1280.0f, 720.0f, 0.75f);
    float lo3, hi3, lo2, hi2;
    sssv_widescreen_compute_bounds(&s, 304, &lo3, &hi3, &lo2, &hi2);
    check_near(lo3, 0.0f, "mismatched surface 3D min fallback");
    check_near(hi3, 1216.0f, "mismatched surface 3D max fallback");
    check_near(lo2, 0.0f, "mismatched surface 2D min fallback");
    check_near(hi2, 1216.0f, "mismatched surface 2D max fallback");
}

static void test_global_snapshot(void) {
    SssvWidescreenSurface s = surface(608.0f, 1216.0f, 32.0f, 1184.0f,
                                      1280.0f, 720.0f, 0.75f);
    float lo, hi;
    sssv_native_widescreen_reset();
    sssv_native_widescreen_visible_x(304, &lo, &hi);
    check_near(lo, 0.0f, "reset 3D min fallback");
    check_near(hi, 1216.0f, "reset 3D max fallback");
    sssv_native_widescreen_publish_surface(&s);
    sssv_native_widescreen_visible_x(304, &lo, &hi);
    check_near(lo, -160.0f, "published 3D min");
    check_near(hi, 1376.0f, "published 3D max");
    sssv_native_widescreen_visible_2d_x(304, &lo, &hi);
    check_near(lo, -170.6667f, "published 2D min");
    check_near(hi, 1365.3333f, "published 2D max");
    sssv_native_widescreen_reset();
}

static void test_level_classification(void) {
    check(!sssv_widescreen_bounded_original_level(1), "level 1 interactive");
    check(!sssv_widescreen_bounded_original_level(31), "level 31 interactive");
    check(!sssv_widescreen_bounded_original_level(32), "level 32 interactive");
    check(sssv_widescreen_bounded_original_level(0), "level 0 bounded");
    check(sssv_widescreen_bounded_original_level(35), "credits bounded");
    check(sssv_widescreen_bounded_original_level(36), "DMA intro bounded");
}

int main(void) {
    test_304_16_9();
    test_320_16_9();
    test_4_3_never_narrows();
    test_bounded_original_framing();
    test_mismatched_snapshot_falls_back();
    test_global_snapshot();
    test_level_classification();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
