/*
 * One first-failure record for the native run.
 *
 * Every producer (DMA, ROM loader, graphics, scheduler, guest pump) records a
 * reason here. The first reason wins and is never overwritten, so the verdict
 * printed before shutdown and the verdict printed after shutdown agree. On
 * Horizon the record is protected by a libnx mutex; the host test build uses a
 * single-threaded no-op lock.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void sssv_run_state_reset(void);

/* Records the first failure. Returns 1 if this call recorded it, 0 if a
   failure was already present. Safe to call from any thread. */
int sssv_run_state_fail(const char* reason);

int sssv_run_state_failed(void);
uint32_t sssv_run_state_count(void);

/* Copies the first failure reason (never NULL) into out. */
void sssv_run_state_reason(char* out, size_t capacity);

#ifdef __cplusplus
}
#endif
