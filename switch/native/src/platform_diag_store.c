/*
 * Direct-Horizon diagnostic file store (M04A N08).
 *
 * This translation unit is host-compilable and contains the real open/create/
 * write/flush/close decision sequence used on Switch. See the header for the
 * raw-Result and observer contract.
 */

#include "platform_diag_store.h"

#include <string.h>

void sssv_diag_store_set_existing_prefix(SssvDiagStore* store,
                                         const char* prefix) {
    if (store != NULL) {
        store->existing_prefix = prefix;
    }
}

static void record_failure(SssvDiagStore* s, SssvDiagFsOp op, SssvDiagFsResult rc) {
    if (rc == 0u) {
        return;
    }
    s->last_failure_op = op;
    if (s->first_failure_rc == 0u) {
        s->first_failure_rc = rc;
        s->first_failure_op = op;
    }
}

static void emit(SssvDiagStore* s, SssvDiagFsOp op, SssvDiagFsPhase phase,
                 SssvDiagFsResult rc, int64_t primary, int64_t secondary) {
    if (s != NULL && s->observer.on_event != NULL) {
        s->observer.on_event(s->observer.user, op, phase, rc, primary, secondary);
    }
}

static void close_fs_handle(SssvDiagStore* s) {
    if (s->fs_open) {
        if (s->ops != NULL && s->ops->close_fs != NULL) {
            s->ops->close_fs(s->ops->user, &s->fs);
        }
        s->fs_open = 0;
    }
}

void sssv_diag_store_init(SssvDiagStore* store, const SssvDiagFsOps* ops,
                          const char* fixed_path, const SssvDiagFsObserver* observer) {
    if (store == NULL) {
        return;
    }
    memset(store, 0, sizeof(*store));
    store->ops = ops;
    store->fixed_path = fixed_path;
    if (observer != NULL) {
        store->observer = *observer;
    }
}

