/*
 * TDD RED stub: contracts only. Implemented in the GREEN stage.
 */

#include "platform_logging.h"

#include <stddef.h>

int sssv_platform_log_init(SssvPlatformLog* log, const SssvPlatformLogOps* ops, void* user) {
    (void)ops;
    (void)user;
    if (log != NULL) {
        log->initialized = 1;
    }
    return 0;
}

void sssv_platform_log_shutdown(SssvPlatformLog* log) {
    (void)log;
}

const char* sssv_platform_log_status(const SssvPlatformLog* log) {
    (void)log;
    return "uninitialized";
}
