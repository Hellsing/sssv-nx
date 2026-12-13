/* Plain OSScTask description shared by the C task bridge and the C++ renderer
   owner. Fixed-width types only; no game or libultraship headers here. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SSSVNX_GFX_F3DEX = 0,
    SSSVNX_GFX_S2DEX = 1,
    SSSVNX_GFX_SPRITE2D = 2,
    SSSVNX_GFX_OTHER = 3,
};

typedef struct {
    const void* list;       /* start of the 8-byte GBI1 command stream */
    uint32_t list_bytes;    /* byte length, multiple of 8 */
    const void* framebuffer;/* game RDRAM framebuffer for this task */
    uint32_t flags;         /* OSScTask flags */
    int32_t task_type;      /* OSTask type (1 == graphics) */
    int32_t microcode;      /* SSSVNX_GFX_* */
} SssvNativeGfxTask;

int sssv_native_gfx_task_from_ossc(void* task, SssvNativeGfxTask* out);
const char* sssv_native_gfx_microcode_name(int microcode);
int sssv_native_gfx_ucode_is_s2dex(const void* text);
/* 0 F3DEX, 1 S2DEX, 2 Sprite2D, -1 unknown. */
int sssv_native_gfx_classify_ucode(const void* text);

#ifdef __cplusplus
}
#endif
