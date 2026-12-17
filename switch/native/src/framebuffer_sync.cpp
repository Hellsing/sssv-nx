#include "framebuffer_sync.h"

#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>

extern "C" void sssv_native_gfx_mark_failure(const char* reason);

namespace {

std::mutex g_mutex;
std::condition_variable g_condition;
SssvFramebufferSyncServiceFn g_service = nullptr;
void* g_service_user = nullptr;
bool g_request_pending = false;
bool g_request_serviced = false;
bool g_aborted = false;
uint32_t g_request_owner = 0;
uint32_t g_request_generation = 0;
void* g_request_destination = nullptr;
int g_request_result = SSSV_FB_SYNC_FAILED;
char g_request_reason[192] = {0};

void CopyReason(char* destination, size_t destination_size, const char* source) {
    if (destination == nullptr || destination_size == 0u) {
        return;
    }
    if (source == nullptr) {
        source = "";
    }
    std::snprintf(destination, destination_size, "%s", source);
}

}  // namespace

extern "C" void sssv_native_framebuffer_sync_reset(void) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_service = nullptr;
    g_service_user = nullptr;
    g_request_pending = false;
    g_request_serviced = false;
    g_aborted = false;
    g_request_owner = 0;
    ++g_request_generation;
    g_request_destination = nullptr;
    g_request_result = SSSV_FB_SYNC_FAILED;
    g_request_reason[0] = '\0';
    g_condition.notify_all();
}

extern "C" void sssv_native_framebuffer_sync_set_service(
    SssvFramebufferSyncServiceFn service, void* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_service = service;
    g_service_user = user;
    g_condition.notify_all();
}

extern "C" void sssv_native_framebuffer_sync_abort(void) {
    /* Abort may be called from any thread. It only marks the handshake
       aborted and wakes both blocked consumers and the owner-side waiter;
       the consumer that owns an in-flight request waits for service_one() to
       finish before releasing its destination and reports ABORTED. */
    std::lock_guard<std::mutex> lock(g_mutex);
    g_aborted = true;
    g_condition.notify_all();
}

extern "C" int sssv_native_framebuffer_sync_consumer(void* destination) {
    char failure_reason[192] = {0};
    if (destination == nullptr) {
        sssv_native_gfx_mark_failure("fb-sync-null-destination");
        return SSSV_FB_SYNC_FAILED;
    }
    std::unique_lock<std::mutex> lock(g_mutex);
    /* Serialize consumers: wait until no other guest request owns the slot. */
    while (g_request_owner != 0u && !g_aborted) {
        g_condition.wait(lock);
    }
    if (g_aborted) {
        return SSSV_FB_SYNC_ABORTED;
    }
    if (g_service == nullptr) {
        lock.unlock();
        sssv_native_gfx_mark_failure("fb-sync-no-service");
        return SSSV_FB_SYNC_FAILED;
    }
    uint32_t my_generation = ++g_request_generation;
    if (my_generation == 0u) {
        my_generation = ++g_request_generation;
    }
    g_request_owner = my_generation;
    g_request_destination = destination;
    g_request_pending = true;
    g_request_serviced = false;
    g_request_result = SSSV_FB_SYNC_FAILED;
    g_request_reason[0] = '\0';
    while (g_request_pending) {
        if (g_aborted && !g_request_serviced) {
            g_request_pending = false;
            g_request_result = SSSV_FB_SYNC_ABORTED;
            g_request_reason[0] = '\0';
            break;
        }
        g_condition.wait(lock);
    }
    const int result = g_request_result;
    if (result != SSSV_FB_SYNC_OK) {
        CopyReason(failure_reason, sizeof(failure_reason), g_request_reason);
    }
    g_request_destination = nullptr;
    g_request_pending = false;
    g_request_serviced = false;
    g_request_owner = 0u;
    g_condition.notify_all();
    lock.unlock();
    if (result != SSSV_FB_SYNC_OK && result != SSSV_FB_SYNC_ABORTED) {
        sssv_native_gfx_mark_failure(
            failure_reason[0] != '\0' ? failure_reason : "fb-sync-failed");
    }
    return result;
}

extern "C" int sssv_native_framebuffer_sync_service_one(void) {
    std::unique_lock<std::mutex> lock(g_mutex);
    if (g_request_owner == 0u || !g_request_pending || g_request_serviced) {
        return 0;
    }
    const uint32_t generation = g_request_owner;
    if (g_service == nullptr) {
        g_request_result = SSSV_FB_SYNC_FAILED;
        CopyReason(g_request_reason, sizeof(g_request_reason),
                   "fb-sync-no-service");
        g_request_pending = false;
        g_condition.notify_all();
        return 1;
    }
    const SssvFramebufferSyncServiceFn service = g_service;
    void* const service_user = g_service_user;
    void* const destination = g_request_destination;
    g_request_serviced = true;
    lock.unlock();
    char reason[192] = {0};
    const int rc = service(service_user, destination, reason, sizeof(reason));
    lock.lock();
    if (g_request_owner != generation) {
        /* The request was reset/invalidated while service was running; never
           publish a result into a different request's slot. */
        return 1;
    }
    g_request_serviced = false;
    if (g_aborted) {
        g_request_result = SSSV_FB_SYNC_ABORTED;
        g_request_reason[0] = '\0';
    } else if (rc == SSSV_FB_SYNC_OK) {
        g_request_result = SSSV_FB_SYNC_OK;
        g_request_reason[0] = '\0';
    } else {
        g_request_result = SSSV_FB_SYNC_FAILED;
        CopyReason(g_request_reason, sizeof(g_request_reason),
                   reason[0] != '\0' ? reason : "fb-sync-service-failed");
    }
    g_request_pending = false;
    g_condition.notify_all();
    return 1;
}

extern "C" int sssv_native_framebuffer_sync_has_request(void) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return (g_request_owner != 0u && g_request_pending &&
            !g_request_serviced) ? 1 : 0;
}