SssvDiagFsResult sssv_diag_store_open(SssvDiagStore* store, int truncate_existing) {
    if (store == NULL || store->ops == NULL || store->fixed_path == NULL ||
        store->fixed_path[0] == '\0') {
        return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    }
    if (store->fs_open || store->file_open) {
        return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    }
    if (store->ops->open_sd_fs == NULL || store->ops->delete_file == NULL ||
        store->ops->create_file == NULL || store->ops->open_file == NULL ||
        store->ops->write_file == NULL || store->ops->flush_file == NULL ||
        store->ops->close_fs == NULL || store->ops->close_file == NULL) {
        return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    }

    /* Per-attempt operation state; sticky first failure remains in store. */
    store->fs_open = 0;
    store->file_open = 0;
    store->created_file = 0;
    store->stale_deleted = 0;
    store->offset = 0;
    store->actual_size = -1;
    store->actual_size_valid = 0;
    store->open_mode = 0;
    store->write_option = SSSV_DIAG_FS_WRITE_OPTION_FLUSH;
    store->write_option_flush_set = 1;
    store->write_calls = 0;
    store->last_fs_open_rc = 0;
    store->last_delete_rc = 0;
    store->last_create_rc = 0;
    store->last_open_rc = 0;
    store->last_write_rc = 0;
    store->last_flush_rc = 0;
    store->last_get_size_rc = 0;
    store->last_check_rc = 0;

    emit(store, SSSV_DIAG_FS_OP_FS_OPEN, SSSV_DIAG_FS_PHASE_ENTER, 0, 0, 0);
    SssvDiagFsResult rc = store->ops->open_sd_fs(store->ops->user, &store->fs);
    store->last_fs_open_rc = rc;
    emit(store, SSSV_DIAG_FS_OP_FS_OPEN, SSSV_DIAG_FS_PHASE_RETURN, rc, 0, 0);
    if (rc != 0u) {
        record_failure(store, SSSV_DIAG_FS_OP_FS_OPEN, rc);
        return rc;
    }
    store->fs_open = 1;

    /* Ownership pre-check: never delete/truncate an existing file (for
       example a user-supplied ROM with the same name) unless it carries our
       log header.  Missing files proceed to creation normally.  If a prefix
       is configured but the backend cannot read it, fail closed. */
    if (truncate_existing && store->existing_prefix != NULL) {
        if (store->ops->read_prefix == NULL) {
            record_failure(store, SSSV_DIAG_FS_OP_FILE_CHECK,
                           SSSV_DIAG_FS_RESULT_LOCAL_INVALID);
            close_fs_handle(store);
            return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
        }
        const size_t plen = strlen(store->existing_prefix);
        char prefix_buf[128];
        if (plen == 0 || plen > sizeof(prefix_buf)) {
            record_failure(store, SSSV_DIAG_FS_OP_FILE_CHECK,
                           SSSV_DIAG_FS_RESULT_LOCAL_INVALID);
            close_fs_handle(store);
            return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
        }
        emit(store, SSSV_DIAG_FS_OP_FILE_CHECK, SSSV_DIAG_FS_PHASE_ENTER, 0,
             (int64_t)plen, 0);
        uint64_t got = 0;
        rc = store->ops->read_prefix(store->ops->user, &store->fs,
                                     store->fixed_path, prefix_buf, plen, &got);
        if (rc == 0u && (got != plen ||
                         memcmp(prefix_buf, store->existing_prefix, plen) != 0)) {
            rc = SSSV_DIAG_FS_RESULT_FOREIGN_FILE;
        }
        store->last_check_rc = rc;
        emit(store, SSSV_DIAG_FS_OP_FILE_CHECK, SSSV_DIAG_FS_PHASE_RETURN, rc,
             (int64_t)got, 0);
        if (rc != 0u && rc != SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND) {
            record_failure(store, SSSV_DIAG_FS_OP_FILE_CHECK, rc);
            close_fs_handle(store);
            return rc;
        }
    }

    if (truncate_existing) {
        emit(store, SSSV_DIAG_FS_OP_FILE_DELETE, SSSV_DIAG_FS_PHASE_ENTER, 0, 0, 0);
        rc = store->ops->delete_file(store->ops->user, &store->fs, store->fixed_path);
        store->last_delete_rc = rc;
        emit(store, SSSV_DIAG_FS_OP_FILE_DELETE, SSSV_DIAG_FS_PHASE_RETURN, rc, 0, 0);
        if (rc == 0u) {
            store->stale_deleted = 1;
        } else if (rc != SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND) {
            record_failure(store, SSSV_DIAG_FS_OP_FILE_DELETE, rc);
            close_fs_handle(store);
            return rc;
        }
    }

    emit(store, SSSV_DIAG_FS_OP_FILE_CREATE, SSSV_DIAG_FS_PHASE_ENTER, 0, 0, 0);
    rc = store->ops->create_file(store->ops->user, &store->fs,
                                 store->fixed_path, 0, 0);
    store->last_create_rc = rc;
    emit(store, SSSV_DIAG_FS_OP_FILE_CREATE, SSSV_DIAG_FS_PHASE_RETURN, rc, 0, 0);
    if (rc != 0u) {
        record_failure(store, SSSV_DIAG_FS_OP_FILE_CREATE, rc);
        close_fs_handle(store);
        return rc;
    }
    store->created_file = 1;

    /* Horizon write-only open mode from libnx fsdev_open(): O_WRONLY maps to
       FsOpenMode_Write | FsOpenMode_Append. Without Append, a write that
       extends the zero-length file fails with 0x307202. */
    store->open_mode = SSSV_DIAG_FS_MODE_WRITE | SSSV_DIAG_FS_MODE_APPEND;
    emit(store, SSSV_DIAG_FS_OP_FILE_OPEN, SSSV_DIAG_FS_PHASE_ENTER, 0,
         (int64_t)store->open_mode, 0);
    rc = store->ops->open_file(store->ops->user, &store->fs, store->fixed_path,
                               store->open_mode, &store->file);
    store->last_open_rc = rc;
    emit(store, SSSV_DIAG_FS_OP_FILE_OPEN, SSSV_DIAG_FS_PHASE_RETURN, rc, 0, 0);
    if (rc != 0u) {
        record_failure(store, SSSV_DIAG_FS_OP_FILE_OPEN, rc);
        close_fs_handle(store);
        return rc;
    }
    store->file_open = 1;

    if (store->ops->get_size != NULL) {
        int64_t size = 0;
        SssvDiagFsResult size_rc = store->ops->get_size(store->ops->user, &store->file, &size);
        store->last_get_size_rc = size_rc;
        if (size_rc == 0u) {
            store->actual_size = size;
            store->actual_size_valid = 1;
        }
    }
    return 0u;
}

