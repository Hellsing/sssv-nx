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

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sssvnx_scene_observe.h"
#include "sssvnx_widescreen.h"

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

static atomic_int g_stress_done;
static int g_stress_present;
static int g_stress_bad;
static char g_stress_first_bad[160];
static atomic_int g_star_stress_done;
static int g_star_stress_present;
static int g_star_stress_bad;

static void* star_stress_writer(void* arg) {
    const void* fb = (const void*)(uintptr_t)0x66660000u;
    unsigned int i;
    (void)arg;
    sssv_native_scene_begin_frame(fb);
    sssv_native_scene_observe_overlay2(
        fb, 1u, 2u, 0u, 0x80u, 1u, 10u, 0u,
        0u, 0u, 0u,
        0u, 0, 0, 0u, 0u, 0u, 0, 0u, 0, 0u,
        0u, 0, 0, 0, 0, 0, 0u, 0u, 0u, 0u,
        0u, 0, 0, 0u, 0u, 0, 0, 0u, 0u, 0u,
        7u, 2u,
        0u, 0, 0u, 0u,
        0, 0, 0, 0, 0, 0, 0,
        0u, 0u, 0u,
        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    for (i = 0; i < 30000u; ++i) {
        sssv_native_scene_starfield_frame_begin();
        sssv_native_scene_starfield_dispatch((int)(i & 3u));
        sssv_native_scene_starfield_candidate();
        if ((i & 1u) != 0u) {
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 1u);
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, 1u);
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, 1u);
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_BOUNDS,
                                             1u);
            sssv_native_scene_starfield_emit();
        } else {
            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 0u);
        }
        sssv_native_scene_observe_starfield(
            fb, ((i & 3u) << 6) | 0x1Fu, 0, 210, 177, 0x1Fu);
    }
    atomic_store(&g_star_stress_done, 1);
    return NULL;
}

static void* star_stress_reader(void* arg) {
    const void* fb = (const void*)(uintptr_t)0x66660000u;
    SssvSceneSnapshot out;
    (void)arg;
    for (;;) {
        int more = !atomic_load(&g_star_stress_done);
        unsigned int i;
        for (i = 0; i < 64u; ++i) {
            if (sssv_native_scene_lookup(fb, &out) == 1) {
                /* Ignore the valid pre-stress overlay2 snapshot before the
                   writer publishes its first starfield fields. */
                if (out.star_dispatch == 0u && out.star_candidates == 0u &&
                    out.cam_mask_full0 == 0u) {
                    continue;
                }
                ++g_star_stress_present;
                if (out.valid != 1u ||
                    out.source != SSSV_SCENE_SOURCE_OVERLAY2 ||
                    out.level != 1u ||
                    out.cam_mask_full0 < 0x1Fu ||
                    (out.cam_mask_full0 & 0x1Fu) != 0x1Fu ||
                    out.cam_mask_full0 > 0xDFu ||
                    out.cam_bg_mode !=
                        (int32_t)((out.cam_mask_full0 & 0xC0u) >> 6) ||
                    out.star_bg_mode != out.cam_bg_mode ||
                    out.cam_area_mode_id != 210 ||
                    out.cam_mode_id != 177 ||
                    out.cam_table_mask0 != 0x1Fu ||
                    out.star_dispatch != 1u ||
                    out.star_candidates != 1u ||
                    out.star_pass_depth + out.star_reject_depth != 1u ||
                    out.star_pass_ndc + out.star_reject_ndc !=
                        out.star_pass_depth ||
                    out.star_pass_phi + out.star_reject_phi !=
                        out.star_pass_ndc ||
                    out.star_pass_rect + out.star_reject_rect !=
                        out.star_pass_phi ||
                    out.star_pass_bounds + out.star_reject_bounds !=
                        out.star_pass_rect ||
                    out.star_emitted != out.star_pass_bounds) {
                    ++g_star_stress_bad;
                }
            }
        }
        if (!more) {
            break;
        }
    }
    return NULL;
}

static void* stress_writer(void* arg) {
    const void* fb = (const void*)(uintptr_t)0x55550000u;
    unsigned int i;
    (void)arg;
    for (i = 0; i < 30000u; ++i) {
        sssv_native_scene_begin_frame(fb);
        sssv_native_scene_observe_overlay1(fb, i % 7u, 1u, 1u, i,
                                           (i % 7u) == 3u,
                                           (i % 7u) == 3u, 0u, i, i,
                                           (i % 7u) == 3u, 0u, 0u, 0u, 0u);
    }
    atomic_store(&g_stress_done, 1);
    return NULL;
}

static void* stress_reader(void* arg) {
    const void* fb = (const void*)(uintptr_t)0x55550000u;
    SssvSceneSnapshot out;
    (void)arg;
    for (;;) {
        int more = !atomic_load(&g_stress_done);
        unsigned int i;
        for (i = 0; i < 64u; ++i) {
            if (sssv_native_scene_lookup(fb, &out) == 1) {
                ++g_stress_present;
                if (out.valid != 1u ||
                    out.source != SSSV_SCENE_SOURCE_OVERLAY1 ||
                    out.overlay_state != 1u ||
                    out.controller_connected != 1u ||
                    out.scene_state >= 7u ||
                    out.title_counter != out.newscaster_index ||
                    out.newscaster_index != out.scene_timer ||
                    out.scene_state != out.newscaster_index % 7u ||
                    out.press_window != (out.scene_state == 3u ? 1u : 0u) ||
                    out.press_drawn != out.press_window) {
                    if (g_stress_bad == 0) {
                        snprintf(g_stress_first_bad, sizeof(g_stress_first_bad),
                                 "v=%u s=%u os=%u cc=%u tc=%u pw=%u pd=%u ni=%u st=%u sc=%u",
                                 out.valid, out.source, out.overlay_state,
                                 out.controller_connected, out.title_counter,
                                 out.press_window, out.press_drawn,
                                 out.newscaster_index, out.scene_timer,
                                 out.scene_state);
                    }
                    ++g_stress_bad;
                }
            }
        }
        if (!more) {
            break;
        }
    }
    return NULL;
}

