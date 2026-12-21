/* Optional user-supplied HD texture pack adapter for the native route. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSV_HD_CAT_WORLD (1u << 0)
#define SSSV_HD_CAT_HUD (1u << 1)
#define SSSV_HD_CAT_MENU (1u << 2)
#define SSSV_HD_CAT_TITLE (1u << 3)
#define SSSV_HD_CAT_FONT (1u << 4)

/* Queue a category-mask change from a GUI callback. Performs no disk I/O. */
void sssv_native_hd_request(uint32_t categories);

/* Process a queued mask change outside draw callbacks (before renderer draw
 * or after a GUI-only frame). Reads /switch/sssv-game/Textures/ only when the
 * requested category mask/root actually changes; mask 0 (stock default) never
 * accesses the directory or manifest. */
void sssv_native_hd_process_pending(void);

/* Immediate main-thread configuration transition (used by the deferred pump
 * and shutdown). Reads the pack only when the requested configuration changes. */
void sssv_native_hd_apply(uint32_t categories);

/* Draw/translation-thread lookup. Never performs disk I/O. Returns a stable
 * "__OTR__hdtex/..." string or NULL for stock fallback. */
const char* sssv_native_hd_resolve_texture(const void* addr, uint32_t w0);

uint32_t sssv_native_hd_revision(void);
void sssv_native_hd_shutdown(void);

#ifdef __cplusplus
}

namespace Fast {
class Interpreter;
}
/* Renderer-owner frame boundary: clears the SDK texture/resolved-resource
 * cache once after a category/pack revision transition. */
void sssv_native_hd_sync_renderer(Fast::Interpreter* interpreter);
#endif
