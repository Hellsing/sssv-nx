// SSSVRecomp-NX 2026-12-12 (T06) - project-owned submit/present trace.
//
// This is a local diagnostic surface used to localize the earliest failing
// Vulkan operation during the first native SSSV VI presentation. It is not a
// renderer feature and is compiled only when SSSVNX_T06_TRACE is defined.
//
// The hooks are plain C so the staged RT64 and Plume translation units can call
// them without pulling C++ ABI or RT64 types across the boundary. All state is
// atomic or thread-local; the log path is bounded so a lost device cannot
// produce an unbounded log.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Log category bits. Counters are always recorded; these only control output.
#define SSSVNX_T06_LOG_VI      0x00000001u
#define SSSVNX_T06_LOG_SUBMIT  0x00000002u
#define SSSVNX_T06_LOG_PRESENT 0x00000004u
#define SSSVNX_T06_LOG_UPLOAD  0x00000008u
#define SSSVNX_T06_LOG_PATH    0x00000010u
#define SSSVNX_T06_LOG_SNAP    0x00000020u
#define SSSVNX_T06_LOG_ALL     0xFFFFFFFFu

typedef struct T06TraceStats {
    uint32_t submitCalls;
    uint32_t submitFailures;
    uint32_t submitDeviceLost;
    uint32_t acquireCalls;
    uint32_t acquireSuccess;
    uint32_t acquireSuboptimal;
    uint32_t acquireOutOfDate;
    uint32_t acquireFailed;
    uint32_t presentCalls;
    uint32_t presentSuccess;
    uint32_t presentSuboptimal;
    uint32_t presentOutOfDate;
    uint32_t presentDeviceLost;
    uint32_t presentOther;
    uint32_t swapchainCreates;
    uint32_t swapchainRecreates;
    uint32_t swapchainDestroys;
    uint32_t viUpdates;
    int32_t lastSubmitResult;
    int32_t lastAcquireResult;
    int32_t lastPresentResult;
} T06TraceStats;

// Thread-local execution context. The worker name is set by RenderWorker::execute
// and the phase by the RT64 call site that is about to submit.
void sssvnx_t06_set_log_mask(uint32_t mask);
uint32_t sssvnx_t06_log_mask(void);
int sssvnx_t06_log_enabled(uint32_t bit);
void sssvnx_t06_set_worker(const char *worker);
void sssvnx_t06_set_phase(const char *phase);
const char *sssvnx_t06_worker(void);
const char *sssvnx_t06_phase(void);

// Actual Vulkan operation results.
void sssvnx_t06_note_submit(int32_t result, uint32_t commandBufferCount,
                            uint32_t waitSemaphoreCount, uint32_t signalSemaphoreCount);
void sssvnx_t06_note_acquire(int32_t result, uint32_t index, uint32_t indexValid);
void sssvnx_t06_note_present(int32_t result, uint32_t index);
void sssvnx_t06_note_swapchain(uint32_t recreate);
void sssvnx_t06_note_swapchain_destroy(void);

// Higher-level VI and present-path context.
void sssvnx_t06_note_vi(uint32_t updateId, uint32_t status, uint32_t origin, uint32_t width,
                        uint32_t hstart, uint32_t vstart, uint32_t xscale, uint32_t yscale,
                        uint32_t fbAddress, uint32_t fbWidth, uint32_t fbHeight, uint32_t fbSiz);
void sssvnx_t06_note_present_path(uint32_t presentId, uint32_t workloadId, const char *path,
                                  uint32_t fbAddress, uint32_t fbWidth, uint32_t fbHeight,
                                  uint32_t fbSiz, uint32_t storageBytes,
                                  uint32_t targetWidth, uint32_t targetHeight, uint32_t targetFormat);
void sssvnx_t06_note_upload(const char *what, uint32_t width, uint32_t height, uint32_t siz,
                            uint32_t format, uint32_t bytes);

void sssvnx_t06_snapshot(T06TraceStats *out);

#ifdef __cplusplus
}
#endif