static int capture_emit(const SssvSceneSnapshot* s, uint32_t seq,
                        uint32_t frame, char* captured, size_t cap) {
    int fds[2];
    int saved;
    int rc;
    ssize_t n;
    size_t used = 0;
    if (pipe(fds) != 0) {
        return -1;
    }
    saved = dup(STDOUT_FILENO);
    if (saved < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    fflush(stdout);
    if (dup2(fds[1], STDOUT_FILENO) < 0) {
        close(saved);
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    close(fds[1]);
    rc = sssv_native_scene_emit_presented(s, seq, frame);
    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);
    while (used + 1u < cap &&
           (n = read(fds[0], captured + used, cap - 1u - used)) > 0) {
        used += (size_t)n;
    }
    captured[used] = '\0';
    close(fds[0]);
    return rc;
}

int main(void) {
    static const char kInvalidLine[] =
        "SSSV_NATIVE_SCENE_PRESENTED frame=16 seq=15 src=0 state=0 "
        "overlay_state=0 ctrl=0 tcnt=0 pwin=0 pdrawn=0 spin=0 nidx=0 timer=0 "
        "level=0 overlay_id=0 progress=0 input_mode=0 attract=0 camui=0 "
        "menu0=0 init=0 c0426=0 ready=0 pad=0 g00c=0 g020=0 pending=0";
    static const char kOverlay1Line[] =
        "SSSV_NATIVE_SCENE_PRESENTED frame=15 seq=14 src=1 state=2 "
        "overlay_state=1 ctrl=1 tcnt=0 pwin=0 pdrawn=0 spin=0 nidx=7 timer=120 "
        "level=0 overlay_id=0 progress=0 input_mode=0 attract=0 camui=0 "
        "menu0=0 init=0 c0426=0 ready=0 pad=0 g00c=0 g020=0 pending=0";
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
    sssv_native_scene_observe_overlay1(fb_a, 2u, 1u, 1u, 0u, 0u, 0u, 0u, 7u, 120u,
                                       0u, 0u, 0u, 0u, 0u);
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
                                       0u, 0u, 0u,
                                       0u, 0, 0, 0u, 0u, 0u, 0, 0u, 0, 0u,
                                       0u, 0, 0, 0, 0, 0, 0u, 0u, 0u, 0u,
                                       0u, 0, 0, 0u, 0u, 0, 0, 0u, 0u, 0u,
                                       7u, 2u,
                                       0u, 0, 0u, 0u,
                                       0, 0, 0, 0, 0, 0, 0,
                                       0u, 0u, 0u,
                                       0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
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
    check(out.objects_used == 7u && out.particles_active == 2u,
          "lookup B overlay2 intro counters");
    check(out.widescreen_mode == SSSV_WIDESCREEN_MODE_BOUNDED_ORIGINAL,
          "DMA intro level uses bounded original framing");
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
        check(sssv_native_scene_should_emit(&s) == 0,
              "scene timer alone does not re-emit");
        s.newscaster_index = 9u;
        check(sssv_native_scene_should_emit(&s) == 1,
              "newscaster index change emits");
        check(sssv_native_scene_should_emit(&s) == 0,
              "repeated newscaster index suppressed");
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

    /* New START guard/pad/pending fields roundtrip with distinct non-zero values. */
    {
        const void* fb_start = (const void*)(uintptr_t)0x44440000u;
        char start_line[768];
        sssv_native_scene_begin_frame(fb_start);
        sssv_native_scene_observe_overlay1(fb_start, 3u, 1u, 1u, 18u, 1u, 1u,
                                           0u, 0u, 0u, 1u, 4096u, 31u, 5u, 1u);
        check(sssv_native_scene_lookup(fb_start, &out) == 1,
              "lookup start guard snapshot present");
        check(out.start_ready == 1u && out.pad == 4096u &&
                  out.guard00c == 31u && out.guard020 == 5u &&
                  out.transition_pending == 1u,
              "start guard snapshot fields roundtrip");
        check(format_line(&out, 3u, 4u, start_line, sizeof(start_line)) == 1,
              "start guard snapshot formats");
        check(strstr(start_line, "ready=1 pad=4096 g00c=31 g020=5 pending=1") != NULL,
              "start guard snapshot formatted values");
    }

    /* Null framebuffer and null snapshot are inert. */
    sssv_native_scene_begin_frame(NULL);
    sssv_native_scene_observe_overlay1(NULL, 1u, 1u, 1u, 0u, 0u, 0u, 0u,
                                       0u, 0u, 0u, 0u, 0u, 0u, 0u);
    sssv_native_scene_observe_overlay2(NULL, 36u, 2u, 0u, 0u, 0u, 0u, 0u,
                                       0u, 0u, 0u,
                                       0u, 0, 0, 0u, 0u, 0u, 0, 0u, 0, 0u,
                                       0u, 0, 0, 0, 0, 0, 0u, 0u, 0u, 0u,
                                       0u, 0, 0, 0u, 0u, 0, 0, 0u, 0u, 0u,
                                       0u, 0u,
                                       0u, 0, 0u, 0u,
                                       0, 0, 0, 0, 0, 0, 0,
                                       0u, 0u, 0u,
                                       0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    check(sssv_native_scene_lookup(fb_b, &out) == 1 && out.level == 36u,
          "null framebuffer calls leave slots unchanged");
    check(capture_emit(NULL, 0u, 1u, line, sizeof(line)) == 0,
          "emit rejects null snapshot");

    /* Actual emit function prints one exact newline-terminated line, dedups
       repeats, re-emits transitions including A->B->A, and reset re-enables. */
    sssv_native_scene_reset_emitter();
    {
        SssvSceneSnapshot a = make_overlay1(5u);
        SssvSceneSnapshot b = make_overlay1(6u);
        char expected[512];
        char captured[512];
        check(format_line(&a, 4u, 5u, expected, sizeof(expected)) == 1,
              "format expected emitted line");
        strncat(expected, "\n", sizeof(expected) - strlen(expected) - 1u);
        check(capture_emit(&a, 4u, 5u, captured, sizeof(captured)) == 1,
              "emit first state returns 1");
        check(strcmp(captured, expected) == 0,
              "emit first state exact newline-terminated line");
        check(capture_emit(&a, 6u, 7u, captured, sizeof(captured)) == 0,
              "emit duplicate snapshot suppressed");
        check(captured[0] == '\0', "suppressed emit prints nothing");
        check(capture_emit(&b, 8u, 9u, captured, sizeof(captured)) == 1,
              "emit state transition returns 1");
        check(strstr(captured, "frame=9 seq=8 ") != NULL &&
                  strstr(captured, "state=6 ") != NULL,
              "transition emit carries frame/state");
        check(capture_emit(&a, 10u, 11u, captured, sizeof(captured)) == 1,
              "emit A->B->A transition returns 1");
        check(capture_emit(&a, 12u, 13u, captured, sizeof(captured)) == 0,
              "A->B->A repeat suppressed");
        sssv_native_scene_reset_emitter();
        check(capture_emit(&a, 14u, 15u, captured, sizeof(captured)) == 1,
              "reset emitter re-enables A");
    }

    /* More than four framebuffers replace slots round-robin. */
    {
        const void* fbs[5];
        unsigned int i;
        sssv_native_scene_reset_emitter();
        for (i = 0; i < 5u; ++i) {
            fbs[i] = (const void*)(uintptr_t)(0x33330000u + (i + 1u) * 0x1000u);
            sssv_native_scene_begin_frame(fbs[i]);
            sssv_native_scene_observe_overlay1(fbs[i], i, 1u, 1u, 0u, 0u, 0u,
                                               0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
        }
        check(sssv_native_scene_lookup(fbs[0], &out) == 0,
              "fifth framebuffer evicts round-robin slot zero");
        for (i = 1; i < 5u; ++i) {
            check(sssv_native_scene_lookup(fbs[i], &out) == 1 &&
                      out.scene_state == i,
                  "surviving framebuffer slot retains its state");
        }
    }

    /* Worst-case 26 uint32 fields fit the 768-byte formatter buffer. */
    {
        SssvSceneSnapshot maxs;
        char big[768];
        memset(&maxs, 0, sizeof(maxs));
        maxs.valid = UINT32_MAX;
        maxs.source = UINT32_MAX;
        maxs.scene_state = UINT32_MAX;
        maxs.overlay_state = UINT32_MAX;
        maxs.controller_connected = UINT32_MAX;
        maxs.title_counter = UINT32_MAX;
        maxs.press_window = UINT32_MAX;
        maxs.press_drawn = UINT32_MAX;
        maxs.logo_spin = UINT32_MAX;
        maxs.newscaster_index = UINT32_MAX;
        maxs.scene_timer = UINT32_MAX;
        maxs.level = UINT32_MAX;
        maxs.overlay_id = UINT32_MAX;
        maxs.level_progress = UINT32_MAX;
        maxs.input_mode = UINT32_MAX;
        maxs.attract_state = UINT32_MAX;
        maxs.camera_ui_state = UINT32_MAX;
        maxs.overlay_menu0 = UINT32_MAX;
        maxs.initialisation_state = UINT32_MAX;
        maxs.c0426 = UINT32_MAX;
        maxs.start_ready = UINT32_MAX;
        maxs.pad = UINT32_MAX;
        maxs.guard00c = UINT32_MAX;
        maxs.guard020 = UINT32_MAX;
        maxs.transition_pending = UINT32_MAX;
        check(format_line(&maxs, UINT32_MAX, UINT32_MAX, big, sizeof(big)) == 1,
              "worst-case uint32 snapshot formats into 768 bytes");
        check(strlen(big) > 384u && strlen(big) < sizeof(big),
              "worst-case formatted line fits 768-byte buffer (481 bytes max)");
    }

    /* Session 43: overlay2 menu/gameplay fields roundtrip, detail marker,
       gameplay progress marker, predicate negatives and frozen-frame control. */
    {
        const void* fb_menu = (const void*)(uintptr_t)0x77770000u;
        const void* fb_play = (const void*)(uintptr_t)0x88880000u;
        SssvSceneSnapshot menu;
        SssvSceneSnapshot play;
        char detail[768];
        char progress_line[768];
        char terrain_line[768];
        char captured[4096];

        memset(&menu, 0, sizeof(menu));
        menu.valid = 1u;
        menu.source = SSSV_SCENE_SOURCE_OVERLAY2;
        menu.level = 36u;
        menu.overlay_state = 2u;
        menu.overlay_menu0 = 1u;
        menu.menu_flow = 0u;
        menu.menu_screen = 3;
        menu.menu_anim = 7;
        menu.menu_sub = 1u;
        menu.menu_choice = 0u;
        menu.bank = 0u;
        menu.cur_level = 0;
        menu.level_ready = 0u;
        menu.loaded_level = 199;
        menu.animals = 0u;
        menu.player_ok = 0u;
        menu.player_id = 27;
        menu.pad = 0x8000u;
        menu.game_a = 1u;
        menu.game_b = 0u;
        menu.game_lr = 2u;
        menu.game_dpad = 5u;
        menu.stick_x = 33;
        menu.stick_y = -44;
        menu.gameplay_tick = 12u;
        menu.tasks = 3u;
        menu.powercells = 4u;
        menu.input_mode = 0u;
        menu.initialisation_state = 0u;
        check(sssv_native_scene_format_detail_presented(
                  &menu, 9u, 10u, detail, sizeof(detail)) == 1,
              "detail marker formats");
        check(strstr(detail, "SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=10 seq=9 src=2") != NULL,
              "detail marker header");
        check(strstr(detail, "menu0=1 mflow=0 mscreen=3 manim=7 msub=1 mchoice=0 bank=0 curlev=0") != NULL,
              "detail menu/bank fields");
        check(strstr(detail, "pok=0 pid=27 pstate=0 pmove=0 pcan=0") != NULL,
              "detail player guard fields");
        check(strstr(detail, "c0426=0 overlay_id=0 menu0=1") != NULL &&
                  strstr(detail, "input_mode=0 init=0 progress=0") != NULL,
              "detail input/init fields");
        check(sssv_native_scene_is_gameplay(&menu) == 0,
              "BANK SELECT is not gameplay");
        check(sssv_native_scene_should_emit_detail(&menu) == 1,
              "detail first state emits");
        check(sssv_native_scene_should_emit_detail(&menu) == 0,
              "detail identical state dedups");
        menu.menu_sub = 2u;
        check(sssv_native_scene_should_emit_detail(&menu) == 1,
              "detail submenu transition emits");
        menu.bank = 1u;
        check(sssv_native_scene_should_emit_detail(&menu) == 1,
              "detail bank change emits");
        menu.player_x = 123; /* position-only metadata never detail-spams */
        menu.gameplay_tick = 99u;
        check(sssv_native_scene_should_emit_detail(&menu) == 0,
              "detail ignores position/tick metadata");

        memset(&play, 0, sizeof(play));
        play.valid = 1u;
        play.source = SSSV_SCENE_SOURCE_OVERLAY2;
        play.level = 1u;
        play.overlay_state = 2u;
        play.overlay_menu0 = 0u;
        play.input_mode = 0u;
        play.initialisation_state = 0u;
        play.level_ready = 1u;
        play.loaded_level = 1;
        play.animals = 3u;
        play.player_ok = 1u;
        play.player_id = 4;
        play.player_x = 100;
        play.player_y = 20;
        play.player_z = -50;
        play.player_heading = 64;
        play.player_health = 127;
        play.player_move = 1u;
        play.player_state = 2u;
        play.player_can_move = 1u;
        play.pad = 0u;
        play.stick_x = 0;
        play.stick_y = 0;
        play.gameplay_tick = 500u;
        play.tasks = 1u;
        play.powercells = 2u;
        play.level_progress = 3;
        check(sssv_native_scene_is_gameplay(&play) == 1,
              "level 1 user frame is gameplay");
        check(sssv_native_scene_format_gameplay_progress(
                  &play, 20u, 21u, progress_line, sizeof(progress_line)) == 1,
              "gameplay progress formats");
        check(strstr(progress_line,
                     "SSSV_NATIVE_GAMEPLAY_PROGRESS frame=21 seq=20 level=1 loaded=1") != NULL,
              "gameplay progress header");
        check(strstr(progress_line,
                     "px=100 py=20 pz=-50 phead=64 phealth=127") != NULL,
              "gameplay progress position/health fields");
        check(strstr(progress_line,
                     "gtick=500 tasks=1 pow=2") != NULL,
              "gameplay progress counters");
        play.cam_id = 0;
        play.cam_mode = 13;
        play.cam_area = 1;
        play.cam_cell = 2;
        play.cam_x = 3200;
        play.cam_y = 700;
        play.cam_z = 4100;
        play.cam_mask = 0x12345u;
        play.xlu_enabled = 0x00F00u;
        play.xlu_dl = 0xFFFFFFu;
        play.water_tile_x = 12;
        play.water_tile_z = 20;
        play.water_tile_w = 4;
        play.water_tile_d = 5;
        play.water_mode = 2;
        play.water_frame = 7;
        play.water_blend = 128;
        play.water_phase = 33;
        play.water_scroll = 11;
        play.water_tick = 4;
        play.water_visible = 1u;
        play.fog_min = 900;
        play.fog_max = 1000;
        play.fog_r = 10;
        play.fog_g = 20;
        play.fog_b = 30;
        check(sssv_native_scene_format_terrain_state(
                  &play, 20u, 21u, terrain_line, sizeof(terrain_line)) == 1,
              "terrain state formats");
        check(strstr(terrain_line,
                     "SSSV_NATIVE_TERRAIN_STATE frame=21 seq=20 level=1") != NULL,
              "terrain state header");
        check(strstr(terrain_line,
                     "px=100 py=20 pz=-50 tilex=1 tilez=-1 cellx=-1 cellz=-1") != NULL,
              "terrain state player and cell coordinates");
        check(strstr(terrain_line,
                     "camid=0 cmode=13 carea=1 ccell=2 camx=3200 camy=700 "
                     "camz=4100 cmask=74565 xluen=3840 xludl=16777215") != NULL,
              "terrain state camera and world-cell masks");
        check(strstr(terrain_line,
                     "wtx=12 wtz=20 wtw=4 wtd=5 wmode=2 wframe=7 wblend=128 "
                     "wphase=33 wscroll=11 wtick=4 wvis=1 "
                     "fogmin=900 fogmax=1000 fogr=10 fogg=20 fogb=30") != NULL,
              "terrain state water and fog fields");
        {
            SssvSceneSnapshot neg = play;
            neg.level = 36u;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "DMA_INTRO level 36 is not gameplay");
            neg = play;
            neg.loaded_level = 199;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "unloaded level is not gameplay");
            neg = play;
            neg.level_ready = 0u;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "not-ready level is not gameplay");
            neg = play;
            neg.input_mode = 1u;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "demo input mode is not gameplay");
            neg = play;
            neg.overlay_menu0 = 1u;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "open menu is not gameplay");
            neg = play;
            neg.initialisation_state = 2u;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "initialising frame is not gameplay");
            neg = play;
            neg.source = SSSV_SCENE_SOURCE_OVERLAY1;
            check(sssv_native_scene_is_gameplay(&neg) == 0,
                  "overlay1 is not gameplay");
        }

        /* Emit path: scene marker stays unchanged; detail + progress markers
           are appended only after presentation. */
        sssv_native_scene_reset_emitter();
        sssv_native_scene_begin_frame(fb_menu);
        sssv_native_scene_observe_overlay2(
            fb_menu, 36u, 2u, 0u, 0u, 0u, 0u, 0u, 1u, 0u, 17u,
            0u, 3, 7, 1u, 0u, 0u, 0, 0u, 199, 0u, 0u, 27,
            0, 0, 0, 0, 0, 0u, 0u, 1u,
            0u, 1u, 0u, 2u, 5u, 33, -44, 12u, 3u, 4u, 9u, 3u,
            2u, 2, 3u, 4u,
            1, 145, 1, 1, 2976, 384, 5024,
            0x00F000u, 0x00F000u, 0x00A000u,
            3u, 0u, 0x80000008u, 0u, 0u, 0u,
            1u, 1u, 1u, 0u, 0u);
        check(sssv_native_scene_lookup(fb_menu, &out) == 1,
              "overlay2 extended lookup present");
        check(out.menu_screen == 3 && out.menu_sub == 1u &&
                  out.bank == 0u && out.loaded_level == 199 &&
                  out.pad == 0u &&
                  out.stick_x == 33 && out.stick_y == -44 &&
                  out.game_a == 1u && out.game_lr == 2u &&
                  out.game_dpad == 5u && out.tasks == 3u &&
                  out.powercells == 4u,
              "overlay2 extended fields roundtrip");
        check(out.fade_state == 2u && out.fade_id == 2 &&
                  out.fade_step == 3u && out.fade_timer == 4u &&
                  out.cam_id == 1 && out.cam_mode == 145 &&
                  out.cam_area == 1 && out.cam_cell == 1 &&
                  out.cam_x == 2976 && out.cam_y == 384 &&
                  out.cam_z == 5024 && out.cam_mask == 0x00F000u &&
                  out.xlu_enabled == 0x00F000u && out.xlu_dl == 0x00A000u,
              "session 50 fade/camera/cell fields roundtrip");
        check(out.particles_id35 == 3u && out.particles_other == 0u &&
                  out.particle_ids0 == 0x80000008u &&
                  out.particle_ids1 == 0u && out.particle_ids2 == 0u &&
                  out.particle_ids3 == 0u &&
                  out.id35_red == 1u && out.id35_green == 1u &&
                  out.id35_blue == 1u && out.id35_other_color == 0u &&
                  out.id35_env_mismatch == 0u,
              "session 50 particle summary roundtrip");
        check(out.widescreen_mode == SSSV_WIDESCREEN_MODE_DEFAULT,
              "overlay menu uses default presentation mode");
        check(capture_emit(&out, 30u, 31u, captured, sizeof(captured)) == 1,
              "first menu emit returns 1");
        check(strstr(captured, "SSSV_NATIVE_SCENE_PRESENTED frame=31 ") != NULL,
              "base scene line preserved");
        check(strstr(captured,
                     "SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame=31 seq=30 src=2") != NULL,
              "detail line emitted on first menu state");
        check(strstr(captured, "SSSV_NATIVE_GAMEPLAY_PROGRESS") == NULL,
              "no gameplay progress while menu open");
        check(strstr(captured,
                     "SSSV_NATIVE_INTRO_PRESENTED frame=31 seq=30 level=36") != NULL,
              "intro detail line emitted for level 36");
        check(strstr(captured,
                     "objects=9 particles=3 pid=27 pstate=0 pmove=0 pcan=1") != NULL,
              "intro detail counters and player fields formatted");
        check(strstr(captured,
                     "fade=2 fid=2 fstep=3 ftime=4 camid=1 cmode=145 carea=1 ccell=1") != NULL &&
                  strstr(captured, "cmask=61440 xlu=61440 xludl=40960") != NULL,
              "intro fade/camera/cell fields formatted");
        check(strstr(captured,
                     "p35=3 poth=0 pidm0=2147483656 pidm1=0 pidm2=0 pidm3=0 p35r=1 p35g=1 p35b=1 p35o=0 p35envbad=0") != NULL,
              "intro particle summary fields formatted");
        {
            SssvSceneSnapshot intro_same = out;
            char again[1024];
            check(capture_emit(&intro_same, 31u, 32u, again, sizeof(again)) == 0 &&
                      strstr(again, "SSSV_NATIVE_INTRO_PRESENTED") == NULL,
                  "unchanged intro counters within 30 frames stay quiet");
            intro_same.particles_active = 4u;
            check(capture_emit(&intro_same, 32u, 33u, again, sizeof(again)) == 1 &&
                      strstr(again, "particles=4") != NULL,
                  "changed particle count emits intro detail");
            check(capture_emit(&intro_same, 33u, 64u, again, sizeof(again)) == 1 &&
                      strstr(again, "frame=64") != NULL,
                  "30-frame intro cadence emits while level 36");
        }

        /* Intro dedup key: discrete fade/particle/camera-mask changes re-emit;
           volatile camera eye position and fade timer are heartbeat-only. */
        {
            SssvSceneSnapshot base = out;
            char keyline[1024];
            sssv_native_scene_reset_emitter();
            check(capture_emit(&base, 60u, 100u, keyline, sizeof(keyline)) == 1 &&
                      strstr(keyline, "SSSV_NATIVE_INTRO_PRESENTED") != NULL,
                  "intro key baseline emits");
            SssvSceneSnapshot fade_changed = base;
            fade_changed.fade_state = base.fade_state + 1u;
            check(capture_emit(&fade_changed, 61u, 101u, keyline,
                               sizeof(keyline)) == 1 &&
                      strstr(keyline, "fade=3") != NULL,
                  "intro key includes fade state");
            SssvSceneSnapshot ids_changed = fade_changed;
            ids_changed.particle_ids0 ^= 0x00100000u;
            check(capture_emit(&ids_changed, 62u, 102u, keyline,
                               sizeof(keyline)) == 1 &&
                      strstr(keyline, "pidm0=") != NULL,
                  "intro key includes particle ID mask");
            SssvSceneSnapshot mask_changed = ids_changed;
            mask_changed.cam_mask ^= 0x000001u;
            check(capture_emit(&mask_changed, 63u, 103u, keyline,
                               sizeof(keyline)) == 1 &&
                      strstr(keyline, "cmask=") != NULL,
                  "intro key includes camera visibility mask");
            SssvSceneSnapshot cam_changed = mask_changed;
            cam_changed.cam_x += 16;
            check(capture_emit(&cam_changed, 64u, 104u, keyline,
                               sizeof(keyline)) >= 0 &&
                      strstr(keyline, "SSSV_NATIVE_INTRO_PRESENTED") == NULL,
                  "intro key excludes volatile camera x position");
            SssvSceneSnapshot timer_changed = cam_changed;
            timer_changed.fade_timer += 1u;
            check(capture_emit(&timer_changed, 65u, 105u, keyline,
                               sizeof(keyline)) >= 0 &&
                      strstr(keyline, "SSSV_NATIVE_INTRO_PRESENTED") == NULL,
                  "intro key excludes volatile fade timer");
        }

        /* Detail edge on an unchanged base scene key. */
        {
            SssvSceneSnapshot m2 = out;
            m2.menu_sub = 2u;
            check(capture_emit(&m2, 31u, 32u, captured, sizeof(captured)) == 1,
                  "submenu change emits detail despite unchanged base key");
            check(strstr(captured, "SSSV_NATIVE_SCENE_PRESENTED frame=32 ") == NULL,
                  "base scene line stays deduped");
            check(strstr(captured, "msub=2") != NULL,
                  "detail line carries submenu change");
            check(capture_emit(&m2, 32u, 33u, captured, sizeof(captured)) == 0,
                  "identical detail suppressed");
        }

        /* Gameplay progress: first sample emits; same presented frame with
           changed position/input must not emit (frozen-frame negative). */
        sssv_native_scene_reset_emitter();
        check(capture_emit(&play, 40u, 41u, captured, sizeof(captured)) == 1,
              "first gameplay emit returns 1");
        check(strstr(captured, "SSSV_NATIVE_GAMEPLAY_PROGRESS frame=41 seq=40 level=1 loaded=1") != NULL,
              "first gameplay progress line emitted");
        {
            SssvSceneSnapshot moved = play;
            moved.player_x = 400;
            moved.pad = 0x8000u;
            moved.game_a = 1u;
            check(capture_emit(&moved, 40u, 41u, captured, sizeof(captured)) == 0,
                  "frozen presented frame never emits new progress");
            check(captured[0] == '\0',
                  "frozen presented frame prints nothing");
            check(capture_emit(&moved, 41u, 42u, captured, sizeof(captured)) == 1,
                  "input change on a new presented frame emits progress");
            check(strstr(captured, "pad=32768 ga=1 gb=0 glr=0 gdp=0 sx=0 sy=0") != NULL,
                  "input change progress carries controller fields");
            check(capture_emit(&moved, 42u, 43u, captured, sizeof(captured)) == 0,
                  "input change de-dup emits on change only");
            check(capture_emit(&moved, 43u, 44u, captured, sizeof(captured)) == 0,
                  "steady input between heartbeats emits nothing");
            check(capture_emit(&moved, 44u, 104u, captured, sizeof(captured)) == 1,
                  "periodic heartbeat emits at frame interval");
            check(strstr(captured, "frame=104 seq=44 ") != NULL,
                  "heartbeat carries advancing presented frame");
        }
        /* Input-active cadence emits bounded intermediate movement samples. */
        {
            SssvSceneSnapshot held = play;
            held.stick_x = 60;
            held.player_x = 120;
            check(capture_emit(&held, 50u, 110u, captured, sizeof(captured)) == 1,
                  "stick start emits");
            held.player_x = 140;
            check(capture_emit(&held, 51u, 114u, captured, sizeof(captured)) == 0,
                  "held stick respects minimum active cadence");
            check(capture_emit(&held, 52u, 116u, captured, sizeof(captured)) == 1,
                  "held stick emits within active cadence");
            check(strstr(captured, "px=140") != NULL,
                  "active progress shows moving position");
        }

        /* Hard progress cap (1024 lines) and reset budget. */
        {
            SssvSceneSnapshot held = play;
            uint32_t emitted_progress = 0;
            uint32_t i;
            held.stick_x = 60;
            sssv_native_scene_reset_emitter();
            for (i = 0; i <= SSSV_GAMEPLAY_PROGRESS_MAX_LINES + 8u; i++) {
                int rc = capture_emit(&held, 1000u + i,
                                      10000u + (uint64_t)i * 6u,
                                      captured, sizeof(captured));
                if (rc < 0) {
                    check(0, "progress cap capture pipe failed");
                    break;
                }
                if (strstr(captured, "SSSV_NATIVE_GAMEPLAY_PROGRESS") != NULL) {
                    emitted_progress++;
                }
                if (i == SSSV_GAMEPLAY_PROGRESS_MAX_LINES) {
                    check(rc == 0, "no emission at 1024-line progress cap");
                    check(captured[0] == '\0',
                          "capped progress emits nothing");
                }
            }
            check(emitted_progress == SSSV_GAMEPLAY_PROGRESS_MAX_LINES,
                  "exactly 1024 progress lines emitted");
            sssv_native_scene_reset_emitter();
            check(capture_emit(&held, 5000u, 90000u, captured,
                               sizeof(captured)) == 1,
                  "reset restores progress budget");
            check(strstr(captured, "SSSV_NATIVE_GAMEPLAY_PROGRESS") != NULL,
                  "post-reset progress emitted");
        }

        /* Worst-case formatter bounds for detail and progress lines. */
        {
            SssvSceneSnapshot maxs;
            char big[768];
            memset(&maxs, 0xFF, sizeof(maxs));
            maxs.valid = 1u;
            maxs.source = SSSV_SCENE_SOURCE_OVERLAY2;
            check(sssv_native_scene_format_detail_presented(
                      &maxs, UINT32_MAX, UINT64_MAX, big, sizeof(big)) == 1,
                  "worst-case detail fits 768 bytes");
            check(strlen(big) < sizeof(big), "detail length bounded");
            check(sssv_native_scene_format_gameplay_progress(
                      &maxs, UINT32_MAX, UINT64_MAX, big, sizeof(big)) == 1,
                  "worst-case progress fits 768 bytes");
            check(strlen(big) < sizeof(big), "progress length bounded");
            check(sssv_native_scene_format_intro_presented(
                      &maxs, UINT32_MAX, UINT64_MAX, big, sizeof(big)) == 1,
                  "worst-case intro fits 768 bytes");
            check(strlen(big) < sizeof(big), "intro length bounded");
        }
        (void)fb_play;
    }

    /* Session 53: full camera visibility mask/background mode + starfield
       projection counters roundtrip, formatter, emission dedup/heartbeat/cap,
       and negative controls. */
    {
        const void* fb_star = (const void*)(uintptr_t)0x99990000u;
        const void* fb_missing = (const void*)(uintptr_t)0xAAAA0000u;
        SssvSceneSnapshot star;
        SssvSceneSnapshot star2;
        char star_line[768];
        char captured[4096];
        unsigned int i;

        sssv_native_scene_begin_frame(fb_star);
        sssv_native_scene_observe_overlay2(
            fb_star, 1u, 2u, 0u, 0x80u, 1u, 10u, 0u,
            0u, 0u, 0u,
            0u, 0, 0, 0u, 0u, 0u, 0, 0u, 0, 0u,
            0u, 0, 0, 0, 0, 0, 0u, 0u, 0u, 0u,
            0u, 0, 0, 0u, 0u, 0, 0, 0u, 0u, 0u,
            7u, 2u,
            0u, 0, 0u, 0u,
            0, 0, 0, 0, 0, 0, 0,
            0u, 0u, 0u,
            0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
        sssv_native_scene_starfield_init();
        sssv_native_scene_starfield_frame_begin();
        sssv_native_scene_starfield_dispatch(0);
        sssv_native_scene_starfield_producer();
        /* Candidate 1 passes all gates and emits. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_BOUNDS, 1u);
        sssv_native_scene_starfield_emit();
        /* Candidate 2 fails depth. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 0u);
        /* Candidate 3 fails projected NDC depth. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 0u);
        /* Candidate 4 fails positive phi footprint. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, 0u);
        /* Candidate 5 fails rectangle extent validity. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, 0u);
        /* Candidate 6 fails screen bounds. */
        sssv_native_scene_starfield_candidate();
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, 1u);
        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_BOUNDS, 0u);
        sssv_native_scene_starfield_gate(99u, 1u); /* invalid gate ignored */
        sssv_native_scene_observe_starfield(fb_star, 0x001Fu, 0, 210, 177,
                                            0x001Fu);
        /* Missing framebuffer slot is not created or modified. */
        sssv_native_scene_observe_starfield(fb_missing, 0x801Fu, 1, 0, 0, 0);
        check(sssv_native_scene_lookup(fb_missing, &star2) == 0,
              "starfield observe does not allocate a missing slot");
        check(sssv_native_scene_lookup(fb_star, &star) == 1 &&
                  star.level == 1u && star.source == SSSV_SCENE_SOURCE_OVERLAY2 &&
                  star.cam_mask == 0u &&
                  star.cam_mask_full0 == 0x001Fu &&
                  star.cam_bg_mode == 0 && star.cam_area_index == 0 &&
                  star.cam_area_mode_id == 210 && star.cam_mode_id == 177 &&
                  star.cam_table_mask0 == 0x001Fu &&
                  star.star_init_calls == 1u && star.star_bg_mode == 0 &&
                  star.star_dispatch == 1u && star.star_producer == 1u &&
                  star.star_candidates == 6u && star.star_pass_depth == 5u &&
                  star.star_pass_ndc == 4u && star.star_pass_phi == 3u &&
                  star.star_pass_rect == 2u && star.star_pass_bounds == 1u &&
                  star.star_emitted == 1u && star.star_reject_depth == 1u &&
                  star.star_reject_ndc == 1u && star.star_reject_phi == 1u &&
                  star.star_reject_rect == 1u && star.star_reject_bounds == 1u,
              "session 53 camera/starfield fields roundtrip and preserve old fields");
        check(star.widescreen_mode == SSSV_WIDESCREEN_MODE_GAMEPLAY,
              "interactive level 1 uses widescreen gameplay presentation");
        check(sssv_native_scene_format_starfield_presented(
                  &star, 30u, 31u, star_line, sizeof(star_line)) == 1,
              "starfield marker formats");
        check(strcmp(star_line,
                     "SSSV_NATIVE_STARFIELD_PRESENTED frame=31 seq=30 level=1 "
                     "src=2 cmask=0 camfull=31 cambg=0 camid=0 cmode=0 "
                     "cammodeid=177 camarea=0 ccell=0 careaidx=0 careamode=210 "
                     "camtable=31 starinit=1 bgarg=0 dispatch=1 producer=1 "
                     "cand=6 depthok=5 ndcok=4 phiok=3 rectok=2 boundok=1 "
                     "emitted=1 rdepth=1 rndc=1 rphi=1 rrect=1 rbounds=1") == 0,
              "starfield marker exact field order and values");
        /* Frame reset clears per-frame counters; observe updates mask mode. */
        sssv_native_scene_starfield_frame_begin();
        sssv_native_scene_starfield_dispatch(2);
        sssv_native_scene_observe_starfield(fb_star, 0x009Fu, 3, 54, 177,
                                            0x0A10u);
        check(sssv_native_scene_lookup(fb_star, &star2) == 1 &&
                  star2.cam_mask_full0 == 0x009Fu && star2.cam_bg_mode == 2 &&
                  star2.star_bg_mode == 2 && star2.star_dispatch == 1u &&
                  star2.star_producer == 0u && star2.star_candidates == 0u &&
                  star2.star_emitted == 0u && star2.star_init_calls == 1u &&
                  star2.cam_area_index == 3 && star2.cam_area_mode_id == 54 &&
                  star2.cam_table_mask0 == 0x0A10u && star2.level == 1u &&
                  star2.cam_mask == 0u,
              "starfield frame begin resets counters and preserves existing fields");

        /* Emission: excludes level 36, dedups, re-emits changes, heartbeat
           every 30 frames, ignores volatile camera position, bounded to 512. */
        sssv_native_scene_reset_emitter();
        check(capture_emit(&star, 30u, 31u, captured, sizeof(captured)) == 1 &&
                  strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED frame=31 seq=30 level=1 ") != NULL,
              "starfield marker emitted after presentation");
        check(capture_emit(&star, 31u, 32u, captured, sizeof(captured)) == 0 &&
                  captured[0] == '\0',
              "unchanged starfield snapshot dedups");
        {
            SssvSceneSnapshot changed = star;
            changed.cam_mask_full0 = 0x009Fu;
            changed.cam_bg_mode = 2;
            changed.star_bg_mode = 2;
            check(capture_emit(&changed, 32u, 33u, captured, sizeof(captured)) == 1 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED frame=33 seq=32 level=1 ") != NULL &&
                      strstr(captured, "camfull=159 cambg=2 ") != NULL &&
                      strstr(captured, "bgarg=2 ") != NULL,
                  "background mode change re-emits starfield marker");
            SssvSceneSnapshot volatile_only = changed;
            volatile_only.cam_x += 16;
            check(capture_emit(&volatile_only, 33u, 34u, captured,
                               sizeof(captured)) == 0 &&
                      captured[0] == '\0',
                  "volatile camera position alone does not emit");
            check(capture_emit(&changed, 34u, 63u, captured, sizeof(captured)) == 1 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED frame=63 seq=34 ") != NULL,
                  "starfield 30-frame heartbeat emits");
            SssvSceneSnapshot level36 = changed;
            level36.level = 36u;
            check(capture_emit(&level36, 35u, 64u, captured, sizeof(captured)) >= 0 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                  "intro level 36 never emits starfield marker");
            SssvSceneSnapshot level0 = changed;
            level0.level = 0u;
            check(capture_emit(&level0, 36u, 65u, captured, sizeof(captured)) >= 0 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                  "level 0 never emits starfield marker");
            SssvSceneSnapshot level32 = changed;
            level32.level = 32u;
            check(capture_emit(&level32, 37u, 66u, captured, sizeof(captured)) == 1 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED frame=66 seq=37 level=32 ") != NULL,
                  "level 32 emits starfield marker");
            SssvSceneSnapshot level33 = changed;
            level33.level = 33u;
            check(capture_emit(&level33, 38u, 67u, captured, sizeof(captured)) >= 0 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                  "level 33 never emits starfield marker");
            SssvSceneSnapshot overlay1 = changed;
            overlay1.source = SSSV_SCENE_SOURCE_OVERLAY1;
            check(capture_emit(&overlay1, 39u, 68u, captured, sizeof(captured)) >= 0 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                  "non-overlay2 source never emits starfield marker");
            SssvSceneSnapshot no_dispatch = star;
            no_dispatch.star_dispatch = 0u;
            sssv_native_scene_reset_emitter();
            check(capture_emit(&no_dispatch, 40u, 41u, captured, sizeof(captured)) >= 0 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                  "zero dispatch emits no starfield marker");
            sssv_native_scene_reset_emitter();
        }
        {
            SssvSceneSnapshot capped = star;
            uint32_t emitted_star = 0;
            sssv_native_scene_reset_emitter();
            for (i = 0; i <= SSSV_STARFIELD_PRESENTED_MAX_LINES + 8u; i++) {
                capped.cam_mask_full0 = 0x001Fu | ((i & 1u) << 6);
                capped.cam_bg_mode = (int32_t)(i & 1u);
                capped.star_bg_mode = (int32_t)(i & 1u);
                rc = capture_emit(&capped, 100u + i, 1000u + i,
                                  captured, sizeof(captured));
                if (rc < 0) {
                    check(0, "starfield cap capture pipe failed");
                    break;
                }
                if (strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") != NULL) {
                    emitted_star++;
                }
                if (i == SSSV_STARFIELD_PRESENTED_MAX_LINES) {
                    check(rc == 0 &&
                              strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") == NULL,
                          "no starfield marker at cap");
                }
            }
            check(emitted_star == SSSV_STARFIELD_PRESENTED_MAX_LINES,
                  "exactly 512 starfield lines emitted");
            sssv_native_scene_reset_emitter();
            check(capture_emit(&capped, 9000u, 90000u, captured,
                               sizeof(captured)) == 1 &&
                      strstr(captured, "SSSV_NATIVE_STARFIELD_PRESENTED") != NULL,
                  "reset restores starfield marker budget");
        }
        /* Worst-case formatter bounds. */
        {
            SssvSceneSnapshot maxs;
            char big[768];
            memset(&maxs, 0xFF, sizeof(maxs));
            maxs.valid = 1u;
            maxs.source = SSSV_SCENE_SOURCE_OVERLAY2;
            check(sssv_native_scene_format_starfield_presented(
                      &maxs, UINT32_MAX, UINT64_MAX, big, sizeof(big)) == 1 &&
                      strlen(big) < sizeof(big),
                  "worst-case starfield marker fits 768 bytes");
        }
        /* Even when all four slots are occupied, starfield observation for
           an unknown framebuffer must not overwrite a victim slot. */
        {
            const void* held[4];
            const void* unknown = (const void*)(uintptr_t)0xBBBB0000u;
            unsigned int held_i;
            for (held_i = 0; held_i < 4u; held_i++) {
                int before_ok = 1;
                held[held_i] = (const void*)(uintptr_t)(0xCCCC0000u +
                                                        held_i * 0x1000u);
                sssv_native_scene_begin_frame(held[held_i]);
                sssv_native_scene_observe_overlay2(
                    held[held_i], 1u, 2u, 0u, 0x80u, 1u, 10u, 0u,
                    0u, 0u, 0u,
                    0u, 0, 0, 0u, 0u, 0u, 0, 0u, 0, 0u,
                    0u, 0, 0, 0, 0, 0, 0u, 0u, 0u, 0u,
                    0u, 0, 0, 0u, 0u, 0, 0, 0u, 0u, 0u,
                    7u, 2u,
                    0u, 0, 0u, 0u,
                    0, 0, 0, 0, 0, 0, 0,
                    0u, 0u, 0u,
                    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
                sssv_native_scene_starfield_frame_begin();
                sssv_native_scene_starfield_dispatch(0);
                sssv_native_scene_observe_starfield(
                    held[held_i], 0x001Fu | (held_i << 6), 0, 210, 177,
                    0x001Fu);
                if (sssv_native_scene_lookup(held[held_i], &star2) != 1 ||
                    star2.cam_mask_full0 != (0x001Fu | (held_i << 6))) {
                    before_ok = 0;
                }
                check(before_ok == 1,
                      "occupied slot initialized before unknown observe");
            }
            sssv_native_scene_observe_starfield(unknown, 0x801Fu, 1, 0, 0, 0);
            check(sssv_native_scene_lookup(unknown, &star2) == 0,
                  "unknown starfield observe creates no slot when full");
            for (held_i = 0; held_i < 4u; held_i++) {
                check(sssv_native_scene_lookup(held[held_i], &star2) == 1 &&
                          star2.cam_mask_full0 ==
                              (0x001Fu | (held_i << 6)) &&
                          star2.cam_bg_mode == (int32_t)held_i &&
                          star2.cam_area_mode_id == 210,
                      "unknown starfield observe leaves occupied slots intact");
            }
        }
    }

    /* Concurrent single-producer / single-reader seqlock stress. */
    {
        pthread_t writer;
        pthread_t reader;
        atomic_store(&g_stress_done, 0);
        g_stress_present = 0;
        g_stress_bad = 0;
        g_stress_first_bad[0] = '\0';
        check(pthread_create(&writer, NULL, stress_writer, NULL) == 0,
              "stress writer thread creates");
        check(pthread_create(&reader, NULL, stress_reader, NULL) == 0,
              "stress reader thread creates");
        pthread_join(writer, NULL);
        pthread_join(reader, NULL);
        check(g_stress_present > 0, "stress reader observed valid snapshots");
        check(g_stress_bad == 0, "seqlock stress observed no torn snapshot");
        if (g_stress_bad != 0) {
            printf("FIRST BAD %s\n", g_stress_first_bad);
            g_stress_first_bad[0] = '\0';
        }
    }

    /* Concurrent partial starfield observation stress. */
    {
        pthread_t writer;
        pthread_t reader;
        atomic_store(&g_star_stress_done, 0);
        g_star_stress_present = 0;
        g_star_stress_bad = 0;
        check(pthread_create(&writer, NULL, star_stress_writer, NULL) == 0,
              "starfield stress writer thread creates");
        check(pthread_create(&reader, NULL, star_stress_reader, NULL) == 0,
              "starfield stress reader thread creates");
        pthread_join(writer, NULL);
        pthread_join(reader, NULL);
        check(g_star_stress_present > 0,
              "starfield stress reader observed snapshots");
        check(g_star_stress_bad == 0,
              "starfield stress observed no torn partial update");
    }

    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
