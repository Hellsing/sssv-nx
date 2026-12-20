/*
 * libnx-backed operations for the direct-Horizon diagnostic store.
 *
 * Only compiled into the Switch executable. The host tests bind the same
 * decision logic in platform_diag_store.c to a fake Horizon filesystem.
 */

#include "platform_diag_store.h"

#include <switch.h>

_Static_assert((uint32_t)FsOpenMode_Write == SSSV_DIAG_FS_MODE_WRITE,
               "FsOpenMode_Write value drift");
_Static_assert((uint32_t)FsOpenMode_Append == SSSV_DIAG_FS_MODE_APPEND,
               "FsOpenMode_Append value drift");
_Static_assert((uint32_t)FsWriteOption_Flush == SSSV_DIAG_FS_WRITE_OPTION_FLUSH,
               "FsWriteOption_Flush value drift");

static SssvDiagFsResult wrap(Result rc) {
    return (SssvDiagFsResult)rc;
}

static SssvDiagFsResult sw_open_sd_fs(void* user, SssvDiagFsFileSystem* out) {
    (void)user;
    return wrap(fsOpenSdCardFileSystem(out));
}

static void sw_close_fs(void* user, SssvDiagFsFileSystem* fs) {
    (void)user;
    fsFsClose(fs);
}

static SssvDiagFsResult sw_delete_file(void* user, SssvDiagFsFileSystem* fs,
                                       const char* path) {
    (void)user;
    return wrap(fsFsDeleteFile(fs, path));
}

static SssvDiagFsResult sw_create_file(void* user, SssvDiagFsFileSystem* fs,
                                       const char* path, int64_t size,
                                       uint32_t option) {
    (void)user;
    return wrap(fsFsCreateFile(fs, path, (s64)size, option));
}

static SssvDiagFsResult sw_open_file(void* user, SssvDiagFsFileSystem* fs,
                                     const char* path, uint32_t mode,
                                     SssvDiagFsFile* out) {
    (void)user;
    return wrap(fsFsOpenFile(fs, path, mode, out));
}

static SssvDiagFsResult sw_write_file(void* user, SssvDiagFsFile* file,
                                      int64_t offset, const void* bytes,
                                      uint64_t length, uint32_t option) {
    (void)user;
    return wrap(fsFileWrite(file, (s64)offset, bytes, length, option));
}

static SssvDiagFsResult sw_flush_file(void* user, SssvDiagFsFile* file) {
    (void)user;
    return wrap(fsFileFlush(file));
}

static SssvDiagFsResult sw_get_size(void* user, SssvDiagFsFile* file, int64_t* out) {
    (void)user;
    s64 size = 0;
    Result rc = fsFileGetSize(file, &size);
    if (R_SUCCEEDED(rc) && out != NULL) {
        *out = (int64_t)size;
    }
    return wrap(rc);
}

static void sw_close_file(void* user, SssvDiagFsFile* file) {
    (void)user;
    fsFileClose(file);
}

static SssvDiagFsResult sw_read_prefix(void* user, SssvDiagFsFileSystem* fs,
                                       const char* path, void* out, size_t cap,
                                       uint64_t* bytes_read) {
    (void)user;
    if (bytes_read != NULL) *bytes_read = 0;
    FsFile file;
    Result rc = fsFsOpenFile(fs, path, FsOpenMode_Read, &file);
    if (R_FAILED(rc)) {
        return (SssvDiagFsResult)rc;
    }
    u64 got = 0;
    if (cap > 0 && out != NULL) {
        rc = fsFileRead(&file, 0, out, (u64)cap, FsReadOption_None, &got);
    }
    fsFileClose(&file);
    if (R_SUCCEEDED(rc) && bytes_read != NULL) {
        *bytes_read = (uint64_t)got;
    }
    return (SssvDiagFsResult)rc;
}

static const SssvDiagFsOps g_switch_fs_ops = {
    NULL,
    sw_open_sd_fs,
    sw_close_fs,
    sw_delete_file,
    sw_create_file,
    sw_open_file,
    sw_write_file,
    sw_flush_file,
    sw_get_size,
    sw_close_file,
    sw_read_prefix,
};

const SssvDiagFsOps* sssv_switch_diag_fs_ops(void) {
    return &g_switch_fs_ops;
}
