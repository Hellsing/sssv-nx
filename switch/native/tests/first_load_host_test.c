/*
 * Host proof for the first Overlay-2 load consumers in staged src.us/sssv/init.c.
 *
 * This compiles the real staged ssv/init.c load_water_texture() against host
 * doubles for the linker ROM symbols and dma_read(). The DMA double copies the
 * real verified US 1.0 img_water slice (0x2200 bytes) exactly as
 * sssv_dma_transfer does, with no truncation. Two variants:
 *   - default: a canary immediately follows the declared destination buffer;
 *   - FIRST_LOAD_ASAN: real staged/pinned buffers/images.c is linked and
 *     AddressSanitizer instruments the actual global objects.
 *
 * The runner generates the img_water slice from the verified local ROM into
 * out/native/tests/first_load_host; no ROM bytes are embedded or committed.
 */

#include <stdint.h>
#include <stdarg.h>
#include <ultra64.h>

#include "common.h"

extern int printf(const char *format, ...);
extern void *memcpy(void *dst, const void *src, size_t n);
extern int memcmp(const void *a, const void *b, size_t n);
extern void *memset(void *dst, int c, size_t n);
extern const unsigned char g_rom_water_slice[0x2200];

void osSyncPrintf(const char *fmt, ...) {
    (void)fmt;
}

#ifndef SSSVNX_TEST_WATER_BYTES
#define SSSVNX_TEST_WATER_BYTES 2000
#endif

extern void load_water_texture(void);

/* The pinned ld symbols are absolute byte offsets. On the host, contiguous
   arrays with the exact same measured spans let the real staged subtraction
   produce the exact lengths without dereferencing the cartridge offsets. */
#pragma section(".sssv_rom_water$a", read, write)
#pragma section(".sssv_rom_water$b", read, write)
__declspec(allocate(".sssv_rom_water$a")) u8 _img_waterSegmentRomStart[0x2200];
__declspec(allocate(".sssv_rom_water$b")) u8 _img_waterSegmentRomEnd[1];

#pragma section(".sssv_rom_seg1$a", read, write)
#pragma section(".sssv_rom_seg1$b", read, write)
__declspec(allocate(".sssv_rom_seg1$a")) u8 _segment1SegmentRomStart[0x45EC0];
__declspec(allocate(".sssv_rom_seg1$b")) u8 _segment1SegmentRomEnd[1];

/* Dummy asset symbols referenced by the real staged init.c data table. */
u8 img_D_01034190_6DA60_i4__png[1];
u8 img_D_01033190_6CA60_i4__png[1];
u8 img_D_01034990_6E260_i4__png[1];

/* Symbols for the other real function in the staged TU (not called here). */
u8 gfxdlist[320000];
u8 *gSegment1Base;

#ifdef FIRST_LOAD_ASAN
/* gWaterTextureBuffer and the other buffers come from the real staged/pinned
   buffers/images.c translation unit. */
#else
#pragma section(".sssv_water_guard", read, write)
__declspec(allocate(".sssv_water_guard")) u8 gWaterTextureBuffer[SSSVNX_TEST_WATER_BYTES];
__declspec(allocate(".sssv_water_guard")) u8 sssvnx_water_canary[64];
#endif

#define ROM_WATER_BYTES 0x2200u
#define WATER_PREFIX_BYTES 2000u

static unsigned g_dma_calls;
static unsigned g_dma_bytes;
static const void *g_dma_dev;
static const void *g_dma_dest;

static void fail(const char *what) {
    printf("FAIL: %s\n", what);
}

void dma_read(u8 *devAddr, void *vAddr, s32 nbytes) {
    ++g_dma_calls;
    g_dma_dev = devAddr;
    g_dma_dest = vAddr;
    g_dma_bytes = (nbytes > 0) ? (unsigned)nbytes : 0u;
    if (nbytes < 0 || (unsigned)nbytes > ROM_WATER_BYTES) {
        fail("dma_read arguments out of range");
        return;
    }
    /* Match sssv_dma_transfer: copy exactly nbytes with no bounds clamp. */
    memcpy(vAddr, g_rom_water_slice, (size_t)nbytes);
}

int main(void) {
    int checks = 0;
    int failures = 0;
#ifdef FIRST_LOAD_ASAN
    const char *mode = "asan";
#else
    const char *mode = "canary";
#endif

#define CHECK(condition, what)            \
    do {                                  \
        ++checks;                         \
        if (!(condition)) {               \
            ++failures;                   \
            fail(what);                   \
        }                                 \
    } while (0)

#ifndef FIRST_LOAD_ASAN
    memset(sssvnx_water_canary, 0xA5, sizeof(sssvnx_water_canary));
    printf("layout water=%p canary=%p delta=%lld\n",
           (void *)gWaterTextureBuffer, (void *)sssvnx_water_canary,
           (long long)((uintptr_t)sssvnx_water_canary -
                       (uintptr_t)gWaterTextureBuffer));
    CHECK((uintptr_t)sssvnx_water_canary ==
              (uintptr_t)gWaterTextureBuffer + SSSVNX_TEST_WATER_BYTES,
          "canary is immediately adjacent to gWaterTextureBuffer");
#endif

    load_water_texture();

    CHECK(g_dma_calls == 1u, "load_water_texture issues exactly one DMA");
    CHECK(g_dma_bytes == ROM_WATER_BYTES, "img_water DMA length is 0x2200");
    CHECK(g_dma_dev == (const void *)_img_waterSegmentRomStart,
          "img_water DMA reads _img_waterSegmentRomStart");
    CHECK(g_dma_dest == (const void *)gWaterTextureBuffer,
          "img_water DMA destination is gWaterTextureBuffer");
    CHECK(memcmp(g_dma_dest, g_rom_water_slice, WATER_PREFIX_BYTES) == 0,
          "first 2000 bytes match the ROM img_water slice");

#ifdef FIRST_LOAD_ASAN
    CHECK(memcmp(g_dma_dest, g_rom_water_slice, ROM_WATER_BYTES) == 0,
          "all 0x2200 bytes match the ROM img_water slice");
#else
    {
        int intact = 1;
        size_t i;
        for (i = 0; i < sizeof(sssvnx_water_canary); ++i) {
            if (sssvnx_water_canary[i] != 0xA5) {
                intact = 0;
                break;
            }
        }
        CHECK(intact, "canary after gWaterTextureBuffer is intact");
    }
#endif

    printf("RESULT %s mode=%s checks=%d failures=%d declared_bytes=%u "
           "dma_bytes=%u\n",
           failures == 0 ? "PASS" : "FAIL", mode, checks, failures,
           (unsigned)SSSVNX_TEST_WATER_BYTES, g_dma_bytes);
    return failures == 0 ? 0 : 1;
#undef CHECK
}
