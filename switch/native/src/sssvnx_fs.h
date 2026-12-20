/*
 * Portable filesystem safety helpers for the SSSV native route.
 *
 * FAT/SD semantics are case-insensitive and expose both "sdmc:/..." and
 * host-root-style paths.  The application never overwrites a file whose
 * ownership it cannot establish, so path comparisons are performed on
 * normalized, case-folded paths and existing files are probed before any
 * create/delete/rename operation.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SSSVNX_FS_PATH_MAX 1024
#define SSSVNX_FS_ROM_IMAGE_BYTES 8388608u

typedef struct {
    int exists;
    int is_dir;
    int is_regular;
    uint64_t size;
} SssvnxFsProbe;

/* Normalize a path for FAT comparison: strip an optional sdmc: prefix, resolve
 * relative paths against the current directory, collapse separators and dot
 * segments, and ASCII-case-fold.  Returns 0 on success. */
int sssvnx_path_normalize(const char* path, char* out, size_t cap);

/* Testable variant: resolve relative paths against cwd_override instead of the
 * process working directory (NULL/empty uses getcwd).  cwd_override may be an
 * sdmc:/ device path, a POSIX absolute path or a drive path. */
int sssvnx_path_normalize_with_cwd(const char* path, const char* cwd_override,
                                   char* out, size_t cap);

/* Length of the existing root/device prefix that must not be treated as an
 * ordinary directory component ("sdmc:/" -> 6, "sdmc:" -> 5, "/" -> 1,
 * "c:/" -> 3, "c:" -> 2, relative -> 0).  Backslashes are not normalized by
 * this helper; callers pass forward-slash normalized paths. */
size_t sssvnx_fs_root_prefix_len(const char* path);

/* Case-insensitive normalized path equality. Returns 1 when equal. */
int sssvnx_path_equal(const char* a, const char* b);

/* Probe a path. Returns 0 on success (out may report exists=0), -1 on error. */
int sssvnx_fs_probe(const char* path, SssvnxFsProbe* out);

/* Read up to cap bytes from the start of path.
 * Returns 0 on success (got may be 0 for an empty file), 1 if the file does
 * not exist, -1 on open/read error. */
int sssvnx_fs_read_prefix(const char* path, void* out, size_t cap, size_t* got);

/* Create dir_path recursively. Returns 0 when it is an existing directory,
 * 1 when an existing non-directory occupies the path (conflict, untouched),
 * -1 on other I/O errors. */
int sssvnx_fs_ensure_dir(const char* dir_path);

/* Returns 1 when path is a regular file of exactly 8 MiB whose first four
 * bytes are a recognized N64 image byte order (z64/v64/n64).  This is a safe
 * ownership pre-check, not ROM identity verification. */
int sssvnx_fs_is_rom_image_path(const char* path);

/* Returns 1 when path exists, is regular, and its content begins with the
 * exact prefix.  Returns 0 when missing/short/different, -1 on I/O error. */
int sssvnx_fs_file_starts_with(const char* path, const char* prefix,
                               size_t prefix_len);

/* Build a sibling path that does not currently exist by appending suffix and,
 * if needed, ".1", ".2", ... .  Never removes or overwrites an existing file.
 * Returns 0 on success, -1 when no free name/buffer is available. */
int sssvnx_fs_make_unique_sibling(const char* base, const char* suffix,
                                  char* out, size_t cap);

/* Returns 1 when path is missing or looks like a small JSON object text file
 * (leading '{' after optional whitespace and bounded size).  Returns 0 for an
 * existing non-config-looking file such as a ROM or binary, -1 on I/O error. */
int sssvnx_fs_is_json_object_path(const char* path);

#ifdef __cplusplus
}
#endif
