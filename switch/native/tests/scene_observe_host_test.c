/*
 * Host test for the production read-only scene observation module.
 *
 * The module is compiled with the real switch/native/src/scene_observe.c and
 * the shared compat header. The test covers the producer -> task correlation
 * table (keyed by the game framebuffer pointer), the per-source field
 * roundtrip, begin_frame invalidation, and the edge-triggered presentation
 * line format.
 *
 * Build/run through build_scene_observe_host_test.py (WSL GCC ASan/UBSan).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sssvnx_scene_observe.h"

static int g_checks = 0;
static int g_failures = 0;

static void check(int condition, const char* name) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL %s\n", name);
    }
}

static SssvSceneSnapshot make_overlay1(unsigned int state) {
    SssvSceneSnapshot s;
    memset(&s, 0, sizeof(s));
    s.valid = 1u;
    s.source = SSSV_SCENE_SOURCE_OVERLAY1;
    s.scene_state = state;
    s.overlay_state = 1u;
    s.controller_connected = 1u;
    s.press_window = (state == 3u) ? 1u : 0u;
    s.press_drawn = (state == 3u) ? 1u : 0u;
    return s;
}

static int format_line(const SssvSceneSnapshot* s, uint32_t seq, uint32_t frame,
                       char* out, size_t cap) {
    return sssv_native_scene_format_presented(s, seq, frame, out, cap);
}

int main(void) {
    static const char kInvalidLine[] =
        "SSSV_NATIVE_SCENE_PRESENTED frame=16 seq=15 src=0 state=0 "
        "overlay_state=0 ctrl=0 tcnt=0 pwin=0 pdrawn=0 spin=0 nidx=0 timer=0 "
        "level=0 overlay_id=0 progress=0 input_mode=0 attract=0 camui=0 "
        "menu0=0 init=0 c0426=0";
    static const char kOverlay1Line[] =
        "SSSV_NATIVE_SCENE_PRESENTED frame=15 seq=14 src=1 state=2 "
        "overlay_state=1 ctrl=1 tcnt=0 pwin=0 pdrawn=0 spin=0 nidx=7 timer=120 "
        "level=0 overlay_id=0 progress=0 input_mode=0 attract=0 camui=0 "
        "menu0=0 init=0 c0426=0";
    const void* fb_a = (const void*)(uintptr_t)0x11110000u;
    const void* fb_b = (const void*)(uintptr_t)0x22220000u;
    SssvSceneSnapshot out;
    char line[512];
    int rc;

    sssv_native_scene_reset_emitter();
    check(sssv_native_scene_lookup(fb_a, &out) == 0, "lookup empty A");
    check(sssv_native_scene_lookup(fb_b, &out) == 0, "lookup empty B");

    /* Producer publishes overlay1 snapshot keyed by framebuffer. */
    sssv_native_scene_begin_frame(fb_a);
    sssv_native_scene_observe_overlay1(fb_a, 2u, 1u, 1u, 0u, 0u, 0u, 0u, 7u, 120u);
    rc = sssv_native_scene_lookup(fb_a, &out);
    check(rc == 1, "lookup A present");
    check(out.valid == 1u && out.source == SSSV_SCENE_SOURCE_OVERLAY1,
          "lookup A source");
    check(out.scene_state == 2u && out.overlay_state == 1u &&
              out.controller_connected == 1u &&
              out.newscaster_index == 7u && out.scene_timer == 120u,
          "lookup A fields");
    check(out.level == 0u && out.overlay_id == 0u && out.title_counter == 0u,
          "lookup A overlay2 fields zero");
    check(sssv_native_scene_lookup(fb_b, &out) == 0, "lookup B still empty");

    rc = format_line(&out, 14u, 15u, line, sizeof(line));
    check(rc == 1, "format overlay1 return");
    check(strcmp(line, kOverlay1Line) == 0, "format overlay1 exact");
    if (strcmp(line, kOverlay1Line) != 0) {
        printf("GOT  %s\nWANT %s\n", line, kOverlay1Line);
    }

    /* Second frame context is independent. */
    sssv_native_scene_begin_frame(fb_b);
    sssv_native_scene_observe_overlay2(fb_b, 36u, 2u, 0u, 0x80u, 1u, 10u, 0u,
                                       0u, 0u, 0u);
    rc = sssv_native_scene_lookup(fb_b, &out);
    check(rc == 1 && out.valid == 1u &&
              out.source == SSSV_SCENE_SOURCE_OVERLAY2,
          "lookup B overlay2 source");
    check(out.level == 36u && out.overlay_state == 2u && out.overlay_id == 0u &&
              out.level_progress == 0x80u && out.input_mode == 1u &&
              out.attract_state == 10u,
          "lookup B overlay2 fields");
    check(out.scene_state == 0u && out.controller_connected == 0u,
          "lookup B overlay1 fields zero");
    check(sssv_native_scene_lookup(fb_a, &out) == 1 && out.scene_state == 2u,
          "lookup A unchanged by B");

    /* begin_frame invalidates only its own key before dispatch. */
    sssv_native_scene_begin_frame(fb_a);
    check(sssv_native_scene_lookup(fb_a, &out) == 0,
          "begin_frame invalidates A");
    check(sssv_native_scene_lookup(fb_b, &out) == 1 && out.level == 36u,
          "begin_frame leaves B");

    /* Edge-triggered emission: first valid, then only on semantic changes. */
    sssv_native_scene_reset_emitter();
    {
        SssvSceneSnapshot s = make_overlay1(5u);
        s.scene_timer = 1u;
        s.newscaster_index = 0u;
        check(sssv_native_scene_should_emit(&s) == 1, "emit first state5");
        check(sssv_native_scene_should_emit(&s) == 0, "dedup identical state5");
        s.scene_timer = 2u;
        s.newscaster_index = 9u;
        s.level_progress = 123u; /* metadata only */
        check(sssv_native_scene_should_emit(&s) == 0,
              "metadata does not re-emit");
        s.scene_state = 3u;
        s.title_counter = 0u;
        s.press_window = 1u;
        s.press_drawn = 1u;
        check(sssv_native_scene_should_emit(&s) == 1, "emit title entry");
        s.title_counter = 100u;
        check(sssv_native_scene_should_emit(&s) == 0, "title counter no emit");
        s.title_counter = 1800u;
        s.press_window = 0u;
        s.press_drawn = 0u;
        check(sssv_native_scene_should_emit(&s) == 1,
              "emit press window close");
        s.controller_connected = 0u;
        check(sssv_native_scene_should_emit(&s) == 1,
              "emit controller change");
        s.logo_spin = 1u;
        check(sssv_native_scene_should_emit(&s) == 1, "emit spin change");
        s.logo_spin = 0u;
        s.scene_state = 6u;
        s.press_window = 0u;
        s.press_drawn = 0u;
        check(sssv_native_scene_should_emit(&s) == 1, "emit state change");
        {
            SssvSceneSnapshot o = make_overlay1(2u);
            memset(&o, 0, sizeof(o));
            o.valid = 1u;
            o.source = SSSV_SCENE_SOURCE_OVERLAY2;
            o.level = 36u;
            o.overlay_state = 2u;
            o.overlay_id = 0u;
            check(sssv_native_scene_should_emit(&o) == 1,
                  "emit overlay2 entry");
            o.level_progress = 0x1234u;
            o.input_mode = 2u;
            check(sssv_native_scene_should_emit(&o) == 0,
                  "overlay2 metadata no emit");
            o.overlay_state = 3u;
            check(sssv_native_scene_should_emit(&o) == 1,
                  "emit overlay2 state change");
        }
    }

    /* Invalid snapshot emits once on valid -> invalid and formats zeros. */
    sssv_native_scene_reset_emitter();
    {
        SssvSceneSnapshot valid = make_overlay1(3u);
        SssvSceneSnapshot invalid;
        memset(&invalid, 0, sizeof(invalid));
        check(sssv_native_scene_should_emit(&valid) == 1, "emit valid");
        check(sssv_native_scene_should_emit(&invalid) == 1,
              "emit valid to invalid");
        check(sssv_native_scene_should_emit(&invalid) == 0,
              "dedup invalid");
        rc = format_line(&invalid, 15u, 16u, line, sizeof(line));
        check(rc == 1, "format invalid return");
        check(strcmp(line, kInvalidLine) == 0, "format invalid exact");
        if (strcmp(line, kInvalidLine) != 0) {
            printf("GOT  %s\nWANT %s\n", line, kInvalidLine);
        }
    }

    /* format rejects short buffers and null arguments without writing. */
    {
        SssvSceneSnapshot s = make_overlay1(0u);
        char tiny[8];
        memset(tiny, 'Z', sizeof(tiny));
        check(format_line(&s, 0u, 1u, tiny, sizeof(tiny)) == 0,
              "format rejects short buffer");
        check(tiny[0] == 'Z', "format leaves short buffer unchanged");
        check(format_line(NULL, 0u, 1u, line, sizeof(line)) == 0,
              "format rejects null snapshot");
        check(format_line(&s, 0u, 1u, NULL, 0) == 0,
              "format rejects null buffer");
    }

    /* Lookup validates output pointer. */
    check(sssv_native_scene_lookup(fb_a, NULL) == 0, "lookup null out");

    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
