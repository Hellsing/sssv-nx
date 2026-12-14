#include "run_state.h"

#include <stdio.h>
#include <string.h>

#if defined(__SWITCH__)
#include <switch.h>
static Mutex g_lock;
static int g_lock_ready;
static void lock_state(void) {
    if (!g_lock_ready) {
        mutexInit(&g_lock);
        g_lock_ready = 1;
    }
    mutexLock(&g_lock);
}
static void unlock_state(void) {
    mutexUnlock(&g_lock);
}
#else
static void lock_state(void) {
}
static void unlock_state(void) {
}
#endif

static int g_failed;
static int g_diag_first;
static uint32_t g_count;
static char g_reason[192] = "none";

void sssv_run_state_reset(void) {
    lock_state();
    g_failed = 0;
    g_diag_first = 0;
    g_count = 0;
    snprintf(g_reason, sizeof(g_reason), "%s", "none");
    unlock_state();
}

void sssv_run_state_mark_diag_failure(void) {
    lock_state();
    if (!g_failed) {
        g_diag_first = 1;
    }
    unlock_state();
}

int sssv_run_state_diag_first(void) {
    int first;
    lock_state();
    first = g_diag_first;
    unlock_state();
    return first;
}

int sssv_run_state_fail(const char* reason) {
    int recorded = 0;
    lock_state();
    ++g_count;
    if (!g_failed) {
        g_failed = 1;
        snprintf(g_reason, sizeof(g_reason), "%s", reason != NULL ? reason : "unspecified");
        recorded = 1;
    }
    unlock_state();
    return recorded;
}

int sssv_run_state_failed(void) {
    int failed;
    lock_state();
    failed = g_failed;
    unlock_state();
    return failed;
}

uint32_t sssv_run_state_count(void) {
    uint32_t count;
    lock_state();
    count = g_count;
    unlock_state();
    return count;
}

void sssv_run_state_reason(char* out, size_t capacity) {
    if (out == NULL || capacity == 0) {
        return;
    }
    lock_state();
    snprintf(out, capacity, "%s", g_reason);
    unlock_state();
}
