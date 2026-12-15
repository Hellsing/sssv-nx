#pragma once

#include <stddef.h>
#include <stdint.h>
#include <setjmp.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t offset;
    uint32_t length;
    const unsigned char *data;
} TestRomSlice;

typedef struct {
    uintptr_t offset;
    void *destination;
    int32_t bytes;
    int valid;
    uint32_t matched_length;
} TestDmaCall;

#define TEST_DMA_LOG_MAX 32
#define TEST_LEVEL_FAIL_REASON_MAX 96

extern const TestRomSlice g_test_rom_slices[];
extern const size_t g_test_rom_slice_count;

extern TestDmaCall g_dma_calls[TEST_DMA_LOG_MAX];
extern unsigned g_dma_call_count;
extern unsigned g_dma_invalid_count;
extern int g_dma_abort_armed;
extern jmp_buf g_dma_abort_jmp;

extern int g_level_fail_calls;
extern char g_level_fail_reason[TEST_LEVEL_FAIL_REASON_MAX];

void test_reset_doubles(void);
void test_reset_dma_log(void);
void test_reset_level_fail(void);
void test_set_level_override(uintptr_t offset, const unsigned char *data,
                             uint32_t length);
void test_clear_level_override(void);

#ifdef __cplusplus
}
#endif
