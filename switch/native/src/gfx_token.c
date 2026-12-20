/*
 * sssv-nx address tokens (N04/N05).
 *
 * N64 display lists carry 32-bit addresses. On 64-bit AArch64 the native host
 * pointer must survive at full width, so the game-visible 32-bit word becomes a
 * token:
 *
 *   * 0x00000000..0x0FFFFFFF  original segmented/absolute N64 token (unchanged)
 *   * 0x20000000..0x2FFFFFFF  project dynamic token for a host pointer
 *   * 0x80000000..0xFFFFFFFF  original absolute N64 KSEG token (unchanged)
 *
 * The registry maps a dynamic token back to the exact 64-bit host pointer. A
 * 64 KiB span is reserved per registered object so interior offsets (for
 * example &array[i]) resolve without a second registration. Static absolute
 * 0x80xxxxxx symbols are registered explicitly by the generated table.
 *
 * This file is Horizon-only (libnx mutex). The translation core and its host
 * proof do not depend on it.
 */

#include "gfx_token.h"

#include <switch.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "run_state.h"

#define SSSVNX_TOKEN_DYNAMIC_BASE 0x20000000u
#define SSSVNX_TOKEN_DYNAMIC_LIMIT 0x30000000u
#define SSSVNX_TOKEN_SPAN 0x10000u
#define SSSVNX_MAX_DYNAMIC_RANGES 4096
#define SSSVNX_MAX_STATIC_RANGES 1024
#define SSSVNX_MAX_SYMBOL_HOSTS 2048

typedef struct {
    uintptr_t host;
    uint32_t token;
    uint32_t span;
} DynamicRange;

typedef struct {
    uint32_t vram;
    uintptr_t host;
    uint32_t span;
} StaticRange;

typedef struct {
    uintptr_t host;
    uint32_t vram;
} SymbolHost;

static DynamicRange g_dynamic[SSSVNX_MAX_DYNAMIC_RANGES];
static size_t g_dynamic_count;
static StaticRange g_static[SSSVNX_MAX_STATIC_RANGES];
static size_t g_static_count;
static SymbolHost g_symbols[SSSVNX_MAX_SYMBOL_HOSTS];
static size_t g_symbol_count;

typedef struct {
    uintptr_t start;
    uintptr_t end;
} BigEndianRange;
static BigEndianRange g_big_endian[16];
static size_t g_big_endian_count;
static uint32_t g_next_token = SSSVNX_TOKEN_DYNAMIC_BASE;
static Mutex g_lock;
static int g_lock_ready;
static size_t g_low_pointer_count;

static void lock_registry(void) {
    if (!g_lock_ready) {
        mutexInit(&g_lock);
        g_lock_ready = 1;
    }
    mutexLock(&g_lock);
}

static void unlock_registry(void) {
    mutexUnlock(&g_lock);
}

void sssvnx_gfx_token_init(void) {
    lock_registry();
    g_dynamic_count = 0;
    g_static_count = 0;
    g_symbol_count = 0;
    g_big_endian_count = 0;
    g_next_token = SSSVNX_TOKEN_DYNAMIC_BASE;
    g_low_pointer_count = 0;
    unlock_registry();
}

static void* find_dynamic(uint32_t token) {
    size_t lo = 0;
    size_t hi = g_dynamic_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const DynamicRange* range = &g_dynamic[mid];
        if (token < range->token) {
            hi = mid;
        } else if (token >= range->token + range->span) {
            lo = mid + 1;
        } else {
            return (void*)(range->host + (token - range->token));
        }
    }
    return NULL;
}

static void* find_static(uint32_t token) {
    for (size_t i = 0; i < g_static_count; ++i) {
        const StaticRange* range = &g_static[i];
        if (token >= range->vram && token < range->vram + range->span) {
            return (void*)(range->host + (token - range->vram));
        }
    }
    return NULL;
}

