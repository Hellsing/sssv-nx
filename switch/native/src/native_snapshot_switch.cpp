/*
 * Switch backend for the diagnostic-only snapshot observer (M04A N08).
 *
 * Owns an independent SssvDiagStore for /switch/sssvnx-game/native-snapshot.log
 * and a dedicated low-priority libnx observer thread.  It never touches the
 * startup_diag store, the nxlink socket or stdout; the observer keeps writing
 * while the main thread or stdout is blocked.
 */

#include "native_snapshot.h"

#include <cstdio>
#include <cstring>

#include <switch.h>

#include "platform_diag_store.h"

namespace {

constexpr const char* kSnapshotPath = "/switch/sssvnx-game/native-snapshot.log";

SssvDiagStore g_store;
Thread g_thread;
int g_started = 0;

int SnapshotOpen(void* user, const char* path, const char* header, size_t header_len) {
    if (user != &g_store || path == nullptr ||
        std::strcmp(path, kSnapshotPath) != 0 || header == nullptr) {
        return -1;
    }
    sssv_diag_store_init(&g_store, sssv_switch_diag_fs_ops(), kSnapshotPath, nullptr);
    if (sssv_diag_store_open(&g_store, 1) != 0u) {
        return -1;
    }
    if (sssv_diag_store_write(&g_store, header, header_len) != 0u) {
        sssv_diag_store_close(&g_store);
        return -1;
    }
    return 0;
}

int SnapshotWriteLine(void* user, const char* line, size_t len) {
    if (user != &g_store || line == nullptr || len == 0u) {
        return -1;
    }
    return sssv_diag_store_write(&g_store, line, len) == 0u ? 0 : -1;
}

void SnapshotClose(void* user) {
    if (user == &g_store) {
        sssv_diag_store_close(&g_store);
    }
}

SssvSnapSink g_sink = {
    &g_store,
    SnapshotOpen,
    SnapshotWriteLine,
    SnapshotClose,
};

void ObserverThreadEntry(void* /*arg*/) {
    SssvSnapConfig config;
    sssv_snap_default_config(&config);
    char build[65];
    char run[65];
    std::snprintf(build, sizeof(build), "%s", sssv_native_snapshot_build_id());
    std::snprintf(run, sizeof(run), "%s", sssv_native_snapshot_run_id());
    (void)sssv_snap_observer_run(&g_sink, &config, build, run, kSnapshotPath);
}

char g_build_id[65] = "unknown";
char g_run_id[65] = "unset";

}  // namespace

/* Accessors keep the thread entry's arguments independent of the caller's
   stack/argv lifetime. */
extern "C" const char* sssv_native_snapshot_build_id(void) {
    return g_build_id;
}

extern "C" const char* sssv_native_snapshot_run_id(void) {
    return g_run_id;
}

extern "C" uint64_t sssv_snapshot_tick_ns(void) {
    return armTicksToNs(armGetSystemTick());
}

extern "C" void sssv_snapshot_sleep_ms(uint32_t ms) {
    svcSleepThread(static_cast<u64>(ms) * 1000000ULL);
}

extern "C" int sssv_native_snapshot_start(const char* build_id, const char* run_id) {
    if (g_started) {
        return 0;
    }
    std::snprintf(g_build_id, sizeof(g_build_id), "%s",
                  build_id != nullptr ? build_id : "unknown");
    std::snprintf(g_run_id, sizeof(g_run_id), "%s",
                  run_id != nullptr && run_id[0] != '\0' ? run_id : "unset");
    sssv_snap_reset();
    Result rc = threadCreate(&g_thread, ObserverThreadEntry, nullptr, nullptr,
                             0x10000, 0x38, -2);
    if (R_FAILED(rc)) {
        return -1;
    }
    rc = threadStart(&g_thread);
    if (R_FAILED(rc)) {
        (void)threadClose(&g_thread);
        return -2;
    }
    g_started = 1;
    return 0;
}

extern "C" void sssv_native_snapshot_stop(void) {
    if (!g_started) {
        return;
    }
    sssv_snap_observer_request_stop();
    s32 index = 0;
    Result rc = svcWaitSynchronization(&index, &g_thread.handle, 1, 2000000000ULL);
    if (R_SUCCEEDED(rc)) {
        (void)threadClose(&g_thread);
        /* Only a confirmed join re-arms start(); a timed-out observer may
           still be writing to g_store, so keep g_started set and refuse a
           conflicting restart instead of overwriting its handle/store. */
        g_started = 0;
    }
}
