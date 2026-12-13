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
/* PI DMA from a user-supplied US 1.0 ROM image.                              */
/*                                                                            */
/* The game passes a ROM byte offset (the decomp's *_SegmentRomStart values)  */
/* as a u8*. The ROM is big-endian; this copy preserves the ROM bytes exactly. */
/* Byte order at a destination is a separate concern, tracked by N04/N05.     */
/* ------------------------------------------------------------------------- */

static u8* g_rom;
static size_t g_rom_size;
static int g_rom_attempted;
static int g_rom_warned;

static void load_rom_once(void) {
    if (g_rom_attempted) {
        return;
    }
    g_rom_attempted = 1;
    FILE* file = fopen("sdmc:/switch/sssv/rom.z64", "rb");
    if (file == NULL) {
        printf("SSSV_NATIVE_WARN rom_missing path=sdmc:/switch/sssv/rom.z64\n");
        fflush(stdout);
        return;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return;
    }
    const long size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return;
    }
    g_rom = (u8*)malloc((size_t)size);
    if (g_rom == NULL) {
        fclose(file);
        return;
    }
    g_rom_size = fread(g_rom, 1, (size_t)size, file);
    fclose(file);
    if (g_rom_size == 0) {
        free(g_rom);
        g_rom = NULL;
    } else {
        printf("SSSV_NATIVE_ROM loaded bytes=%zu\n", g_rom_size);
        fflush(stdout);
    }
}

s32 osPiStartDma(OSIoMesg* mb, s32 priority, s32 direction, u32 devAddr,
                 void* vAddr, u32 nbytes, OSMesgQueue* mq) {
    (void)priority;
    (void)direction;
    load_rom_once();
    if (g_rom == NULL || devAddr > g_rom_size || nbytes > g_rom_size - devAddr) {
        if (!g_rom_warned) {
            g_rom_warned = 1;
            printf("SSSV_NATIVE_WARN dma_unavailable offset=0x%lX bytes=%u\n",
                   (unsigned long)devAddr, (unsigned)nbytes);
            fflush(stdout);
        }
        memset(vAddr, 0, nbytes);
    } else {
        memcpy(vAddr, g_rom + devAddr, nbytes);
    }
    if (mb != NULL && mq != NULL) {
        osSendMesg(mq, (OSMesg)mb, OS_MESG_NOBLOCK);
    }
    return 0;
}

void osCreatePiManager(OSPri pri, OSMesgQueue* cmdQ, OSMesg* cmdBuf, int cmdMsgCnt) {
    (void)pri;
    (void)cmdQ;
    (void)cmdBuf;
    (void)cmdMsgCnt;
}