static uint32_t register_dynamic_locked(uintptr_t host, uint32_t span) {
    for (size_t i = 0; i < g_dynamic_count; ++i) {
        const DynamicRange* range = &g_dynamic[i];
        if (host >= range->host && host < range->host + range->span) {
            return range->token + (uint32_t)(host - range->host);
        }
    }

    if (g_dynamic_count >= SSSVNX_MAX_DYNAMIC_RANGES) {
        printf("SSSV_NATIVE_FATAL token_registry_full count=%zu host=%p\n",
               g_dynamic_count, (void*)host);
        fflush(stdout);
        sssv_run_state_fail("token-registry-full");
        appletExit();
        return 0;
    }

    const uint32_t aligned_span =
        (span + (SSSVNX_TOKEN_SPAN - 1)) & ~(SSSVNX_TOKEN_SPAN - 1);
    if (g_next_token + aligned_span >= SSSVNX_TOKEN_DYNAMIC_LIMIT) {
        printf("SSSV_NATIVE_FATAL token_space_exhausted next=0x%08X span=0x%X\n",
               g_next_token, aligned_span);
        fflush(stdout);
        sssv_run_state_fail("token-space-exhausted");
        appletExit();
        return 0;
    }

    DynamicRange* range = &g_dynamic[g_dynamic_count++];
    range->host = host;
    range->token = g_next_token;
    range->span = aligned_span;
    g_next_token += aligned_span;

    if (host <= 0xFFFFFFFFu) {
        ++g_low_pointer_count;
        printf("SSSV_NATIVE_WARN token_low_pointer host=%p token=0x%08X\n",
               (void*)host, range->token);
        fflush(stdout);
    }
    return range->token;
}

uint32_t sssvnx_gfx_token_from_ptr(const void* ptr) {
    const uintptr_t value = (uintptr_t)ptr;
    if (value == 0) {
        return 0;
    }

    lock_registry();
    for (size_t i = 0; i < g_dynamic_count; ++i) {
        const DynamicRange* range = &g_dynamic[i];
        if (value >= range->host && value < range->host + range->span) {
            const uint32_t token = range->token + (uint32_t)(value - range->host);
            unlock_registry();
            return token;
        }
    }
    unlock_registry();

    /* Original absolute N64 KSEG token: pass through only when the value
       lies inside a registered static N64 VRAM range. Switch NRO/heap host
       pointers can also be below 4 GiB with the high bit set (for example
       0xCE......); a bare 0x80000000..0xFFFFFFFF test misclassifies them as
       KSEG tokens and emits a raw host pointer the resolver cannot map. */
    if (value <= 0xFFFFFFFFu) {
        int static_vram = 0;
        lock_registry();
        for (size_t i = 0; i < g_static_count; ++i) {
            const uintptr_t start = (uintptr_t)g_static[i].vram;
            if (value >= start && value < start + g_static[i].span) {
                static_vram = 1;
                break;
            }
        }
        unlock_registry();
        if (static_vram) {
            return (uint32_t)value;
        }
    }
    /* Project dynamic token (already interned). */
    if (value >= SSSVNX_TOKEN_DYNAMIC_BASE && value < SSSVNX_TOKEN_DYNAMIC_LIMIT) {
        return (uint32_t)value;
    }

    /* Everything else is a host pointer. This includes pointers below 4 GiB:
       a libnx NRO can be mapped low, and a low pointer whose high byte happens
       to be 0x01..0x0F must not be mistaken for a segmented N64 address. */
    lock_registry();
    const uint32_t token = register_dynamic_locked(value, SSSVNX_TOKEN_SPAN);
    unlock_registry();
    return token;
}

uint32_t sssvnx_gfx_token_from_ptr_exact(const void* ptr) {
    const uintptr_t value = (uintptr_t)ptr;
    if (value == 0) {
        return 0;
    }
    lock_registry();
    const uint32_t token = register_dynamic_locked(value, SSSVNX_TOKEN_SPAN);
    unlock_registry();
    return token;
}

void* sssvnx_gfx_resolve(uint32_t token) {
    if (token == 0) {
        return NULL;
    }
    lock_registry();
    void* result = find_static(token);
    if (result == NULL && token >= SSSVNX_TOKEN_DYNAMIC_BASE &&
        token < SSSVNX_TOKEN_DYNAMIC_LIMIT) {
        result = find_dynamic(token);
    }
    unlock_registry();
    return result;
}

