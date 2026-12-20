/*
 * Direct-Horizon diagnostic file store (M04A N08).
 *
 * The file open/write/close decision logic lives here so host tests can run
 * the exact production sequence against a fake filesystem that enforces
 * Horizon's append-permission contract.  On Switch the callbacks wrap the
 * libnx filesystem IPC wrappers; on the host they are supplied by tests.
 *
 * Every raw 32-bit Horizon Result is retained in the store and forwarded to
 * an optional observer before any wrapper collapses it to -1.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __SWITCH__
#include <switch.h>
typedef FsFileSystem SssvDiagFsFileSystem;
typedef FsFile SssvDiagFsFile;
#else
typedef struct SssvDiagFsFileSystem {
    uintptr_t opaque;
} SssvDiagFsFileSystem;
typedef struct SssvDiagFsFile {
    uintptr_t opaque;
} SssvDiagFsFile;
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t SssvDiagFsResult;

/* Horizon open-mode bits (nx/include/switch/services/fs.h v4.12.0):
 *   FsOpenMode_Read = BIT(0), Write = BIT(1), Append = BIT(2). */
#define SSSV_DIAG_FS_MODE_READ   0x1u
#define SSSV_DIAG_FS_MODE_WRITE  0x2u
#define SSSV_DIAG_FS_MODE_APPEND 0x4u
#define SSSV_DIAG_FS_WRITE_OPTION_FLUSH 0x1u

#define SSSV_DIAG_FS_RESULT_PATH_NOT_FOUND 0x202u
#define SSSV_DIAG_FS_RESULT_FILE_EXTENSION_WITHOUT_APPEND 0x307202u
#define SSSV_DIAG_FS_RESULT_LOCAL_INVALID 0xE0000001u
#define SSSV_DIAG_FS_RESULT_LOCAL_STATE   0xE0000002u
#define SSSV_DIAG_FS_RESULT_FOREIGN_FILE  0xE0000003u

typedef enum SssvDiagFsOp {
    SSSV_DIAG_FS_OP_FS_OPEN = 1,
    SSSV_DIAG_FS_OP_FILE_CHECK,
    SSSV_DIAG_FS_OP_FILE_DELETE,
    SSSV_DIAG_FS_OP_FILE_CREATE,
    SSSV_DIAG_FS_OP_FILE_OPEN,
    SSSV_DIAG_FS_OP_FILE_WRITE,
    SSSV_DIAG_FS_OP_FILE_FLUSH,
    SSSV_DIAG_FS_OP_COUNT
} SssvDiagFsOp;

typedef enum SssvDiagFsPhase {
    SSSV_DIAG_FS_PHASE_ENTER = 1,
    SSSV_DIAG_FS_PHASE_RETURN = 2
} SssvDiagFsPhase;

typedef struct SssvDiagFsOps {
    void* user;
    SssvDiagFsResult (*open_sd_fs)(void* user, SssvDiagFsFileSystem* out);
    void (*close_fs)(void* user, SssvDiagFsFileSystem* fs);
    SssvDiagFsResult (*delete_file)(void* user, SssvDiagFsFileSystem* fs,
                                    const char* path);
    SssvDiagFsResult (*create_file)(void* user, SssvDiagFsFileSystem* fs,
                                    const char* path, int64_t size, uint32_t option);
    SssvDiagFsResult (*open_file)(void* user, SssvDiagFsFileSystem* fs,
                                  const char* path, uint32_t mode,
                                  SssvDiagFsFile* out);
    SssvDiagFsResult (*write_file)(void* user, SssvDiagFsFile* file,
                                   int64_t offset, const void* bytes,
                                   uint64_t length, uint32_t option);
    SssvDiagFsResult (*flush_file)(void* user, SssvDiagFsFile* file);
    SssvDiagFsResult (*get_size)(void* user, SssvDiagFsFile* file, int64_t* out);
    void (*close_file)(void* user, SssvDiagFsFile* file);
    /* Optional prefix read for ownership pre-check before truncation.  Returns
     * 0 on success (bytes_read may be shorter than cap), raw PATH_NOT_FOUND if
     * the file does not exist, or another raw error. */
    SssvDiagFsResult (*read_prefix)(void* user, SssvDiagFsFileSystem* fs,
                                    const char* path, void* out, size_t cap,
                                    uint64_t* bytes_read);
} SssvDiagFsOps;

typedef struct SssvDiagFsObserver {
    void* user;
    /* phase=ENTER: rc=0, primary/secondary are op-specific inputs.
       phase=RETURN: rc is the raw Result, primary/secondary are outputs. */
    void (*on_event)(void* user, SssvDiagFsOp op, SssvDiagFsPhase phase,
                     SssvDiagFsResult rc, int64_t primary, int64_t secondary);
} SssvDiagFsObserver;

typedef struct SssvDiagStore {
    const SssvDiagFsOps* ops;
    const char* fixed_path;
    SssvDiagFsFileSystem fs;
    SssvDiagFsFile file;
    int fs_open;
    int file_open;
    int created_file;
    int stale_deleted;
    int write_option_flush_set;
    int64_t offset;
    int64_t actual_size;
    int actual_size_valid;
    uint32_t open_mode;
    uint32_t write_option;
    uint64_t write_calls;
    SssvDiagFsResult last_fs_open_rc;
    SssvDiagFsResult last_delete_rc;
    SssvDiagFsResult last_create_rc;
    SssvDiagFsResult last_open_rc;
    SssvDiagFsResult last_write_rc;
    SssvDiagFsResult last_flush_rc;
    SssvDiagFsResult last_get_size_rc;
    SssvDiagFsResult last_check_rc;
    SssvDiagFsResult first_failure_rc;
    SssvDiagFsOp first_failure_op;
    SssvDiagFsOp last_failure_op;
    SssvDiagFsObserver observer;
    const char* existing_prefix;
} SssvDiagStore;

void sssv_diag_store_init(SssvDiagStore* store, const SssvDiagFsOps* ops,
                          const char* fixed_path, const SssvDiagFsObserver* observer);

/* Require an existing file at the fixed path to start with this exact prefix
 * before it may be deleted/truncated (when read_prefix is available).  A
 * foreign file fails closed and is left byte-for-byte untouched. */
void sssv_diag_store_set_existing_prefix(SssvDiagStore* store,
                                         const char* prefix);

/* Open/truncate the fixed path. Returns the raw Horizon Result (0 success). */
SssvDiagFsResult sssv_diag_store_open(SssvDiagStore* store, int truncate_existing);

/* Write a complete buffer at the tracked offset with FsWriteOption_Flush.
 * Advances offset only on success. Returns the raw Horizon Result. */
SssvDiagFsResult sssv_diag_store_write(SssvDiagStore* store, const char* bytes,
                                       size_t length);

/* Flush the open file and query its size where supported. Raw Result. */
SssvDiagFsResult sssv_diag_store_flush(SssvDiagStore* store);

/* Flush/close file then close the FsFileSystem handle. Idempotent. */
void sssv_diag_store_close(SssvDiagStore* store);

const char* sssv_diag_store_op_name(SssvDiagFsOp op);

/* Shared libnx-backed ops for Switch translation units. Not referenced by the
 * host test build. */
const SssvDiagFsOps* sssv_switch_diag_fs_ops(void);

#ifdef __cplusplus
}
#endif
