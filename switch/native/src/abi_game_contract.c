/*
 * Compile-time contract for the game-side data structures the native bridge
 * touches. This translation unit is intentionally part of both the game target
 * and the libultra compatibility target: a target that selects different
 * headers or flags must fail here, not at runtime.
 */

#include <stddef.h>
#include <stdint.h>

#include <ultra64.h>
#include <PR/gbi.h>
#include <PR/sched.h>

#include "structs.h"

#include "sssvnx_abi_contract.h"

/* OSScTask is written by the game into FrameContext.tasks[taskIdx]. The slot
   must be at least one full OSScTask and the stride must equal the slot. */
SSSVNX_ABI_ASSERT(sizeof(OSScTask) == 0xA0,
                  "OSScTask must be 160 bytes on the native LP64 target");
SSSVNX_ABI_ASSERT(sizeof(((FrameContext*)0)->tasks[0]) == sizeof(OSScTask),
                  "FrameContext task storage must be exactly one OSScTask");
SSSVNX_ABI_ASSERT(offsetof(FrameContext, tasks[1]) - offsetof(FrameContext, tasks[0]) ==
                      sizeof(OSScTask),
                  "FrameContext task slots must not overlap");
SSSVNX_ABI_ASSERT(offsetof(FrameContext, dl) >= 12 * sizeof(OSScTask),
                  "FrameContext.dl must follow all 12 task slots");
SSSVNX_ABI_ASSERT(sizeof(((FrameContext*)0)->framebuffer) == sizeof(uintptr_t),
                  "FrameContext.framebuffer must be a full-width host pointer");