SssvDiagFsResult sssv_diag_store_write(SssvDiagStore* store, const char* bytes,
                                       size_t length) {
    if (store == NULL || bytes == NULL || length == 0u ||
        !store->file_open || store->ops == NULL || store->ops->write_file == NULL) {
        return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    }
    if (store->offset < 0 || length > (size_t)INT64_MAX ||
        store->offset > INT64_MAX - (int64_t)length) {
        return SSSV_DIAG_FS_RESULT_LOCAL_INVALID;
    }
    const int64_t write_offset = store->offset;
    emit(store, SSSV_DIAG_FS_OP_FILE_WRITE, SSSV_DIAG_FS_PHASE_ENTER, 0,
         write_offset, (int64_t)length);
    SssvDiagFsResult rc = store->ops->write_file(store->ops->user, &store->file,
                                                 write_offset, bytes,
                                                 (uint64_t)length,
                                                 store->write_option);
    store->last_write_rc = rc;
    ++store->write_calls;
    if (rc == 0u) {
        store->offset += (int64_t)length;
        if (!store->actual_size_valid || store->actual_size < store->offset) {
            store->actual_size = store->offset;
            store->actual_size_valid = 1;
        }
    } else {
        record_failure(store, SSSV_DIAG_FS_OP_FILE_WRITE, rc);
    }
    emit(store, SSSV_DIAG_FS_OP_FILE_WRITE, SSSV_DIAG_FS_PHASE_RETURN, rc,
         store->offset, (int64_t)length);
    return rc;
}

SssvDiagFsResult sssv_diag_store_flush(SssvDiagStore* store) {
    if (store == NULL || !store->file_open || store->ops == NULL ||
        store->ops->flush_file == NULL) {
        return SSSV_DIAG_FS_RESULT_LOCAL_STATE;
    }
    emit(store, SSSV_DIAG_FS_OP_FILE_FLUSH, SSSV_DIAG_FS_PHASE_ENTER, 0, 0, 0);
    SssvDiagFsResult rc = store->ops->flush_file(store->ops->user, &store->file);
    store->last_flush_rc = rc;
    if (rc != 0u) {
        record_failure(store, SSSV_DIAG_FS_OP_FILE_FLUSH, rc);
    }
    int64_t reported_size = -1;
    SssvDiagFsResult size_rc = 0;
    if (store->ops->get_size != NULL) {
        int64_t size = 0;
        size_rc = store->ops->get_size(store->ops->user, &store->file, &size);
        store->last_get_size_rc = size_rc;
        if (size_rc == 0u) {
            store->actual_size = size;
            store->actual_size_valid = 1;
            reported_size = size;
        }
    }
    emit(store, SSSV_DIAG_FS_OP_FILE_FLUSH, SSSV_DIAG_FS_PHASE_RETURN, rc,
         reported_size, (int64_t)size_rc);
    return rc;
}

void sssv_diag_store_close(SssvDiagStore* store) {
    if (store == NULL) {
        return;
    }
    if (store->file_open) {
        (void)sssv_diag_store_flush(store);
        if (store->ops != NULL && store->ops->close_file != NULL) {
            store->ops->close_file(store->ops->user, &store->file);
        }
        store->file_open = 0;
    }
    close_fs_handle(store);
}

const char* sssv_diag_store_op_name(SssvDiagFsOp op) {
    switch (op) {
        case SSSV_DIAG_FS_OP_FS_OPEN: return "FS_OPEN";
        case SSSV_DIAG_FS_OP_FILE_CHECK: return "FILE_CHECK";
        case SSSV_DIAG_FS_OP_FILE_DELETE: return "FILE_DELETE";
        case SSSV_DIAG_FS_OP_FILE_CREATE: return "FILE_CREATE";
        case SSSV_DIAG_FS_OP_FILE_OPEN: return "FILE_OPEN";
        case SSSV_DIAG_FS_OP_FILE_WRITE: return "FILE_WRITE";
        case SSSV_DIAG_FS_OP_FILE_FLUSH: return "FILE_FLUSH";
        default: return "UNKNOWN";
    }
}
