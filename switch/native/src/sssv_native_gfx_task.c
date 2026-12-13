/*
 * OSScTask -> plain description, for the native renderer hook (M04A N05).
 *
 * This translation unit is compiled as C against the game's own SDK headers so
 * the task layout is the game's, not a re-declaration. It deliberately has no
 * libultraship/C++ dependency: the renderer owner consumes the plain struct.
 */

#include "sssv_native_gfx_task.h"

#include <stddef.h>

#include <ultra64.h>
#include <PR/sched.h>

#include "structs.h"

/* The game writes an OSScTask through &FrameContext.tasks[idx]. Both sides of
   the bridge compile against the same headers; this is the compile-time proof. */
_Static_assert(sizeof(OSScTask) == 0xA0, "OSScTask must be 160 bytes on LP64");
_Static_assert(sizeof(((FrameContext *)0)->tasks[0]) == sizeof(OSScTask),
               "FrameContext task storage must hold one OSScTask");
_Static_assert(offsetof(FrameContext, tasks[1]) - offsetof(FrameContext, tasks[0]) ==
                   sizeof(OSScTask),
               "FrameContext task slots must not overlap");
_Static_assert(sizeof(((OSScTask *)0)->msg) == sizeof(void *),
               "OSScTask.msg must be a full-width completion pointer");

/* Distinct identifiers defined by libultra_native_extra.c; the game compares
   them and so does this bridge. No instruction bytes are involved. */
extern long long int gspF3DEX_fifoTextStart[1];
extern long long int gspSprite2DTextStart[1];
extern long long int gspSprite2D_fifoTextStart[1];
extern long long int gspS2DEX_fifoTextStart[1];
extern long long int gspF3DEX_fifoDataStart[1];

/* The translation arena is 1 MiB (131,072 uint64 words). One 8-byte GBI1
   packet becomes one 16-byte F3DGfx packet, so 512 KiB is the largest source
   list that can always fit. Fail at the boundary, not late in the arena. */
#define SSSVNX_GFX_MAX_BYTES 0x80000u /* 512 KiB */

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
        /* Legacy Sprite2D, not S2DEX. The pinned Fast3D tree has no executor. */
        out->microcode = SSSVNX_GFX_SPRITE2D;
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
        case SSSVNX_GFX_SPRITE2D:
            return "sprite2d";
        default:
            return "other";
    }
}

int sssv_native_gfx_classify_ucode(const void* text) {
    if (text == (const void*)gspF3DEX_fifoTextStart) {
        return SSSVNX_GFX_F3DEX;
    }
    if (text == (const void*)gspS2DEX_fifoTextStart) {
        return SSSVNX_GFX_S2DEX;
    }
    if (text == (const void*)gspSprite2DTextStart ||
        text == (const void*)gspSprite2D_fifoTextStart) {
        return SSSVNX_GFX_SPRITE2D;
    }
    return -1;
}

/* Legacy boolean classifier kept for the host translator's compatibility
   path: only S2DEX is true; Sprite2D is a different microcode. */
int sssv_native_gfx_ucode_is_s2dex(const void* text) {
    return text == (const void*)gspS2DEX_fifoTextStart;
}
