/* Host-side DisplayList storage for the actual staged main_10DC0.c callers.
 * Compiled with the same staged headers as main_10DC0.c so the struct offsets
 * (sprites[], usedSprites) are identical to the object under test. */
#include <ultra64.h>
#include <string.h>

#include "common.h"

static DisplayList g_test_display_list;
DisplayList* gDisplayListContext = &g_test_display_list;

void sssvnx_test_display_list_reset(void) {
    memset(&g_test_display_list, 0, sizeof(g_test_display_list));
}

s32 sssvnx_test_display_list_used_sprites(void) {
    return g_test_display_list.usedSprites;
}

uSprite* sssvnx_test_display_list_sprite(int index) {
    const int count = (int)(sizeof(g_test_display_list.sprites) /
                            sizeof(g_test_display_list.sprites[0]));
    if (index < 0 || index >= count) {
        return NULL;
    }
    return &g_test_display_list.sprites[index];
}