void sssvnx_gfx_register_static(uint32_t vram, const void* host, size_t size) {
    if (vram == 0 || host == NULL || size == 0) {
        return;
    }
    lock_registry();
    if (g_static_count >= SSSVNX_MAX_STATIC_RANGES) {
        unlock_registry();
        printf("SSSV_NATIVE_FATAL static_token_table_full vram=0x%08X host=%p\n",
               vram, host);
        fflush(stdout);
        sssv_run_state_fail("static-token-table-full");
        appletExit();
        return;
    }
    StaticRange* range = &g_static[g_static_count++];
    range->vram = vram;
    range->host = (uintptr_t)host;
    range->span = (uint32_t)size;
    unlock_registry();
}

void sssvnx_gfx_register_be_range(const void* base, size_t bytes) {
    if (base == NULL || bytes == 0) {
        return;
    }
    const uintptr_t start = (uintptr_t)base;
    lock_registry();
    if (g_big_endian_count < sizeof(g_big_endian) / sizeof(g_big_endian[0])) {
        g_big_endian[g_big_endian_count].start = start;
        g_big_endian[g_big_endian_count].end = start + bytes;
        ++g_big_endian_count;
    } else {
        printf("SSSV_NATIVE_FATAL big_endian_table_full base=%p bytes=%zu\n", base, bytes);
        fflush(stdout);
        sssv_run_state_fail("big-endian-table-full");
        appletExit();
    }
    unlock_registry();
}

int sssvnx_gfx_is_big_endian(const void* target) {
    if (target == NULL) {
        return 0;
    }
    const uintptr_t value = (uintptr_t)target;
    lock_registry();
    for (size_t i = 0; i < g_big_endian_count; ++i) {
        if (value >= g_big_endian[i].start && value < g_big_endian[i].end) {
            unlock_registry();
            return 1;
        }
    }
    unlock_registry();
    return 0;
}

void sssvnx_gfx_register_symbol_host(uintptr_t host, uint32_t vram) {
    if (host == 0 || vram == 0) {
        return;
    }
    lock_registry();
    for (size_t i = 0; i < g_symbol_count; ++i) {
        if (g_symbols[i].host == host) {
            g_symbols[i].vram = vram;
            unlock_registry();
            return;
        }
    }
    if (g_symbol_count >= SSSVNX_MAX_SYMBOL_HOSTS) {
        unlock_registry();
        printf("SSSV_NATIVE_FATAL symbol_host_table_full host=%p\n", (void*)host);
        fflush(stdout);
        sssv_run_state_fail("symbol-host-table-full");
        appletExit();
        return;
    }
    g_symbols[g_symbol_count].host = host;
    g_symbols[g_symbol_count].vram = vram;
    ++g_symbol_count;
    unlock_registry();
}

/*
 * SEGMENT_OFFSET(a) in the original SDK is `(u32)a & 0x00ffffff`: the low 24
 * bits of a segmented N64 address. The game also applies it to a *host*
 * pointer (an image or vertex array symbol) before adding it to a segment
 * base. The original 24-bit offset is recovered from the registered symbol
 * table so `base + SEGMENT_OFFSET(img_x)` still lands on the same relative
 * position as the N64 build. A plain 32-bit N64 token falls back to masking.
 */
uint32_t sssvnx_segment_offset(uintptr_t value) {
    if (value == 0) {
        return 0;
    }
    lock_registry();
    for (size_t i = 0; i < g_symbol_count; ++i) {
        if (g_symbols[i].host == value) {
            const uint32_t vram = g_symbols[i].vram;
            unlock_registry();
            return vram & 0x00FFFFFFu;
        }
    }
    unlock_registry();
    return (uint32_t)value & 0x00FFFFFFu;
}

void sssvnx_gfx_token_report(void) {
    lock_registry();
    printf("SSSV_NATIVE_TOKENS dynamic=%zu static=%zu symbols=%zu big_endian=%zu next=0x%08X "
           "low_pointers=%zu\n",
           g_dynamic_count, g_static_count, g_symbol_count, g_big_endian_count, g_next_token,
           g_low_pointer_count);
    fflush(stdout);
    unlock_registry();
}
