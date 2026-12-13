/*
 * OSScTask -> plain description, for the native renderer hook (M04A N05).
 *
 * This translation unit is compiled as C against the game's own SDK headers so
 * the task layout is the game's, not a re-declaration. It deliberately has no
 * libultraship/C++ dependency: the renderer owner consumes the plain struct.
 */

#include "sssv_native_gfx_task.h"

#include <ultra64.h>
#include <PR/sched.h>

/* Distinct identifiers defined by libultra_native_extra.c; the game compares
   them and so does this bridge. No instruction bytes are involved. */
extern long long int gspF3DEX_fifoTextStart[1];
extern long long int gspSprite2DTextStart[1];
extern long long int gspSprite2D_fifoTextStart[1];
extern long long int gspF3DEX_fifoDataStart[1];

#define SSSVNX_GFX_MAX_BYTES 0x400000u /* 4 MiB: far above the 4000-command DL */

int sssv_native_gfx_task_from_ossc(void* task_ptr, SssvNativeGfxTask* out) {
    if (task_ptr == NULL || out == NULL) {
        return -1;
    }
    const OSScTask* task = (const OSScTask*)task_ptr;
    const OSTask_t* list = &task->list.t;

    out->list = list->data_ptr;
    out->list_bytes = list->data_size;
    out->framebuffer = task->framebuffer;
    out->flags = task->flags;
    out->task_type = (int)list->type;
    out->microcode = SSSVNX_GFX_OTHER;

    if (list->ucode == (u64*)gspSprite2DTextStart || list->ucode == (u64*)gspSprite2D_fifoTextStart) {
        out->microcode = SSSVNX_GFX_S2DEX;
    } else if (list->ucode == (u64*)gspF3DEX_fifoTextStart) {
        out->microcode = SSSVNX_GFX_F3DEX;
    }

    if (out->list == NULL) {
        return -2;
    }
    if (out->list_bytes == 0 || (out->list_bytes & 7u) != 0 ||
        out->list_bytes > SSSVNX_GFX_MAX_BYTES) {
        return -3;
    }
    return 0;
}

const char* sssv_native_gfx_microcode_name(int microcode) {
    switch (microcode) {
        case SSSVNX_GFX_F3DEX:
            return "f3dex";
        case SSSVNX_GFX_S2DEX:
            return "s2dex";
        default:
            return "other";
    }
}

/* Used by the translator's G_LOAD_UCODE classifier. Pointer identity is the
   same signal the game itself uses to choose its microcode. */
int sssv_native_gfx_ucode_is_s2dex(const void* text) {
    return text == (const void*)gspSprite2DTextStart ||
           text == (const void*)gspSprite2D_fifoTextStart;
}
