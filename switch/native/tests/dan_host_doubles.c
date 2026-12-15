/*
 * Host-only test doubles for the focused Dan selection/playback harness.
 * This file is never part of a production build. It provides the two shared
 * DMA scratch banks with canary guards, captures the real dan.c DMA/cache/sfx
 * calls, and defines the unrelated renderer symbols referenced by dan.c.
 */

#include <stdint.h>
#include <string.h>

#include <ultra64.h>
#include "common.h"
#include "sssvnx_gfx_token.h"

#define DAN_HOST_GUARD 32u

#if defined(_MSC_VER)
__declspec(align(16))
#else
_Alignas(16)
#endif
unsigned char sssvnx_host_bank0[DAN_HOST_GUARD + 0x1480u + DAN_HOST_GUARD];

#if defined(_MSC_VER)
__declspec(align(16))
#else
_Alignas(16)
#endif
unsigned char sssvnx_host_bank1[DAN_HOST_GUARD + 0x840u + DAN_HOST_GUARD];

typedef struct {
    uint32_t dma_calls;
    uint32_t last_dma_dev;
    uint32_t last_dma_bytes;
    uintptr_t last_dma_dest;
    uint32_t inval_calls;
    uintptr_t last_inval_addr;
    int32_t last_inval_bytes;
    uint32_t sfx_calls;
    int16_t last_sfx_id;
    int16_t last_sfx_volume;
    int16_t last_sfx_unused;
    float last_sfx_pitch;
} DanHostState;

static DanHostState g_host;

static u8 HostByte(uint32_t offset, uint32_t index) {
    return (u8)((offset + index * 29u + 7u) & 0xFFu);
}

void sssvnx_test_reset_host_state(void) {
    memset(&g_host, 0, sizeof(g_host));
}

uint32_t sssvnx_test_dma_calls(void) {
    return g_host.dma_calls;
}

uint32_t sssvnx_test_last_dma_dev(void) {
    return g_host.last_dma_dev;
}

uint32_t sssvnx_test_last_dma_bytes(void) {
    return g_host.last_dma_bytes;
}

uintptr_t sssvnx_test_last_dma_dest(void) {
    return g_host.last_dma_dest;
}

uint32_t sssvnx_test_inval_calls(void) {
    return g_host.inval_calls;
}

uintptr_t sssvnx_test_last_inval_addr(void) {
    return g_host.last_inval_addr;
}

int32_t sssvnx_test_last_inval_bytes(void) {
    return g_host.last_inval_bytes;
}

uint32_t sssvnx_test_sfx_calls(void) {
    return g_host.sfx_calls;
}

int16_t sssvnx_test_last_sfx_id(void) {
    return g_host.last_sfx_id;
}

int16_t sssvnx_test_last_sfx_volume(void) {
    return g_host.last_sfx_volume;
}

float sssvnx_test_last_sfx_pitch(void) {
    return g_host.last_sfx_pitch;
}

uintptr_t sssvnx_test_bank0_base(void) {
    return (uintptr_t)(sssvnx_host_bank0 + DAN_HOST_GUARD);
}

uintptr_t sssvnx_test_bank1_base(void) {
    return (uintptr_t)(sssvnx_host_bank1 + DAN_HOST_GUARD);
}

void sssvnx_test_reset_banks(void) {
    memset(sssvnx_host_bank0, 0xA5, sizeof(sssvnx_host_bank0));
    memset(sssvnx_host_bank1, 0xA5, sizeof(sssvnx_host_bank1));
}

int sssvnx_test_guards_intact(void) {
    uint32_t i;
    for (i = 0; i < DAN_HOST_GUARD; ++i) {
        if (sssvnx_host_bank0[i] != 0xA5u) {
            return 0;
        }
        if (sssvnx_host_bank0[DAN_HOST_GUARD + 0x1480u + i] != 0xA5u) {
            return 0;
        }
        if (sssvnx_host_bank1[i] != 0xA5u) {
            return 0;
        }
        if (sssvnx_host_bank1[DAN_HOST_GUARD + 0x840u + i] != 0xA5u) {
            return 0;
        }
    }
    return 1;
}

uint8_t sssvnx_test_bank_byte(int bank, uint32_t offset) {
    if (bank == 0) {
        if (offset >= 0x1480u) {
            return 0;
        }
        return sssvnx_host_bank0[DAN_HOST_GUARD + offset];
    }
    if (offset >= 0x840u) {
        return 0;
    }
    return sssvnx_host_bank1[DAN_HOST_GUARD + offset];
}

