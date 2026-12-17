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
                                       0u, 0u, 0u);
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

    /* Concurrent single-producer / single-reader seqlock stress. */
    {
        pthread_t writer;
        pthread_t reader;
        atomic_store(&g_stress_done, 0);
        g_stress_present = 0;
        g_stress_bad = 0;
        check(pthread_create(&writer, NULL, stress_writer, NULL) == 0,
              "stress writer thread creates");
        check(pthread_create(&reader, NULL, stress_reader, NULL) == 0,
              "stress reader thread creates");
        pthread_join(writer, NULL);
        pthread_join(reader, NULL);
        check(g_stress_present > 0, "stress reader observed valid snapshots");
        check(g_stress_bad == 0, "seqlock stress observed no torn snapshot");
    }

    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
