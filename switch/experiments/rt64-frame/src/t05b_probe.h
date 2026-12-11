// SSSVRecomp-NX 2026-12-11 (T05b) — project-owned presentation/pipeline probe.
//
// The patched RT64 and plume translation units call these hooks at the actual
// event sites. The counters live in a project-owned TU so the RT64 patch does
// not carry state, logging policy or teardown code. Every counter is written
// with a release-order atomic; the snapshot acquires the same state. This is a
// diagnostic surface, not a production renderer feature.

#pragma once

#include <cstdint>

struct T05bPresentationStats {
    uint32_t acquireCalls;
    uint32_t acquireSuccess;
    uint32_t acquireSuboptimal;
    uint32_t acquireFailed;
    uint32_t presentCalls;
    uint32_t presentSuccess;
    uint32_t presentSuboptimal;
    uint32_t presentFailed;
    uint32_t presentSkipped;
    uint32_t presentIdNotifications;
    uint32_t updateScreenCalls;
    uint32_t swapchainCreations;
    uint32_t swapchainRecreations;
    uint32_t swapchainDestructions;
    uint32_t readbackCopies;
    uint32_t readbackMaps;
    uint32_t lastAcquireIndex;
    int32_t lastAcquireResult;
    int32_t lastPresentResult;
    uint32_t acquiredIndexCounts[8];
    uint32_t presentIndexCounts[8];
};

struct T05bPipelineState {
    uint32_t index;
    uint32_t zCmp;
    uint32_t zUpd;
    uint32_t cvgAdd;
    uint32_t threadIndex;
    uint32_t success;
    uint32_t selectedCount;
    uint32_t executedCount;
    uint64_t threadId;
    uint64_t durationUs;
};

struct T05bPipelineStats {
    uint32_t createdMask;
    uint32_t selectedMask;
    uint32_t executedMask;
    uint32_t drawCalls;
    uint32_t entryCount;
    uint32_t destroyed;
    uint32_t epoch;
    T05bPipelineState entries[8];
};

extern "C" {
void sssvnx_t05b_present_note_acquire(uint32_t index, int32_t result);
void sssvnx_t05b_present_note_present(uint32_t index, int32_t result);
void sssvnx_t05b_present_note_skip();
void sssvnx_t05b_present_note_present_id();
void sssvnx_t05b_present_note_update_screen();
void sssvnx_t05b_present_note_swapchain(uint32_t recreate);
void sssvnx_t05b_present_note_swapchain_destroy();
void sssvnx_t05b_present_note_readback_copy();
void sssvnx_t05b_present_note_readback_map();
void sssvnx_t05b_present_snapshot(T05bPresentationStats *out);

void sssvnx_t05b_pipeline_created(uint32_t index, uint32_t zCmp, uint32_t zUpd, uint32_t cvgAdd,
                                  uint32_t threadIndex, uint64_t threadId, uint32_t success,
                                  uint64_t durationUs, const void *pipeline);
void sssvnx_t05b_pipeline_selected(uint32_t index);
void sssvnx_t05b_pipeline_executed(const void *pipeline);
void sssvnx_t05b_pipeline_destroyed();
void sssvnx_t05b_pipeline_snapshot(T05bPipelineStats *out);
}
