// SSSVRecomp-NX 2026-12-11 (T05b) — project-owned probe implementation.
//
// Only plain atomics and POD copies. No RT64 or Vulkan types cross this
// boundary, so the hooks can be called from the render, present, shader-cache
// and teardown threads without changing the pinned backend's ABI.

#include "t05b_probe.h"

#include <atomic>
#include <cstring>

namespace {
    // VkResult values used by the call sites (Vulkan 1.3 headers).
    constexpr int32_t kSuccess = 0;
    constexpr int32_t kSuboptimalKhr = 1000001003;

    struct PresentationCounters {
        std::atomic<uint32_t> acquireCalls{0};
        std::atomic<uint32_t> acquireSuccess{0};
        std::atomic<uint32_t> acquireSuboptimal{0};
        std::atomic<uint32_t> acquireFailed{0};
        std::atomic<uint32_t> presentCalls{0};
        std::atomic<uint32_t> presentSuccess{0};
        std::atomic<uint32_t> presentSuboptimal{0};
        std::atomic<uint32_t> presentFailed{0};
        std::atomic<uint32_t> presentSkipped{0};
        std::atomic<uint32_t> presentIdNotifications{0};
        std::atomic<uint32_t> updateScreenCalls{0};
        std::atomic<uint32_t> swapchainCreations{0};
        std::atomic<uint32_t> swapchainRecreations{0};
        std::atomic<uint32_t> swapchainDestructions{0};
        std::atomic<uint32_t> readbackCopies{0};
        std::atomic<uint32_t> readbackMaps{0};
        std::atomic<uint32_t> lastAcquireIndex{0};
        std::atomic<int32_t> lastAcquireResult{0};
        std::atomic<int32_t> lastPresentResult{0};
        std::atomic<uint32_t> acquiredIndexCounts[8];
        std::atomic<uint32_t> presentIndexCounts[8];

        PresentationCounters() {
            for (uint32_t i = 0; i < 8; i++) {
                acquiredIndexCounts[i].store(0, std::memory_order_relaxed);
                presentIndexCounts[i].store(0, std::memory_order_relaxed);
            }
        }
    };

    struct PipelineCounters {
        std::atomic<uint32_t> createdMask{0};
        std::atomic<uint32_t> selectedMask{0};
        std::atomic<uint32_t> executedMask{0};
        std::atomic<uint32_t> drawCalls{0};
        std::atomic<uint32_t> destroyed{0};
        std::atomic<uint32_t> epoch{0};
        std::atomic<const void *> pipelines[8];
        std::atomic<uint32_t> selectedCount[8];
        std::atomic<uint32_t> executedCount[8];
        std::atomic<uint32_t> recordCount{0};
        std::atomic<uint64_t> threadIds[8];
        std::atomic<uint64_t> durations[8];
        std::atomic<uint32_t> threadIndex[8];
        std::atomic<uint32_t> stateBits[8];
        std::atomic<uint32_t> success[8];

        PipelineCounters() {
            for (uint32_t i = 0; i < 8; i++) {
                pipelines[i].store(nullptr, std::memory_order_relaxed);
                selectedCount[i].store(0, std::memory_order_relaxed);
                executedCount[i].store(0, std::memory_order_relaxed);
                threadIds[i].store(0, std::memory_order_relaxed);
                durations[i].store(0, std::memory_order_relaxed);
                threadIndex[i].store(0, std::memory_order_relaxed);
                stateBits[i].store(0, std::memory_order_relaxed);
                success[i].store(0, std::memory_order_relaxed);
            }
        }
    };

    PresentationCounters g_presentation;
    PipelineCounters g_pipeline;

    uint32_t boundedIndex(uint32_t index) {
        return index < 8 ? index : 7;
    }

    void noteResult(int32_t result, std::atomic<uint32_t> &success, std::atomic<uint32_t> &suboptimal,
                    std::atomic<uint32_t> &failed) {
        if (result == kSuccess) {
            success.fetch_add(1, std::memory_order_acq_rel);
        }
        else if (result == kSuboptimalKhr) {
            suboptimal.fetch_add(1, std::memory_order_acq_rel);
        }
        else {
            failed.fetch_add(1, std::memory_order_acq_rel);
        }
    }
}

