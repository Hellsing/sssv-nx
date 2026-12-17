/*
 * Production read-only scene observation (M04A N08, session 37).
 *
 * Owns only host-side snapshot slots keyed by FrameContext framebuffer
 * pointers and an edge-triggered presentation marker. Staged guest code reads
 * original game state on thread 7 and calls the publish functions; the
 * scheduler worker reads the matching slot and carries it in the job; the
 * renderer owner calls emit_presented only after a successful presentation.
 * No game memory is written here.
 */

#include "sssvnx_scene_observe.h"

#include <stdio.h>
#include <string.h>

#define SSSV_SCENE_SLOTS 4u

typedef struct {
    uint32_t seq;
    const void* framebuffer;
    SssvSceneSnapshot value;
} SssvSceneSlot;

static SssvSceneSlot g_slots[SSSV_SCENE_SLOTS];
static unsigned int g_next_victim;
static SssvSceneSnapshot g_last_emitted;
static int g_have_last;

static SssvSceneSnapshot empty_snapshot(void) {
    SssvSceneSnapshot s;
    memset(&s, 0, sizeof(s));
    return s;
}

static SssvSceneSlot* find_or_allocate_slot(const void* framebuffer) {
    unsigned int i;
    if (framebuffer == NULL) {
        return NULL;
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        if (__atomic_load_n(&g_slots[i].seq, __ATOMIC_ACQUIRE) == 0u) {
            continue;
        }
        if (__atomic_load_n(&g_slots[i].framebuffer, __ATOMIC_RELAXED) ==
            framebuffer) {
            return &g_slots[i];
        }
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        if (__atomic_load_n(&g_slots[i].seq, __ATOMIC_ACQUIRE) == 0u) {
            return &g_slots[i];
        }
    }
    /* More than four distinct live framebuffers cannot occur on the two
       FrameContexts; still replace round-robin instead of failing silently. */
    {
        SssvSceneSlot* victim = &g_slots[g_next_victim % SSSV_SCENE_SLOTS];
        g_next_victim++;
        return victim;
    }
}

static void write_slot(SssvSceneSlot* slot, const void* framebuffer,
                       const SssvSceneSnapshot* snapshot) {
    uint32_t seq;
    if (slot == NULL) {
        return;
    }
    seq = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if ((seq & 1u) != 0u) {
        seq += 1u;
    }
    __atomic_store_n(&slot->seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    /* The seqlock guards the payload; every shared field access is atomic so
       the stable-phase copy is also free of C11 data races / TSan reports. */
    __atomic_store_n(&slot->framebuffer, framebuffer, __ATOMIC_RELAXED);
#define SSSV_SCENE_STORE_FIELD(name) \
    __atomic_store_n(&slot->value.name, snapshot->name, __ATOMIC_RELAXED)
    SSSV_SCENE_STORE_FIELD(valid);
    SSSV_SCENE_STORE_FIELD(source);
    SSSV_SCENE_STORE_FIELD(scene_state);
    SSSV_SCENE_STORE_FIELD(overlay_state);
    SSSV_SCENE_STORE_FIELD(controller_connected);
    SSSV_SCENE_STORE_FIELD(title_counter);
    SSSV_SCENE_STORE_FIELD(press_window);
    SSSV_SCENE_STORE_FIELD(press_drawn);
    SSSV_SCENE_STORE_FIELD(logo_spin);
    SSSV_SCENE_STORE_FIELD(newscaster_index);
    SSSV_SCENE_STORE_FIELD(scene_timer);
    SSSV_SCENE_STORE_FIELD(level);
    SSSV_SCENE_STORE_FIELD(overlay_id);
    SSSV_SCENE_STORE_FIELD(level_progress);
    SSSV_SCENE_STORE_FIELD(input_mode);
    SSSV_SCENE_STORE_FIELD(attract_state);
    SSSV_SCENE_STORE_FIELD(camera_ui_state);
    SSSV_SCENE_STORE_FIELD(overlay_menu0);
    SSSV_SCENE_STORE_FIELD(initialisation_state);
    SSSV_SCENE_STORE_FIELD(c0426);
    SSSV_SCENE_STORE_FIELD(start_ready);
    SSSV_SCENE_STORE_FIELD(pad);
    SSSV_SCENE_STORE_FIELD(guard00c);
    SSSV_SCENE_STORE_FIELD(guard020);
    SSSV_SCENE_STORE_FIELD(transition_pending);
#undef SSSV_SCENE_STORE_FIELD
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&slot->seq, seq + 2u, __ATOMIC_RELEASE);
}

void sssv_native_scene_begin_frame(const void* framebuffer) {
    SssvSceneSnapshot empty;
    SssvSceneSlot* slot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    empty = empty_snapshot();
    write_slot(slot, framebuffer, &empty);
}

