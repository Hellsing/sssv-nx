/*
 * TDD RED stub: contracts only. Implemented in the GREEN stage.
 */

#include "startup_diag.h"

int sssv_diag_init(const SssvDiagSink* sink, const SssvDiagInfo* info) {
    (void)sink;
    (void)info;
    return SSSV_DIAG_OK;
}

void sssv_diag_shutdown(void) {
}

int sssv_diag_initialized(void) {
    return 0;
}

int sssv_diag_failed(void) {
    return 0;
}

const char* sssv_diag_failure_reason(void) {
    return "none";
}

void sssv_diag_record(SssvDiagCheckpoint point, int64_t value, int64_t extra) {
    (void)point;
    (void)value;
    (void)extra;
}

void sssv_diag_note(const char* key, const char* value) {
    (void)key;
    (void)value;
}

void sssv_diag_note_int(const char* key, int64_t value) {
    (void)key;
    (void)value;
}

int sssv_diag_parse_run_id(int argc, char** argv, char* out, size_t capacity) {
    (void)argc;
    (void)argv;
    (void)out;
    (void)capacity;
    return 0;
}

const char* sssv_diag_checkpoint_name(SssvDiagCheckpoint point) {
    (void)point;
    return "UNKNOWN";
}

int sssv_diag_checkpoint_is_valid(SssvDiagCheckpoint point) {
    (void)point;
    return 0;
}
