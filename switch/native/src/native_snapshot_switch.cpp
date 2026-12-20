/*
 * Switch backend for the diagnostic-only snapshot observer (M04A N08).
 *
 * Owns an independent SssvDiagStore for /switch/sssv-game/native-snapshot.log
 * and a dedicated low-priority libnx observer thread.  It never touches the
 * startup_diag store, the nxlink socket or stdout; the observer keeps writing
 * while the main thread or stdout is blocked.
 */

#include "native_snapshot.h"

#include <cstdio>
#include <cstring>

#include <switch.h>

#include "platform_diag_store.h"
#include "sssvnx_paths.h"

namespace {

constexpr const char* kSnapshotPath = SSSVNX_SNAPSHOT_LOG_PATH;

SssvDiagStore g_store;
Thread g_thread;
int g_started = 0;
uint32_t g_sink_close_calls = 0;

void PublishStoreFailure(uint32_t last_rc, uint32_t last_op) {
    uint32_t first_rc = g_store.first_failure_rc;
    uint32_t first_op = static_cast<uint32_t>(g_store.first_failure_op);
    if (first_rc == 0u && last_rc != 0u) {
        first_rc = last_rc;
        first_op = last_op;
    }
    sssv_snap_status_note_store_failure(first_rc, first_op, last_rc, last_op);
}

int SnapshotOpen(void* user, const char* path, const char* header, size_t header_len) {
    if (user != &g_store || path == nullptr ||
        std::strcmp(path, kSnapshotPath) != 0 || header == nullptr) {
        return -1;
    }
    sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_OPEN);
    sssv_diag_store_init(&g_store, sssv_switch_diag_fs_ops(), kSnapshotPath, nullptr);
    sssv_diag_store_set_existing_prefix(&g_store, "SSSV-SNAP v1\n");
    const SssvDiagFsResult open_rc = sssv_diag_store_open(&g_store, 1);
    if (open_rc != 0u) {
        sssv_snap_status_note_open(SSSV_SNAP_OPEN_FAILED_STORE, 0u);
        PublishStoreFailure(open_rc, static_cast<uint32_t>(g_store.last_failure_op));
        return -1;
    }
    sssv_snap_status_note_open(SSSV_SNAP_OPEN_STORE, 0u);
    sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_HEADER);
    const SssvDiagFsResult header_rc = sssv_diag_store_write(&g_store, header, header_len);
    if (header_rc != 0u) {
        sssv_snap_status_note_open(SSSV_SNAP_OPEN_FAILED_HEADER, 0u);
        PublishStoreFailure(header_rc, static_cast<uint32_t>(g_store.last_failure_op));
        sssv_diag_store_close(&g_store);
        const uint32_t flush_rc = static_cast<uint32_t>(g_store.last_flush_rc);
        if (flush_rc != 0u) {
            PublishStoreFailure(flush_rc, static_cast<uint32_t>(g_store.last_failure_op));
        }
        sssv_snap_status_note_store_close(
            flush_rc, g_store.first_failure_rc,
            static_cast<uint32_t>(g_store.first_failure_op), 1u,
            g_sink_close_calls);
        return -1;
    }
    sssv_snap_status_note_open(SSSV_SNAP_OPEN_HEADER, 1u);
    return 0;
}

int SnapshotWriteLine(void* user, const char* line, size_t len) {
    if (user != &g_store || line == nullptr || len == 0u) {
        return -1;
    }
    const SssvDiagFsResult rc = sssv_diag_store_write(&g_store, line, len);
    if (rc != 0u) {
        PublishStoreFailure(rc, static_cast<uint32_t>(g_store.last_failure_op));
        return -1;
    }
    return 0;
}

void SnapshotClose(void* user) {
    if (user == &g_store) {
        sssv_snap_status_note_operation(SSSV_SNAP_OPERATION_CLOSE);
        sssv_diag_store_close(&g_store);
        ++g_sink_close_calls;
        const uint32_t flush_rc = static_cast<uint32_t>(g_store.last_flush_rc);
        if (flush_rc != 0u) {
            PublishStoreFailure(flush_rc, static_cast<uint32_t>(g_store.last_failure_op));
        }
        sssv_snap_status_note_store_close(
            flush_rc, g_store.first_failure_rc,
            static_cast<uint32_t>(g_store.first_failure_op), 1u,
            g_sink_close_calls);
    }
}

SssvSnapSink g_sink = {
    &g_store,
    SnapshotOpen,
    SnapshotWriteLine,
    SnapshotClose,
};

void ObserverThreadEntry(void* /*arg*/) {
    sssv_snap_status_note_entered();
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
        return -3;
    }
    sssv_snap_status_reset();
    sssv_snap_status_note_startup(SSSV_SNAP_STARTUP_STARTING, 0);
    g_sink_close_calls = 0;
    std::snprintf(g_build_id, sizeof(g_build_id), "%s",
                  build_id != nullptr ? build_id : "unknown");
    std::snprintf(g_run_id, sizeof(g_run_id), "%s",
                  run_id != nullptr && run_id[0] != '\0' ? run_id : "unset");
    sssv_snap_reset();
    Result rc = threadCreate(&g_thread, ObserverThreadEntry, nullptr, nullptr,
                             0x10000, 0x38, -2);
    if (R_FAILED(rc)) {
        sssv_snap_status_note_startup(SSSV_SNAP_STARTUP_FAILED, -1);
        return -1;
    }
    /* Publish startup success before the thread can become the status writer;
       a failed threadStart is corrected before returning to the caller. */
    sssv_snap_status_note_startup(SSSV_SNAP_STARTUP_STARTED, 0);
    rc = threadStart(&g_thread);
    if (R_FAILED(rc)) {
        sssv_snap_status_note_startup(SSSV_SNAP_STARTUP_FAILED, -2);
        (void)threadClose(&g_thread);
        return -2;
    }
    g_started = 1;
    return 0;
}

extern "C" int sssv_native_snapshot_stop(void) {
    if (!g_started) {
        return 0;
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
        sssv_snap_status_note_join(SSSV_SNAP_JOIN_COMPLETED);
        return 0;
    }
    sssv_snap_status_note_join(rc == 0xEA01u ? SSSV_SNAP_JOIN_TIMEOUT
                                             : SSSV_SNAP_JOIN_ERROR);
    return -1;
}