void sssv_native_scene_observe_overlay1(
    const void* framebuffer,
    unsigned int scene_state,
    unsigned int overlay_state,
    unsigned int controller_connected,
    unsigned int title_counter,
    unsigned int press_window,
    unsigned int press_drawn,
    unsigned int logo_spin,
    unsigned int newscaster_index,
    unsigned int scene_timer,
    unsigned int start_ready,
    unsigned int pad,
    unsigned int guard00c,
    unsigned int guard020,
    unsigned int transition_pending) {
    SssvSceneSlot* slot;
    SssvSceneSnapshot snapshot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    snapshot = empty_snapshot();
    snapshot.valid = 1u;
    snapshot.source = SSSV_SCENE_SOURCE_OVERLAY1;
    snapshot.scene_state = scene_state;
    snapshot.overlay_state = overlay_state;
    snapshot.controller_connected = controller_connected;
    snapshot.title_counter = title_counter;
    snapshot.press_window = press_window;
    snapshot.press_drawn = press_drawn;
    snapshot.logo_spin = logo_spin;
    snapshot.newscaster_index = newscaster_index;
    snapshot.scene_timer = scene_timer;
    snapshot.start_ready = start_ready;
    snapshot.pad = pad;
    snapshot.guard00c = guard00c;
    snapshot.guard020 = guard020;
    snapshot.transition_pending = transition_pending;
    write_slot(slot, framebuffer, &snapshot);
}

void sssv_native_scene_observe_overlay2(
    const void* framebuffer,
    unsigned int level,
    unsigned int overlay_state,
    unsigned int overlay_id,
    unsigned int level_progress,
    unsigned int input_mode,
    unsigned int attract_state,
    unsigned int camera_ui_state,
    unsigned int overlay_menu0,
    unsigned int initialisation_state,
    unsigned int c0426) {
    SssvSceneSlot* slot;
    SssvSceneSnapshot snapshot;
    if (framebuffer == NULL) {
        return;
    }
    slot = find_or_allocate_slot(framebuffer);
    if (slot == NULL) {
        return;
    }
    snapshot = empty_snapshot();
    snapshot.valid = 1u;
    snapshot.source = SSSV_SCENE_SOURCE_OVERLAY2;
    snapshot.level = level;
    snapshot.overlay_state = overlay_state;
    snapshot.overlay_id = overlay_id;
    snapshot.level_progress = level_progress;
    snapshot.input_mode = input_mode;
    snapshot.attract_state = attract_state;
    snapshot.camera_ui_state = camera_ui_state;
    snapshot.overlay_menu0 = overlay_menu0;
    snapshot.initialisation_state = initialisation_state;
    snapshot.c0426 = c0426;
    write_slot(slot, framebuffer, &snapshot);
}

int sssv_native_scene_lookup(const void* framebuffer, SssvSceneSnapshot* out) {
    unsigned int i;
    int attempts;
    if (framebuffer == NULL || out == NULL) {
        return 0;
    }
    for (i = 0; i < SSSV_SCENE_SLOTS; ++i) {
        SssvSceneSlot* slot = &g_slots[i];
        for (attempts = 0; attempts < 16; ++attempts) {
            uint32_t s1 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
            const void* key;
            SssvSceneSnapshot value;
            uint32_t s2;
            if ((s1 & 1u) != 0u) {
                continue;
            }
            if (s1 == 0u) {
                break;
            }
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            memset(&value, 0, sizeof(value));
            key = __atomic_load_n(&slot->framebuffer, __ATOMIC_RELAXED);
#define SSSV_SCENE_LOAD_FIELD(name) \
    value.name = __atomic_load_n(&slot->value.name, __ATOMIC_RELAXED)
            SSSV_SCENE_LOAD_FIELD(valid);
            SSSV_SCENE_LOAD_FIELD(source);
            SSSV_SCENE_LOAD_FIELD(scene_state);
            SSSV_SCENE_LOAD_FIELD(overlay_state);
            SSSV_SCENE_LOAD_FIELD(controller_connected);
            SSSV_SCENE_LOAD_FIELD(title_counter);
            SSSV_SCENE_LOAD_FIELD(press_window);
            SSSV_SCENE_LOAD_FIELD(press_drawn);
            SSSV_SCENE_LOAD_FIELD(logo_spin);
            SSSV_SCENE_LOAD_FIELD(newscaster_index);
            SSSV_SCENE_LOAD_FIELD(scene_timer);
            SSSV_SCENE_LOAD_FIELD(level);
            SSSV_SCENE_LOAD_FIELD(overlay_id);
            SSSV_SCENE_LOAD_FIELD(level_progress);
            SSSV_SCENE_LOAD_FIELD(input_mode);
            SSSV_SCENE_LOAD_FIELD(attract_state);
            SSSV_SCENE_LOAD_FIELD(camera_ui_state);
            SSSV_SCENE_LOAD_FIELD(overlay_menu0);
            SSSV_SCENE_LOAD_FIELD(initialisation_state);
            SSSV_SCENE_LOAD_FIELD(c0426);
            SSSV_SCENE_LOAD_FIELD(start_ready);
            SSSV_SCENE_LOAD_FIELD(pad);
            SSSV_SCENE_LOAD_FIELD(guard00c);
            SSSV_SCENE_LOAD_FIELD(guard020);
            SSSV_SCENE_LOAD_FIELD(transition_pending);
#undef SSSV_SCENE_LOAD_FIELD
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            s2 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
            if (s1 != s2 || (s2 & 1u) != 0u) {
                continue;
            }
            if (key != framebuffer) {
                break;
            }
            if (value.valid == 0u) {
                return 0;
            }
            *out = value;
            return 1;
        }
    }
    return 0;
}