extern "C" void sssvnx_t05b_present_note_acquire(uint32_t index, int32_t result) {
    g_presentation.acquireCalls.fetch_add(1, std::memory_order_acq_rel);
    noteResult(result, g_presentation.acquireSuccess, g_presentation.acquireSuboptimal, g_presentation.acquireFailed);
    // The out-parameter is undefined on failure; never attribute an index then.
    if ((result == kSuccess) || (result == kSuboptimalKhr)) {
        g_presentation.lastAcquireIndex.store(index, std::memory_order_release);
        g_presentation.acquiredIndexCounts[boundedIndex(index)].fetch_add(1, std::memory_order_acq_rel);
    }
    g_presentation.lastAcquireResult.store(result, std::memory_order_release);
}

extern "C" void sssvnx_t05b_present_note_present(uint32_t index, int32_t result) {
    g_presentation.presentCalls.fetch_add(1, std::memory_order_acq_rel);
    noteResult(result, g_presentation.presentSuccess, g_presentation.presentSuboptimal, g_presentation.presentFailed);
    g_presentation.lastPresentResult.store(result, std::memory_order_release);
    if ((result == kSuccess) || (result == kSuboptimalKhr)) {
        g_presentation.presentIndexCounts[boundedIndex(index)].fetch_add(1, std::memory_order_acq_rel);
    }
}