u8 sssvnx_test_expected_dma_byte(uint32_t dev_offset, uint32_t index) {
    return HostByte(dev_offset, index);
}

void dma_read(u8 *devAddr, void *vAddr, s32 nbytes) {
    const uint32_t off = (uint32_t)(uintptr_t)devAddr;
    uint32_t i;
    ++g_host.dma_calls;
    g_host.last_dma_dev = off;
    g_host.last_dma_bytes = nbytes > 0 ? (uint32_t)nbytes : 0u;
    g_host.last_dma_dest = (uintptr_t)vAddr;
    if (vAddr != NULL && nbytes > 0) {
        u8 *dst = (u8 *)vAddr;
        for (i = 0; i < (uint32_t)nbytes; ++i) {
            dst[i] = HostByte(off, i);
        }
    }
}

void osInvalDCache(void *vaddr, s32 nbytes) {
    ++g_host.inval_calls;
    g_host.last_inval_addr = (uintptr_t)vaddr;
    g_host.last_inval_bytes = nbytes;
}

void func_8032C508_73DBB8(s16 id, s16 volume, s16 unused, f32 pitch) {
    ++g_host.sfx_calls;
    g_host.last_sfx_id = id;
    g_host.last_sfx_volume = volume;
    g_host.last_sfx_unused = unused;
    g_host.last_sfx_pitch = pitch;
}

void func_80125FE0(Mtx *mtx, s32 xPos, s32 zPos, s32 yPos, s16 xRot, s16 yRot,
                   s32 xScale, s32 zScale, s32 yScale) {
    (void)mtx;
    (void)xPos;
    (void)zPos;
    (void)yPos;
    (void)xRot;
    (void)yRot;
    (void)xScale;
    (void)zScale;
    (void)yScale;
}

void func_8034C8F8_75DFA8(s16 arg0, s16 arg1, s16 arg2, s16 arg3, u8 *img,
                          s16 arg5, s16 arg6, s16 alpha, s16 red, s16 green,
                          s16 blue, s16 argB, u8 argC) {
    (void)arg0;
    (void)arg1;
    (void)arg2;
    (void)arg3;
    (void)img;
    (void)arg5;
    (void)arg6;
    (void)alpha;
    (void)red;
    (void)green;
    (void)blue;
    (void)argB;
    (void)argC;
}

void guTranslate(Mtx *m, float x, float y, float z) {
    (void)m;
    (void)x;
    (void)y;
    (void)z;
}

void guRotate(Mtx *m, float a, float x, float y, float z) {
    (void)m;
    (void)a;
    (void)x;
    (void)y;
    (void)z;
}

uint32_t sssvnx_gfx_token_from_ptr(const void *ptr) {
    return (uint32_t)(uintptr_t)ptr;
}

DisplayList *gDisplayListContext;
Gfx *gXluDL;
u8 *D_803A8370_7B9A20[2];

/* Renderer display-list identifiers referenced by dan.c's unused render path. */
Gfx D_0400BBC0_D35F0[1];
Gfx D_0400BF20_D3950[1];
Gfx D_0400CD48_D4778[1];
Gfx D_0400DFA0_D59D0[1];
Gfx D_0400E750_D6180[1];
Gfx D_0400E920_D6350[1];
Gfx D_0400EA20_D6450[1];
Gfx D_0400EB60_D6590[1];
Gfx D_0400ED28_D6758[1];
Gfx D_0400F0A0_D6AD0[1];
Gfx D_0400F1E0_D6C10[1];
Gfx D_0400F398_D6DC8[1];
Gfx D_0400F700_D7130[1];
Gfx D_0400FE60_D7890[1];
Gfx D_04010080_D7AB0[1];
Gfx D_040104C0_D7EF0[1];
Gfx D_04010710_D8140[1];
Gfx D_04010A70_D84A0[1];
Gfx D_04011868_D9298[1];
Gfx D_04012400_D9E30[1];
Gfx D_05000180_7F910[1];
Gfx D_050004E0_7FC70[1];
Gfx D_05000880_978A0[1];
Gfx D_05000F90_97FB0[1];
Gfx D_05001308_80A98[1];
Gfx D_05001390_983B0[1];
Gfx D_050016D0_80E60[1];
Gfx D_05001A30_811C0[1];
Gfx D_05002828_81FB8[1];
Gfx D_050033C0_82B50[1];
Gfx D_05004650_83DE0[1];
Gfx D_05004E00_84590[1];
Gfx D_05004FD0_84760[1];
