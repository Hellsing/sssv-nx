#pragma once

/*
 * The original loader selects overlay 1 for ID 1 (menu/attract) and overlay 2
 * for ID 0 (gameplay). The decompiler named thread7's call after the overlay1
 * symbol, but both overlays share the same entry address in the original
 * binary. Keep the mapping explicit and host-testable.
 *
 * 1 = overlay 1 entry (func_80294E50_6384F0)
 * 2 = overlay 2 entry (func_80294E50_6A6500)
 */
static inline int sssv_overlay_entry_for_id(int overlay_id) {
    return overlay_id == 0 ? 2 : 1;
}
