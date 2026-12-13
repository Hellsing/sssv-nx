/*
 * Controller hand-off between libultraship's 20-byte OSContPad and the game's
 * 6-byte N64 OSContPad.
 *
 * SDL owns events on the renderer/main thread. That thread writes LUS pads into
 * LUS-sized storage, converts the five game-visible fields, and publishes one
 * snapshot. The guest thread only copies that snapshot; it never calls SDL and
 * never writes the LUS struct into the game's array.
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

/* Called once from the game's osContInit. Returns 0 on success and writes the
   connected-port mask. */
int sssv_native_input_init(uint8_t* connected_mask);

/* Called by the renderer owner (main thread) after HandleEvents. */
void sssv_native_input_pump(void);

/* Called by the guest thread. Copies the latest snapshot. */
void sssv_native_input_snapshot(SssvPadInput pads[4], uint8_t* connected_mask);

#ifdef __cplusplus
}
#endif
