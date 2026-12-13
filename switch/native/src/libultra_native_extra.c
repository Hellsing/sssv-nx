/*
 * Native libultra surface that the pinned game needs but libultraship does not
 * provide: the VI mode table, cache maintenance, the PI DMA path, and the
 * ucode identification symbols.
 *
 * The ucode arrays are identifiers, not executable MIPS. libultraship uses its
 * own Fast3D interpreter; the game only needs distinct addresses so its task
 * and gSPLoadUcode paths can be classified.
 */

#include <ultra64.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#include "sssvnx_rom.h"

s32 osTvType = OS_TV_NTSC;
s32 osRomType = 0;
s32 osResetType = 0;

#define SSSVNX_VI_MODE_COUNT 16
OSViMode osViModeTable[SSSVNX_VI_MODE_COUNT] = {
    [0] = {
        .type = OS_VI_NTSC_LPN1,
        .comRegs = { .ctrl = 0, .width = 320, .burst = 0, .vSync = 0x20,
                     .hSync = 0x07, .leap = 0, .hStart = 0x6C, .xScale = 0x100,
                     .vCurrent = 0 },
        .fldRegs = {
            { .origin = 0, .yScale = 0x400, .vStart = 0x21, .vBurst = 0, .vIntr = 2 },
            { .origin = 0, .yScale = 0x400, .vStart = 0x21, .vBurst = 0, .vIntr = 2 },
        },
    },
};

/* Distinct ucode identifiers. No instruction bytes are executed. */
long long int gspF3DEX_fifoTextStart[1] = { 0x46583344 };
long long int gspF3DEX_fifoDataStart[1] = { 0x46583344 };
long long int gspSprite2D_fifoTextStart[1] = { 0x53324458 };
long long int gspSprite2D_fifoDataStart[1] = { 0x53324458 };
long long int gspSprite2DTextStart[1] = { 0x533244 };
long long int gspSprite2DDataStart[1] = { 0x533244 };
long long int gspMainTextStart[1] = { 0x4D41494E };
long long int gspMainDataStart[1] = { 0x4D41494E };
long long int aspMainTextStart[1] = { 0x4153504D };
long long int aspMainDataStart[1] = { 0x4153504D };
long long int rspbootTextStart[1] = { 0x52535042 };
long long int rspbootTextEnd[1] = { 0x52535045 };

/* Controller Pak motor and AI frequency are not used by the title path; the
   game's audio thread is stubbed off on this route (N07). */
s32 osMotorStop(OSPfs* pfs) {
    (void)pfs;
    return 0;
}

s32 osMotorStart(OSPfs* pfs) {
    (void)pfs;
    return 0;
}

s32 osAiSetFrequency(u32 frequency) {
    return (s32)frequency;
}

/* Font glyph widths are a ROM asset, not a generated data segment. The link
   needs the symbol; boot text is not claimed correct until the asset pipeline
   stages it. */
u8 D_80154370[0x100] = { 0 };

/* The host provides osWritebackDCacheAll / osInvalDCache / osInvalICache
   (libultraship os_cache.cpp). Only osSetIntMask is missing. */
u32 osSetIntMask(u32 mask) {
    (void)mask;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* PI DMA from the verified US 1.0 ROM image.                                 */
/*                                                                            */
/* The game passes a ROM byte offset (the *_SegmentRomStart values, absolute  */
/* .set symbols) as a u8*. The contract implemented here is:                 */
/*   * devAddr/nbytes are unsigned byte offsets into the cartridge image;     */
/*   * the range is checked with overflow-safe arithmetic before any copy;    */
/*   * the ROM bytes are copied unchanged (the image stays big-endian);       */
/*   * exactly ONE completion message is posted per request, including a      */
/*     failed one, so dma_read() can never block forever;                     */
/*   * a failed read zeroes the destination and is counted as a run failure.  */
/* The original core/dma.c receives into a four-byte s32, which is only safe  */
/* because the N64 message word is 32 bits; the staged copy uses OSMesg.      */
/* ------------------------------------------------------------------------- */

s32 osPiStartDma(OSIoMesg* mb, s32 priority, s32 direction, u32 devAddr,
                 void* vAddr, u32 nbytes, OSMesgQueue* mq) {
    (void)priority;
    (void)direction;

    static u32 s_dma_failures;
    static u32 s_dma_logged;

    int status = 0;
    if (sssv_native_rom_load() != 0) {
        status = -1;
    } else if (vAddr == NULL && nbytes != 0) {
        status = -1;
    } else if (devAddr > sssv_native_rom_size() ||
               nbytes > sssv_native_rom_size() - devAddr) {
        status = -1;
    }

    if (status != 0) {
        ++s_dma_failures;
        if (s_dma_logged < 8) {
            ++s_dma_logged;
            printf("SSSV_NATIVE_DMA_REJECT offset=0x%08X bytes=%u rom=%u reason=%s failures=%u\n",
                   (unsigned)devAddr, (unsigned)nbytes, (unsigned)sssv_native_rom_size(),
                   sssv_native_rom_problem(), (unsigned)s_dma_failures);
            fflush(stdout);
        }
        if (vAddr != NULL && nbytes != 0) {
            memset(vAddr, 0, nbytes);
        }
    } else if (nbytes != 0) {
        if (sssv_native_rom_read(devAddr, vAddr, nbytes) != 0) {
            /* Cannot happen after the range check above; keep the contract
               explicit rather than copying from an unknown address. */
            memset(vAddr, 0, nbytes);
            ++s_dma_failures;
            status = -1;
        }
    }

    if (mq != NULL) {
        /* Blocking send: the queue is sized by the game to match its own
           request pattern (core/thread6.c creates the DMA queue with one
           slot and dma_read waits immediately). A full queue here would mean
           the caller issued overlapping reads, which the original PI manager
           would also have serialized. */
        if (osSendMesg(mq, (OSMesg)mb, OS_MESG_BLOCK) != 0) {
            printf("SSSV_NATIVE_FATAL dma_completion_dropped offset=0x%08X\n",
                   (unsigned)devAddr);
            fflush(stdout);
            appletExit();
        }
    }
    return status;
}

void osCreatePiManager(OSPri pri, OSMesgQueue* cmdQ, OSMesg* cmdBuf, int cmdMsgCnt) {
    (void)pri;
    (void)cmdQ;
    (void)cmdBuf;
    (void)cmdMsgCnt;
}