extern "C" void sssvnx_t05b_present_note_skip() {
    g_presentation.presentSkipped.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_note_present_id() {
    // Present-ID progress is recorded separately. It is not a presentation.
    g_presentation.presentIdNotifications.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_note_update_screen() {
    g_presentation.updateScreenCalls.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_note_swapchain(uint32_t recreate) {
    if (recreate != 0) {
        g_presentation.swapchainRecreations.fetch_add(1, std::memory_order_acq_rel);
    }
    else {
        g_presentation.swapchainCreations.fetch_add(1, std::memory_order_acq_rel);
    }
}

extern "C" void sssvnx_t05b_present_note_swapchain_destroy() {
    g_presentation.swapchainDestructions.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_note_readback_copy() {
    g_presentation.readbackCopies.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_note_readback_map() {
    g_presentation.readbackMaps.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_present_snapshot(T05bPresentationStats *out) {
    if (out == nullptr) {
        return;
    }

    std::memset(out, 0, sizeof(*out));
    out->acquireCalls = g_presentation.acquireCalls.load(std::memory_order_acquire);
    out->acquireSuccess = g_presentation.acquireSuccess.load(std::memory_order_acquire);
    out->acquireSuboptimal = g_presentation.acquireSuboptimal.load(std::memory_order_acquire);
    out->acquireFailed = g_presentation.acquireFailed.load(std::memory_order_acquire);
    out->presentCalls = g_presentation.presentCalls.load(std::memory_order_acquire);
    out->presentSuccess = g_presentation.presentSuccess.load(std::memory_order_acquire);
    out->presentSuboptimal = g_presentation.presentSuboptimal.load(std::memory_order_acquire);
    out->presentFailed = g_presentation.presentFailed.load(std::memory_order_acquire);
    out->presentSkipped = g_presentation.presentSkipped.load(std::memory_order_acquire);
    out->presentIdNotifications = g_presentation.presentIdNotifications.load(std::memory_order_acquire);
    out->updateScreenCalls = g_presentation.updateScreenCalls.load(std::memory_order_acquire);
    out->swapchainCreations = g_presentation.swapchainCreations.load(std::memory_order_acquire);
    out->swapchainRecreations = g_presentation.swapchainRecreations.load(std::memory_order_acquire);
    out->swapchainDestructions = g_presentation.swapchainDestructions.load(std::memory_order_acquire);
    out->readbackCopies = g_presentation.readbackCopies.load(std::memory_order_acquire);
    out->readbackMaps = g_presentation.readbackMaps.load(std::memory_order_acquire);
    out->lastAcquireIndex = g_presentation.lastAcquireIndex.load(std::memory_order_acquire);
    out->lastAcquireResult = g_presentation.lastAcquireResult.load(std::memory_order_acquire);
    out->lastPresentResult = g_presentation.lastPresentResult.load(std::memory_order_acquire);
    for (uint32_t i = 0; i < 8; i++) {
        out->acquiredIndexCounts[i] = g_presentation.acquiredIndexCounts[i].load(std::memory_order_acquire);
        out->presentIndexCounts[i] = g_presentation.presentIndexCounts[i].load(std::memory_order_acquire);
    }
}

extern "C" void sssvnx_t05b_pipeline_created(uint32_t index, uint32_t zCmp, uint32_t zUpd, uint32_t cvgAdd,
                                             uint32_t threadIndex, uint64_t threadId, uint32_t success,
                                             uint64_t durationUs, const void *pipeline) {
    if (index >= 8) {
        return;
    }

    g_pipeline.stateBits[index].store((zCmp & 1U) | ((zUpd & 1U) << 1) | ((cvgAdd & 1U) << 2), std::memory_order_release);
    g_pipeline.threadIndex[index].store(threadIndex, std::memory_order_release);
    g_pipeline.threadIds[index].store(threadId, std::memory_order_release);
    g_pipeline.durations[index].store(durationUs, std::memory_order_release);
    g_pipeline.success[index].store(success != 0 ? 1U : 0U, std::memory_order_release);
    g_pipeline.pipelines[index].store(success != 0 ? pipeline : nullptr, std::memory_order_release);
    if (success != 0) {
        g_pipeline.createdMask.fetch_or(1U << index, std::memory_order_acq_rel);
    }
    g_pipeline.recordCount.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_pipeline_selected(uint32_t index) {
    if (index >= 8) {
        return;
    }

    g_pipeline.selectedMask.fetch_or(1U << index, std::memory_order_acq_rel);
    g_pipeline.selectedCount[index].fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_pipeline_executed(const void *pipeline) {
    if (pipeline == nullptr) {
        return;
    }

    for (uint32_t i = 0; i < 8; i++) {
        if (g_pipeline.pipelines[i].load(std::memory_order_acquire) == pipeline) {
            g_pipeline.executedMask.fetch_or(1U << i, std::memory_order_acq_rel);
            g_pipeline.executedCount[i].fetch_add(1, std::memory_order_acq_rel);
            g_pipeline.drawCalls.fetch_add(1, std::memory_order_acq_rel);
            return;
        }
    }
}

extern "C" void sssvnx_t05b_pipeline_destroyed() {
    // Called after waitForPipelineCreation() in ~RasterShaderUber, so no
    // creation record can follow the clear. Pointer identity is only valid
    // within one uber generation; the epoch makes a rebuild visible.
    for (uint32_t i = 0; i < 8; i++) {
        g_pipeline.pipelines[i].store(nullptr, std::memory_order_release);
    }
    g_pipeline.createdMask.store(0, std::memory_order_release);
    g_pipeline.selectedMask.store(0, std::memory_order_release);
    g_pipeline.executedMask.store(0, std::memory_order_release);
    g_pipeline.destroyed.fetch_add(1, std::memory_order_acq_rel);
    g_pipeline.epoch.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t05b_pipeline_snapshot(T05bPipelineStats *out) {
    if (out == nullptr) {
        return;
    }

    std::memset(out, 0, sizeof(*out));
    out->createdMask = g_pipeline.createdMask.load(std::memory_order_acquire);
    out->selectedMask = g_pipeline.selectedMask.load(std::memory_order_acquire);
    out->executedMask = g_pipeline.executedMask.load(std::memory_order_acquire);
    out->drawCalls = g_pipeline.drawCalls.load(std::memory_order_acquire);
    out->destroyed = g_pipeline.destroyed.load(std::memory_order_acquire);
    out->epoch = g_pipeline.epoch.load(std::memory_order_acquire);
    out->entryCount = g_pipeline.recordCount.load(std::memory_order_acquire);

    for (uint32_t i = 0; i < 8; i++) {
        T05bPipelineState &entry = out->entries[i];
        entry.index = i;
        const uint32_t bits = g_pipeline.stateBits[i].load(std::memory_order_acquire);
        entry.zCmp = bits & 1U;
        entry.zUpd = (bits >> 1) & 1U;
        entry.cvgAdd = (bits >> 2) & 1U;
        entry.threadIndex = g_pipeline.threadIndex[i].load(std::memory_order_acquire);
        entry.threadId = g_pipeline.threadIds[i].load(std::memory_order_acquire);
        entry.durationUs = g_pipeline.durations[i].load(std::memory_order_acquire);
        entry.success = g_pipeline.success[i].load(std::memory_order_acquire);
        entry.selectedCount = g_pipeline.selectedCount[i].load(std::memory_order_acquire);
        entry.executedCount = g_pipeline.executedCount[i].load(std::memory_order_acquire);
    }
}