static int same_emission_key(const SssvSceneSnapshot* a,
                             const SssvSceneSnapshot* b) {
    if (a->valid != b->valid) {
        return 0;
    }
    if (a->valid == 0u) {
        return 1;
    }
    if (a->source != b->source) {
        return 0;
    }
    if (a->source == SSSV_SCENE_SOURCE_OVERLAY1) {
        return a->scene_state == b->scene_state &&
               a->overlay_state == b->overlay_state &&
               a->logo_spin == b->logo_spin &&
               a->press_window == b->press_window &&
               a->press_drawn == b->press_drawn &&
               a->controller_connected == b->controller_connected &&
               a->start_ready == b->start_ready &&
               a->pad == b->pad &&
               a->transition_pending == b->transition_pending;
    }
    if (a->source == SSSV_SCENE_SOURCE_OVERLAY2) {
        return a->level == b->level &&
               a->overlay_id == b->overlay_id &&
               a->overlay_state == b->overlay_state;
    }
    return 0;
}

static int snapshot_matches_last(const SssvSceneSnapshot* snapshot) {
    return g_have_last && same_emission_key(&g_last_emitted, snapshot);
}

static void commit_emitted(const SssvSceneSnapshot* snapshot) {
    g_last_emitted = *snapshot;
    g_have_last = 1;
}

int sssv_native_scene_should_emit(const SssvSceneSnapshot* snapshot) {
    if (snapshot == NULL) {
        return 0;
    }
    if (snapshot_matches_last(snapshot)) {
        return 0;
    }
    commit_emitted(snapshot);
    return 1;
}

int sssv_native_scene_format_presented(const SssvSceneSnapshot* snapshot,
                                       uint32_t task_seq, uint64_t game_frame,
                                       char* out, size_t out_len) {
    char temp[768];
    SssvSceneSnapshot zero;
    const SssvSceneSnapshot* s;
    int written;
    size_t length;
    if (snapshot == NULL || out == NULL || out_len == 0u) {
        return 0;
    }
    if (snapshot->valid == 0u) {
        zero = empty_snapshot();
        s = &zero;
    } else {
        s = snapshot;
    }
    written = snprintf(
        temp, sizeof(temp),
        "SSSV_NATIVE_SCENE_PRESENTED frame=%llu seq=%u src=%u state=%u "
        "overlay_state=%u ctrl=%u tcnt=%u pwin=%u pdrawn=%u spin=%u "
        "nidx=%u timer=%u level=%u overlay_id=%u progress=%u input_mode=%u "
        "attract=%u camui=%u menu0=%u init=%u c0426=%u "
        "ready=%u pad=%u g00c=%u g020=%u pending=%u",
        (unsigned long long)game_frame, (unsigned)task_seq,
        (unsigned)s->source, (unsigned)s->scene_state,
        (unsigned)s->overlay_state, (unsigned)s->controller_connected,
        (unsigned)s->title_counter, (unsigned)s->press_window,
        (unsigned)s->press_drawn, (unsigned)s->logo_spin,
        (unsigned)s->newscaster_index, (unsigned)s->scene_timer,
        (unsigned)s->level, (unsigned)s->overlay_id,
        (unsigned)s->level_progress, (unsigned)s->input_mode,
        (unsigned)s->attract_state, (unsigned)s->camera_ui_state,
        (unsigned)s->overlay_menu0, (unsigned)s->initialisation_state,
        (unsigned)s->c0426, (unsigned)s->start_ready, (unsigned)s->pad,
        (unsigned)s->guard00c, (unsigned)s->guard020,
        (unsigned)s->transition_pending);
    if (written < 0 || (size_t)written >= sizeof(temp)) {
        return 0;
    }
    length = (size_t)written;
    if (out_len <= length) {
        return 0;
    }
    memcpy(out, temp, length + 1u);
    return 1;
}

int sssv_native_scene_emit_presented(const SssvSceneSnapshot* snapshot,
                                     uint32_t task_seq, uint64_t game_frame) {
    char line[768];
    if (snapshot == NULL || snapshot_matches_last(snapshot)) {
        return 0;
    }
    /* Format first and only commit the edge-trigger state after the line was
       actually emitted, so a format/print failure cannot lose a transition. */
    if (!sssv_native_scene_format_presented(snapshot, task_seq, game_frame,
                                            line, sizeof(line))) {
        return 0;
    }
    if (printf("%s\n", line) < 0) {
        return 0;
    }
    fflush(stdout);
    commit_emitted(snapshot);
    return 1;
}

void sssv_native_scene_reset_emitter(void) {
    g_last_emitted = empty_snapshot();
    g_have_last = 0;
}
