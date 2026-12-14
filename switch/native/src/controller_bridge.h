/*
 * Controller hand-off between libultraship's 20-byte OSContPad and the game's
 * 6-byte N64 OSContPad.
 *
 * SDL and libultraship controller mappings are single-owner main-thread state.
 * The main thread initializes the ControlDeck once before the game starts any
 * guest thread (sssv_native_input_preinit), then writes LUS pads into LUS-sized
 * storage, converts the five game-visible fields, and publishes one snapshot.
 * The guest thread only consumes the cached connection mask and copies that
 * snapshot; it never initializes or mutates libultraship / SDL state and never
 * writes the LUS struct into the game's array.
 */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SssvPadInput {
    uint16_t button;
    int8_t stick_x;
    int8_t stick_y;
    uint8_t err;
} SssvPadInput;

/* Called once on the renderer/main thread before the game entrypoint starts
   any guest threads. Initializes the LUS ControlDeck mappings and caches the
   connected-port mask. Returns 0 on success; repeated calls are idempotent. */
int sssv_native_input_preinit(void);

/* Called once from the game's osContInit (guest thread). Returns 0 only when
   main-thread preinit completed and writes the cached connected-port mask. It
   does not call into libultraship or SDL. */
int sssv_native_input_init(uint8_t* connected_mask);

/* Called by the renderer owner (main thread) after HandleEvents. */
void sssv_native_input_pump(void);

/* Called by the guest thread. Copies the latest snapshot. */
void sssv_native_input_snapshot(SssvPadInput pads[4], uint8_t* connected_mask);

#ifdef __cplusplus
}
#endif
