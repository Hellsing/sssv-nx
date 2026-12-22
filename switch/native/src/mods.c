/*
 * Optional enhancement snapshot and shared input policy.
 *
 * All fields are packed into one atomic 64-bit word so the guest render and
 * scheduler threads always observe a coherent validated snapshot. No file,
 * ImGui or SDL access lives in this module.
 */
#include "sssvnx_mods.h"

#include <stddef.h>

#if defined(_MSC_VER)
/* MSVC host-test build only (single-threaded): the production target is
   devkitA64 GCC, which uses the __atomic path below. */
static uint32_t mods_atomic_load(const uint32_t* p) {
    return *(const volatile uint32_t*)p;
}
static void mods_atomic_store(uint32_t* p, uint32_t v) {
    *(volatile uint32_t*)p = v;
}
static uint32_t mods_atomic_fetch_or(uint32_t* p, uint32_t v) {
    const uint32_t old = *(volatile uint32_t*)p;
    *(volatile uint32_t*)p = old | v;
    return old;
}
static uint64_t mods_atomic_load64(const uint64_t* p) {
    return *(const volatile uint64_t*)p;
}
static uint64_t mods_atomic_exchange64(uint64_t* p, uint64_t v) {
    const uint64_t old = *(volatile uint64_t*)p;
    *(volatile uint64_t*)p = v;
    return old;
}
#else
static uint32_t mods_atomic_load(const uint32_t* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static void mods_atomic_store(uint32_t* p, uint32_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}
static uint32_t mods_atomic_fetch_or(uint32_t* p, uint32_t v) {
    return __atomic_fetch_or(p, v, __ATOMIC_ACQ_REL);
}
static uint64_t mods_atomic_load64(const uint64_t* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static uint64_t mods_atomic_exchange64(uint64_t* p, uint64_t v) {
    return __atomic_exchange_n(p, v, __ATOMIC_ACQ_REL);
}
#endif

#define SSSV_MODS_PACK_VERSION 1u
#define SSSV_MODS_PACK_SHIFT 4u

#define SSSV_BTN_START 0x1000u
#define SSSV_BTN_B 0x4000u
#define SSSV_BTN_A 0x8000u

#define SSSV_DETAIL_FALLBACK_MATRICES 200u
#define SSSV_DETAIL_EXTENDED_SCALE 4u

/* One 64-bit word: bits 0..31 are the legacy mod snapshot, bits 32..63 are
   the validated HD category flags. Start from the same enhanced defaults the
   settings menu publishes, with fast-forward still inactive at 1x until the
   Toggle shortcut is pressed. */
#define SSSV_MODS_DEFAULT_LEGACY_PACKED \
    ((SSSV_MODS_PACK_VERSION << 28) | \
     (SSSV_MODS_DEFAULT_TITLE_BUTTONS << 0) | \
     (SSSV_MODS_DEFAULT_SKIP_STARTUP << 4) | \
     (0u << 8) | \
     (SSSV_MODS_DEFAULT_ANIMAL_DETAIL << 12) | \
     ((uint32_t)SSSV_MODS_DEFAULT_FAST_FORWARD_RATE << 16) | \
     (SSSV_MODS_DEFAULT_FAST_FORWARD_MODE << 20) | \
     (SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING << 24))
#define SSSV_MODS_DEFAULT_HD_PACKED \
    ((SSSV_MODS_DEFAULT_HD << 0) | \
     (SSSV_MODS_DEFAULT_HD << 8) | \
     (SSSV_MODS_DEFAULT_HD << 16))
static uint64_t g_snapshot_packed =
    ((uint64_t)SSSV_MODS_DEFAULT_HD_PACKED << 32) |
    (uint64_t)SSSV_MODS_DEFAULT_LEGACY_PACKED;

static uint32_t g_consumed_buttons[4];
static uint32_t g_ff_toggle;
static uint32_t g_ff_active;
static uint32_t g_ff_prev_held;
static uint32_t g_ff_suppress;

static uint32_t pack_snapshot(const SssvModsSnapshot* s) {
    uint32_t title = (s->title_buttons == SSSV_MODS_TITLE_PLUS_ONLY ||
                      s->title_buttons == SSSV_MODS_TITLE_PLUS_A_B)
                         ? s->title_buttons
                         : SSSV_MODS_DEFAULT_TITLE_BUTTONS;
    uint32_t skip = s->startup_skip <= SSSV_MODS_SKIP_PLUS_A
                        ? s->startup_skip
                        : SSSV_MODS_DEFAULT_SKIP_STARTUP;
    uint32_t detail = (s->animal_detail == SSSV_MODS_DETAIL_ORIGINAL ||
                       s->animal_detail == SSSV_MODS_DETAIL_EXTENDED)
                          ? s->animal_detail
                          : SSSV_MODS_DEFAULT_ANIMAL_DETAIL;
    uint32_t rate = SSSV_MODS_DEFAULT_FAST_FORWARD_RATE;
    if (s->fast_forward_rate == SSSV_MODS_FF_OFF) {
        rate = 0u;
    } else if (s->fast_forward_rate == SSSV_MODS_FF_2X) {
        rate = 2u;
    } else if (s->fast_forward_rate == SSSV_MODS_FF_4X) {
        rate = 4u;
    }
    uint32_t mode = (s->fast_forward_mode == SSSV_MODS_FF_MODE_HELD ||
                     s->fast_forward_mode == SSSV_MODS_FF_MODE_TOGGLE)
                        ? s->fast_forward_mode
                        : SSSV_MODS_DEFAULT_FAST_FORWARD_MODE;
    uint32_t binding = (s->fast_forward_binding == SSSV_MODS_FF_BIND_NONE ||
                        s->fast_forward_binding == SSSV_MODS_FF_BIND_MINUS)
                           ? s->fast_forward_binding
                           : SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING;
    return (SSSV_MODS_PACK_VERSION << 28) |
           (title << 0) | (skip << 4) | (0u << 8) | (detail << 12) |
           (rate << 16) | (mode << 20) | (binding << 24);
}

static uint32_t pack_hd(const SssvModsSnapshot* s) {
    uint32_t world = (s->hd_world == SSSV_MODS_HD_OFF ||
                      s->hd_world == SSSV_MODS_HD_ON)
                         ? s->hd_world
                         : SSSV_MODS_DEFAULT_HD;
    uint32_t interface = (s->hd_interface == SSSV_MODS_HD_OFF ||
                          s->hd_interface == SSSV_MODS_HD_ON)
                             ? s->hd_interface
                             : SSSV_MODS_DEFAULT_HD;
    uint32_t text = (s->hd_text == SSSV_MODS_HD_OFF ||
                     s->hd_text == SSSV_MODS_HD_ON)
                        ? s->hd_text
                        : SSSV_MODS_DEFAULT_HD;
    return (world << 0) | (interface << 8) | (text << 16);
}

static void unpack_snapshot(uint32_t packed, uint32_t hd, SssvModsSnapshot* out) {
    out->title_buttons = (uint8_t)((packed >> 0) & 0xFu);
    out->startup_skip = (uint8_t)((packed >> 4) & 0xFu);
    out->skip_cutscene = (uint8_t)((packed >> 8) & 0xFu);
    out->animal_detail = (uint8_t)((packed >> 12) & 0xFu);
    out->fast_forward_rate = (uint8_t)((packed >> 16) & 0xFu);
    out->fast_forward_mode = (uint8_t)((packed >> 20) & 0xFu);
    out->fast_forward_binding = (uint8_t)((packed >> 24) & 0xFu);
    out->hd_world = (uint8_t)((hd >> 0) & 0xFFu);
    out->hd_interface = (uint8_t)((hd >> 8) & 0xFFu);
    out->hd_text = (uint8_t)((hd >> 16) & 0xFFu);
}

static uint32_t load_snapshot(void) {
    return (uint32_t)mods_atomic_load64(&g_snapshot_packed);
}

void sssv_native_mods_set_snapshot(const SssvModsSnapshot* snapshot) {
    SssvModsSnapshot local;
    if (snapshot == NULL) {
        local.title_buttons = SSSV_MODS_DEFAULT_TITLE_BUTTONS;
        local.startup_skip = SSSV_MODS_DEFAULT_SKIP_STARTUP;
        local.skip_cutscene = 0u;
        local.animal_detail = SSSV_MODS_DEFAULT_ANIMAL_DETAIL;
        local.fast_forward_rate = SSSV_MODS_DEFAULT_FAST_FORWARD_RATE;
        local.fast_forward_mode = SSSV_MODS_DEFAULT_FAST_FORWARD_MODE;
        local.fast_forward_binding = SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING;
        local.hd_world = SSSV_MODS_DEFAULT_HD;
        local.hd_interface = SSSV_MODS_DEFAULT_HD;
        local.hd_text = SSSV_MODS_DEFAULT_HD;
    } else {
        local = *snapshot;
    }
    const uint32_t packed = pack_snapshot(&local);
    const uint32_t hd_packed = pack_hd(&local);
    const uint64_t combined = ((uint64_t)hd_packed << 32) | (uint64_t)packed;
    const uint64_t old_combined =
        mods_atomic_exchange64(&g_snapshot_packed, combined);
    const uint32_t old = (uint32_t)old_combined;
    const uint32_t old_cfg = old & 0x0FFF0000u;
    const uint32_t new_cfg = packed & 0x0FFF0000u;
    if (old_cfg != new_cfg ||
        local.fast_forward_rate == SSSV_MODS_FF_OFF ||
        local.fast_forward_binding == SSSV_MODS_FF_BIND_NONE) {
        /* Any rate/mode/binding change or disabling returns to 1x at once.
           The shortcut must be released before it can activate again. */
        mods_atomic_store(&g_ff_active, 0u);
        mods_atomic_store(&g_ff_toggle, 0u);
        mods_atomic_store(&g_ff_suppress, 1u);
    }
}

void sssv_native_mods_get_snapshot(SssvModsSnapshot* out) {
    if (out == NULL) {
        return;
    }
    const uint64_t combined = mods_atomic_load64(&g_snapshot_packed);
    unpack_snapshot((uint32_t)combined, (uint32_t)(combined >> 32), out);
}

void sssv_native_mods_fast_forward_input(int shortcut_held, int cancel_condition) {
    const uint32_t packed = load_snapshot();
    const uint32_t rate = (packed >> 16) & 0xFu;
    const uint32_t mode = (packed >> 20) & 0x1u;
    const uint32_t binding = (packed >> 24) & 0x1u;
    const int held = shortcut_held != 0 && rate != 0u && binding != 0u;
    if (cancel_condition != 0 || rate == 0u || binding == 0u) {
        mods_atomic_store(&g_ff_active, 0u);
        mods_atomic_store(&g_ff_toggle, 0u);
        mods_atomic_store(&g_ff_suppress, held ? 1u : 0u);
        mods_atomic_store(&g_ff_prev_held, held ? 1u : 0u);
        return;
    }
    if (mods_atomic_load(&g_ff_suppress) != 0u) {
        if (!held) {
            mods_atomic_store(&g_ff_suppress, 0u);
        }
        mods_atomic_store(&g_ff_active, 0u);
        mods_atomic_store(&g_ff_toggle, 0u);
        mods_atomic_store(&g_ff_prev_held, held ? 1u : 0u);
        return;
    }
    const uint32_t prev = mods_atomic_load(&g_ff_prev_held);
    if (mode == SSSV_MODS_FF_MODE_TOGGLE) {
        uint32_t toggle = mods_atomic_load(&g_ff_toggle);
        if (held && !prev) {
            toggle ^= 1u;
        }
        mods_atomic_store(&g_ff_toggle, toggle);
        mods_atomic_store(&g_ff_active, toggle);
    } else {
        mods_atomic_store(&g_ff_toggle, 0u);
        mods_atomic_store(&g_ff_active, held ? 1u : 0u);
    }
    mods_atomic_store(&g_ff_prev_held, held ? 1u : 0u);
}

void sssv_native_mods_fast_forward_reset(void) {
    mods_atomic_store(&g_ff_active, 0u);
    mods_atomic_store(&g_ff_toggle, 0u);
    mods_atomic_store(&g_ff_prev_held, 0u);
    mods_atomic_store(&g_ff_suppress, 0u);
}

int sssv_native_mods_fast_forward_active(void) {
    if (mods_atomic_load(&g_ff_active) == 0u) {
        return 0;
    }
    const uint32_t packed = load_snapshot();
    const uint32_t rate = (packed >> 16) & 0xFu;
    const uint32_t binding = (packed >> 24) & 0x1u;
    return (rate == 2u || rate == 4u) && binding != 0u ? 1 : 0;
}

int sssv_native_mods_fast_forward_speed(void) {
    if (!sssv_native_mods_fast_forward_active()) {
        return 1;
    }
    const uint32_t rate = (load_snapshot() >> 16) & 0xFu;
    return rate == 4u ? 4 : 2;
}

void sssv_native_mods_intro_input(uint32_t physical_buttons,
                                  uint32_t scene_state,
                                  uint32_t hold_guard,
                                  uint32_t timer,
                                  uint32_t popin_active,
                                  uint32_t logo_guard,
                                  uint32_t title_counter,
                                  uint32_t eeprom_fresh,
                                  uint32_t* out_buttons,
                                  uint32_t* out_skip_bypass) {
    (void)title_counter;
    const uint32_t packed = load_snapshot();
    const uint32_t title_mode = (packed >> 0) & 0xFu;
    const uint32_t skip_mode = (packed >> 4) & 0xFu;
    uint32_t buttons = physical_buttons;
    uint32_t skip_bypass = 0u;
    uint32_t consume = 0u;
    const uint32_t start_bit = physical_buttons & SSSV_BTN_START;
    const uint32_t a_bit = physical_buttons & SSSV_BTN_A;
    const uint32_t b_bit = physical_buttons & SSSV_BTN_B;

    /* Title screen: the existing press-start guard only acts in scene 3 once
       the logo pop-in guard and fade guard are clear. */
    if (title_mode == SSSV_MODS_TITLE_PLUS_A_B && scene_state == 3u &&
        logo_guard == 0u && popin_active == 0u) {
        if (start_bit == 0u && (a_bit != 0u || b_bit != 0u)) {
            buttons |= SSSV_BTN_START;
            buttons &= ~(a_bit | b_bit);
            consume |= (a_bit | b_bit);
        }
    }

    /* Startup logos/news: reuse the original safe transition guards. Only the
       fresh-save (EEPROM bit 0) branch is bypassed, and the EEPROM is never
       written or cleared here. */
    const int intro_state = scene_state == 0u || scene_state == 1u ||
                            scene_state == 2u || scene_state == 9u;
    const int safe_transition = scene_state != 7u && scene_state != 10u &&
                                scene_state != 3u && scene_state != 5u &&
                                hold_guard == 0u && popin_active == 0u &&
                                intro_state != 0 &&
                                !(scene_state == 0u && timer < 260u);
    if (safe_transition && eeprom_fresh != 0u && skip_mode != SSSV_MODS_SKIP_ORIGINAL) {
        if (start_bit != 0u) {
            skip_bypass = 1u;
        } else if (skip_mode == SSSV_MODS_SKIP_PLUS_A && a_bit != 0u) {
            buttons |= SSSV_BTN_START;
            buttons &= ~a_bit;
            consume |= a_bit;
            skip_bypass = 1u;
        }
    }
    if (consume != 0u) {
        sssv_native_mods_consume_buttons(0u, consume);
    }
    if (out_buttons != NULL) {
        *out_buttons = buttons;
    }
    if (out_skip_bypass != NULL) {
        *out_skip_bypass = skip_bypass;
    }
}

void sssv_native_mods_consume_buttons(uint32_t port, uint32_t button_mask) {
    if (port >= 4u || button_mask == 0u) {
        return;
    }
    mods_atomic_fetch_or(&g_consumed_buttons[port], button_mask);
}

uint32_t sssv_native_mods_filter_buttons(uint32_t port, uint32_t physical_buttons) {
    if (port >= 4u) {
        return physical_buttons;
    }
    uint32_t consumed = mods_atomic_load(&g_consumed_buttons[port]);
    if (consumed == 0u) {
        return physical_buttons;
    }
    /* Keep only still-held consumed bits latched; released bits clear the
       latch and are never suppressed again. */
    uint32_t still_held = consumed & physical_buttons;
    mods_atomic_store(&g_consumed_buttons[port], still_held);
    return physical_buttons & ~consumed;
}

void sssv_native_mods_reset_consumed(void) {
    for (uint32_t i = 0; i < 4u; ++i) {
        mods_atomic_store(&g_consumed_buttons[i], 0u);
    }
}

uint32_t sssv_native_mods_lod_threshold(uint32_t original_fov,
                                        uint32_t used_matrices) {
    const uint32_t packed = load_snapshot();
    const uint32_t detail = (packed >> 12) & 0xFu;
    if (detail != SSSV_MODS_DETAIL_EXTENDED) {
        return original_fov;
    }
    if (used_matrices >= SSSV_DETAIL_FALLBACK_MATRICES) {
        return original_fov;
    }
    if (original_fov > 0x3FFFFFFFu) {
        return original_fov;
    }
    return original_fov * SSSV_DETAIL_EXTENDED_SCALE;
}
