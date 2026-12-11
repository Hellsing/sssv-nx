// SSSVRecomp-NX 2026-12-12 (T06) - project-owned submit/present trace.
//
// Bounded, thread-safe diagnostics at the real Vulkan call sites. No RT64 or
// Vulkan headers are included here; results are passed as int32_t so the hook
// does not depend on the caller's header order.

#include "t06_trace.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace {
    constexpr int32_t kSuccess = 0;
    constexpr int32_t kSuboptimalKhr = 1000001003;
    constexpr int32_t kErrorOutOfDateKhr = -1000001004;
    constexpr int32_t kErrorDeviceLost = -4;

    constexpr uint32_t kLogViLimit = 96;
    constexpr uint32_t kLogPresentPathLimit = 24;
    constexpr uint32_t kLogSubmitSuccessLimit = 256;
    constexpr uint32_t kLogSubmitSetupLimit = 24;
    constexpr uint32_t kLogSubmitFailureLimit = 8;
    constexpr uint32_t kLogAcquireLimit = 16;
    constexpr uint32_t kLogPresentLimit = 24;
    constexpr uint32_t kLogUploadLimit = 24;

    std::mutex g_logMutex;
    std::atomic<uint32_t> g_logMask{SSSVNX_T06_LOG_ALL};

    std::atomic<uint32_t> g_submitCalls{0};
    std::atomic<uint32_t> g_submitFailures{0};
    std::atomic<uint32_t> g_submitDeviceLost{0};
    std::atomic<uint32_t> g_acquireCalls{0};
    std::atomic<uint32_t> g_acquireSuccess{0};
    std::atomic<uint32_t> g_acquireSuboptimal{0};
    std::atomic<uint32_t> g_acquireOutOfDate{0};
    std::atomic<uint32_t> g_acquireFailed{0};
    std::atomic<uint32_t> g_presentCalls{0};
    std::atomic<uint32_t> g_presentSuccess{0};
    std::atomic<uint32_t> g_presentSuboptimal{0};
    std::atomic<uint32_t> g_presentOutOfDate{0};
    std::atomic<uint32_t> g_presentDeviceLost{0};
    std::atomic<uint32_t> g_presentOther{0};
    std::atomic<uint32_t> g_swapchainCreates{0};
    std::atomic<uint32_t> g_swapchainRecreates{0};
    std::atomic<uint32_t> g_swapchainDestroys{0};
    std::atomic<uint32_t> g_viUpdates{0};
    std::atomic<int32_t> g_lastSubmitResult{0};
    std::atomic<int32_t> g_lastAcquireResult{0};
    std::atomic<int32_t> g_lastPresentResult{0};

    std::atomic<uint32_t> g_viLogs{0};
    std::atomic<uint32_t> g_presentPathLogs{0};
    std::atomic<uint32_t> g_submitSuccessLogs{0};
    std::atomic<uint32_t> g_submitFailureLogs{0};
    std::atomic<uint32_t> g_acquireLogs{0};
    std::atomic<uint32_t> g_presentLogs{0};
    std::atomic<uint32_t> g_presentFailureLogs{0};
    std::atomic<uint32_t> g_swapchainLogs{0};
    std::atomic<uint32_t> g_uploadLogs{0};

    thread_local const char *t_worker = "?";
    thread_local const char *t_phase = "?";

    const char *safe(const char *text) {
        return (text != nullptr) ? text : "?";
    }

    void logLine(const char *format, ...) {
        std::scoped_lock lock(g_logMutex);
        std::fputs("T06TRACE: ", stderr);
        va_list args;
        va_start(args, format);
        std::vfprintf(stderr, format, args);
        va_end(args);
        std::fputc('\n', stderr);
        std::fflush(stderr);
    }
}

extern "C" void sssvnx_t06_set_log_mask(uint32_t mask) {
    g_logMask.store(mask, std::memory_order_release);
}

extern "C" uint32_t sssvnx_t06_log_mask(void) {
    return g_logMask.load(std::memory_order_acquire);
}

extern "C" int sssvnx_t06_log_enabled(uint32_t bit) {
    return (g_logMask.load(std::memory_order_acquire) & bit) != 0;
}

extern "C" void sssvnx_t06_set_worker(const char *worker) {
    t_worker = safe(worker);
}

extern "C" void sssvnx_t06_set_phase(const char *phase) {
    t_phase = safe(phase);
}

extern "C" const char *sssvnx_t06_worker(void) {
    return t_worker;
}

extern "C" const char *sssvnx_t06_phase(void) {
    return t_phase;
}

