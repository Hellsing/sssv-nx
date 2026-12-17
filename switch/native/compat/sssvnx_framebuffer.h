/* SSSV-NX game-side framebuffer consumer synchronization hook.
 *
 * Staged game code calls this immediately before an original CPU consumer
 * reads a game framebuffer (func_80298F1C_63C5BC, the overlay fade copy, the
 * pause-menu background copy and the mission-brief swap copy). The call never
 * changes original game logic: it only makes the source RDRAM framebuffer
 * hold the last presented N64-format RGBA5551 frame before the original copy.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Return values match framebuffer_sync.h: SSSV_FB_SYNC_OK (0),
   SSSV_FB_SYNC_FAILED (-1), SSSV_FB_SYNC_ABORTED (-2). Callers may ignore
   the result; the definition is the same extern "C" symbol. */
int sssv_native_framebuffer_sync_consumer(void* buffer);

#ifdef __cplusplus
}
#endif