extern "C" void sssvnx_t06_note_submit(int32_t result, uint32_t commandBufferCount,
                                       uint32_t waitSemaphoreCount, uint32_t signalSemaphoreCount) {
    const uint32_t sequence = g_submitCalls.fetch_add(1, std::memory_order_acq_rel) + 1;
    g_lastSubmitResult.store(result, std::memory_order_release);
    if (result != kSuccess) {
        g_submitFailures.fetch_add(1, std::memory_order_acq_rel);
        if (result == kErrorDeviceLost) {
            g_submitDeviceLost.fetch_add(1, std::memory_order_acq_rel);
        }
        if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_SUBMIT) &&
            (g_submitFailureLogs.fetch_add(1, std::memory_order_acq_rel) < kLogSubmitFailureLimit)) {
            logLine("submit #%u result=0x%08X worker=%s phase=%s cmd=%u wait=%u signal=%u",
                    sequence, uint32_t(result), t_worker, t_phase, commandBufferCount,
                    waitSemaphoreCount, signalSemaphoreCount);
        }
    }
    else {
        // Setup performs many uploads before the first VI present. Log those
        // sparsely, but keep every present/update/framebuffer-write submit.
        const bool interesting = (std::strstr(t_phase, "present") != nullptr) ||
                                 (std::strstr(t_phase, "fb-write") != nullptr) ||
                                 (std::strstr(t_phase, "update") != nullptr);
        const uint32_t logged = g_submitSuccessLogs.fetch_add(1, std::memory_order_acq_rel);
        if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_SUBMIT) &&
            (logged < (interesting ? kLogSubmitSuccessLimit : kLogSubmitSetupLimit))) {
            logLine("submit #%u ok worker=%s phase=%s cmd=%u wait=%u signal=%u",
                    sequence, t_worker, t_phase, commandBufferCount, waitSemaphoreCount,
                    signalSemaphoreCount);
        }
    }
}

extern "C" void sssvnx_t06_note_acquire(int32_t result, uint32_t index, uint32_t indexValid) {
    const uint32_t sequence = g_acquireCalls.fetch_add(1, std::memory_order_acq_rel) + 1;
    g_lastAcquireResult.store(result, std::memory_order_release);
    if (result == kSuccess) {
        g_acquireSuccess.fetch_add(1, std::memory_order_acq_rel);
    }
    else if (result == kSuboptimalKhr) {
        g_acquireSuboptimal.fetch_add(1, std::memory_order_acq_rel);
    }
    else if (result == kErrorOutOfDateKhr) {
        g_acquireOutOfDate.fetch_add(1, std::memory_order_acq_rel);
    }
    else {
        g_acquireFailed.fetch_add(1, std::memory_order_acq_rel);
    }

    bool shouldLog = false;
    if (result == kSuccess) {
        shouldLog = g_acquireLogs.fetch_add(1, std::memory_order_acq_rel) < kLogAcquireLimit;
    }
    else {
        shouldLog = g_acquireLogs.fetch_add(1, std::memory_order_acq_rel) < (kLogAcquireLimit + kLogSubmitFailureLimit);
    }
    if (shouldLog && sssvnx_t06_log_enabled(SSSVNX_T06_LOG_PRESENT)) {
        logLine("acquire #%u result=0x%08X index=%s%u", sequence, uint32_t(result),
                indexValid ? "" : "invalid:", indexValid ? index : 0);
    }
}

extern "C" void sssvnx_t06_note_present(int32_t result, uint32_t index) {
    const uint32_t sequence = g_presentCalls.fetch_add(1, std::memory_order_acq_rel) + 1;
    g_lastPresentResult.store(result, std::memory_order_release);
    if (result == kSuccess) {
        g_presentSuccess.fetch_add(1, std::memory_order_acq_rel);
    }
    else if (result == kSuboptimalKhr) {
        g_presentSuboptimal.fetch_add(1, std::memory_order_acq_rel);
    }
    else if (result == kErrorOutOfDateKhr) {
        g_presentOutOfDate.fetch_add(1, std::memory_order_acq_rel);
    }
    else if (result == kErrorDeviceLost) {
        g_presentDeviceLost.fetch_add(1, std::memory_order_acq_rel);
    }
    else {
        g_presentOther.fetch_add(1, std::memory_order_acq_rel);
    }

    bool shouldLog = false;
    if (result == kSuccess) {
        shouldLog = g_presentLogs.fetch_add(1, std::memory_order_acq_rel) < kLogPresentLimit;
    }
    else {
        shouldLog = g_presentFailureLogs.fetch_add(1, std::memory_order_acq_rel) < kLogSubmitFailureLimit;
    }
    if (shouldLog && sssvnx_t06_log_enabled(SSSVNX_T06_LOG_PRESENT)) {
        const char *kind = (result == kSuccess) ? "ok"
            : (result == kSuboptimalKhr) ? "suboptimal"
            : (result == kErrorOutOfDateKhr) ? "out-of-date"
            : (result == kErrorDeviceLost) ? "DEVICE-LOST"
            : "error";
        logLine("present #%u result=0x%08X %s index=%u", sequence, uint32_t(result), kind, index);
    }
}

extern "C" void sssvnx_t06_note_swapchain(uint32_t recreate) {
    if (recreate != 0) {
        g_swapchainRecreates.fetch_add(1, std::memory_order_acq_rel);
    }
    else {
        g_swapchainCreates.fetch_add(1, std::memory_order_acq_rel);
    }
    if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_PRESENT) &&
        (g_swapchainLogs.fetch_add(1, std::memory_order_acq_rel) < 16)) {
        logLine("swapchain %s", recreate != 0 ? "recreate" : "create");
    }
}

extern "C" void sssvnx_t06_note_swapchain_destroy(void) {
    g_swapchainDestroys.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void sssvnx_t06_note_vi(uint32_t updateId, uint32_t status, uint32_t origin, uint32_t width,
                                   uint32_t hstart, uint32_t vstart, uint32_t xscale, uint32_t yscale,
                                   uint32_t fbAddress, uint32_t fbWidth, uint32_t fbHeight, uint32_t fbSiz) {
    g_viUpdates.fetch_add(1, std::memory_order_acq_rel);
    if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_VI) &&
        (g_viLogs.fetch_add(1, std::memory_order_acq_rel) < kLogViLimit)) {
        logLine("vi #%u status=%08X origin=%08X width=%u hstart=%08X vstart=%08X xscale=%08X yscale=%08X "
                "fb=%08X fbw=%u fbh=%u siz=%u",
                updateId, status, origin, width, hstart, vstart, xscale, yscale,
                fbAddress, fbWidth, fbHeight, fbSiz);
    }
}

extern "C" void sssvnx_t06_note_present_path(uint32_t presentId, uint32_t workloadId, const char *path,
                                             uint32_t fbAddress, uint32_t fbWidth, uint32_t fbHeight,
                                             uint32_t fbSiz, uint32_t storageBytes,
                                             uint32_t targetWidth, uint32_t targetHeight, uint32_t targetFormat) {
    if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_PATH) &&
        (g_presentPathLogs.fetch_add(1, std::memory_order_acq_rel) < kLogPresentPathLimit)) {
        logLine("present-path present=%u workload=%u path=%s fb=%08X fbw=%u fbh=%u siz=%u "
                "storage=%u target=%ux%u targetFormat=%u worker=%s phase=%s",
                presentId, workloadId, safe(path), fbAddress, fbWidth, fbHeight, fbSiz,
                storageBytes, targetWidth, targetHeight, targetFormat, t_worker, t_phase);
    }
}

extern "C" void sssvnx_t06_note_upload(const char *what, uint32_t width, uint32_t height, uint32_t siz,
                                       uint32_t format, uint32_t bytes) {
    if (sssvnx_t06_log_enabled(SSSVNX_T06_LOG_UPLOAD) &&
        (g_uploadLogs.fetch_add(1, std::memory_order_acq_rel) < kLogUploadLimit)) {
        logLine("upload %s %ux%u siz=%u fmt=%u bytes=%u worker=%s phase=%s",
                safe(what), width, height, siz, format, bytes, t_worker, t_phase);
    }
}

extern "C" void sssvnx_t06_snapshot(T06TraceStats *out) {
    if (out == nullptr) {
        return;
    }

    std::memset(out, 0, sizeof(*out));
    out->submitCalls = g_submitCalls.load(std::memory_order_acquire);
    out->submitFailures = g_submitFailures.load(std::memory_order_acquire);
    out->submitDeviceLost = g_submitDeviceLost.load(std::memory_order_acquire);
    out->acquireCalls = g_acquireCalls.load(std::memory_order_acquire);
    out->acquireSuccess = g_acquireSuccess.load(std::memory_order_acquire);
    out->acquireSuboptimal = g_acquireSuboptimal.load(std::memory_order_acquire);
    out->acquireOutOfDate = g_acquireOutOfDate.load(std::memory_order_acquire);
    out->acquireFailed = g_acquireFailed.load(std::memory_order_acquire);
    out->presentCalls = g_presentCalls.load(std::memory_order_acquire);
    out->presentSuccess = g_presentSuccess.load(std::memory_order_acquire);
    out->presentSuboptimal = g_presentSuboptimal.load(std::memory_order_acquire);
    out->presentOutOfDate = g_presentOutOfDate.load(std::memory_order_acquire);
    out->presentDeviceLost = g_presentDeviceLost.load(std::memory_order_acquire);
    out->presentOther = g_presentOther.load(std::memory_order_acquire);
    out->swapchainCreates = g_swapchainCreates.load(std::memory_order_acquire);
    out->swapchainRecreates = g_swapchainRecreates.load(std::memory_order_acquire);
    out->swapchainDestroys = g_swapchainDestroys.load(std::memory_order_acquire);
    out->viUpdates = g_viUpdates.load(std::memory_order_acquire);
    out->lastSubmitResult = g_lastSubmitResult.load(std::memory_order_acquire);
    out->lastAcquireResult = g_lastAcquireResult.load(std::memory_order_acquire);
    out->lastPresentResult = g_lastPresentResult.load(std::memory_order_acquire);
}
