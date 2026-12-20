#include "sssvnx_fs.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(_MSC_VER)
#include <direct.h>
#define SSSVNX_GETCWD _getcwd
static int fs_mkdir(const char* path) { return _mkdir(path); }
static int fs_is_dir_mode(unsigned int mode) { return (mode & _S_IFMT) == _S_IFDIR; }
static int fs_is_reg_mode(unsigned int mode) { return (mode & _S_IFMT) == _S_IFREG; }
#else
#include <unistd.h>
#define SSSVNX_GETCWD getcwd
static int fs_mkdir(const char* path) { return mkdir(path, 0777); }
static int fs_is_dir_mode(unsigned int mode) { return S_ISDIR(mode) ? 1 : 0; }
static int fs_is_reg_mode(unsigned int mode) { return S_ISREG(mode) ? 1 : 0; }
#endif

static char fold_ascii(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c - 'A' + 'a');
    }
    return c;
}

static int starts_with_ci(const char* s, const char* prefix) {
    if (s == NULL || prefix == NULL) return 0;
    while (*prefix != '\0') {
        if (*s == '\0' || fold_ascii(*s) != fold_ascii(*prefix)) return 0;
        ++s;
        ++prefix;
    }
    return 1;
}

static int is_drive_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

size_t sssvnx_fs_root_prefix_len(const char* path) {
    if (path == NULL || path[0] == '\0') return 0;
    if (starts_with_ci(path, "sdmc:")) {
        if (path[5] == '/') return 6;
        if (path[5] == '\0') return 5;
        return 0;
    }
    if (is_drive_letter(path[0]) && path[1] == ':') {
        return path[2] == '/' ? 3 : 2;
    }
    if (path[0] == '/') return 1;
    return 0;
}

static int append_checked(char* dst, size_t cap, size_t* len,
                          const char* src, size_t n) {
    if (*len >= cap || n >= cap - *len) return -1;
    if (n > 0) memcpy(dst + *len, src, n);
    *len += n;
    dst[*len] = '\0';
    return 0;
}

int sssvnx_path_normalize_with_cwd(const char* path, const char* cwd_override,
                                   char* out, size_t cap) {
    if (path == NULL || out == NULL || cap < 2) return -1;
    char work[SSSVNX_FS_PATH_MAX];
    size_t wlen = 0;
    for (size_t i = 0; path[i] != '\0'; ++i) {
        if (wlen + 1 >= sizeof(work)) return -1;
        char c = path[i];
        if (c == '\\') c = '/';
        work[wlen++] = c;
    }
    work[wlen] = '\0';

    const char* p = work;
    int sdmc_root = 0;
    if (starts_with_ci(p, "sdmc:")) {
        p += 5;
        if (*p != '/' && *p != '\0') return -1;
        sdmc_root = 1;
    }

    char absolute[SSSVNX_FS_PATH_MAX];
    size_t alen = 0;
    absolute[0] = '\0';
    int has_drive = 0;
    if (sdmc_root || *p == '/') {
        if (append_checked(absolute, sizeof(absolute), &alen, "/", 1) != 0) return -1;
        if (*p == '/') ++p;
        if (append_checked(absolute, sizeof(absolute), &alen, p, strlen(p)) != 0) return -1;
    } else if (is_drive_letter(p[0]) && p[1] == ':') {
        has_drive = 1;
        char drive[3] = { fold_ascii(p[0]), ':', '/' };
        if (append_checked(absolute, sizeof(absolute), &alen, drive, 3) != 0) return -1;
        p += 2;
        if (*p == '/') ++p;
        if (append_checked(absolute, sizeof(absolute), &alen, p, strlen(p)) != 0) return -1;
    } else {
        char cwd_buf[SSSVNX_FS_PATH_MAX];
        const char* cwd = cwd_override;
        if (cwd == NULL || cwd[0] == '\0') {
            cwd = (SSSVNX_GETCWD(cwd_buf, sizeof(cwd_buf)) != NULL) ? cwd_buf : "";
        }
        if (cwd[0] != '\0') {
            size_t n = strlen(cwd);
            char cwd_norm[SSSVNX_FS_PATH_MAX];
            if (n + 1 > sizeof(cwd_norm)) return -1;
            for (size_t i = 0; i < n; ++i) {
                cwd_norm[i] = cwd[i] == '\\' ? '/' : cwd[i];
            }
            cwd_norm[n] = '\0';
            const char* c = cwd_norm;
            int cwd_sdmc = 0;
            if (starts_with_ci(c, "sdmc:") && (c[5] == '/' || c[5] == '\0')) {
                c += 5;
                cwd_sdmc = 1;
            }
            if (cwd_sdmc || c[0] == '/') {
                if (append_checked(absolute, sizeof(absolute), &alen, "/", 1) != 0) return -1;
                if (*c == '/') ++c;
                if (append_checked(absolute, sizeof(absolute), &alen, c, strlen(c)) != 0) return -1;
            } else if (is_drive_letter(c[0]) && c[1] == ':') {
                has_drive = 1;
                char drive[3] = { fold_ascii(c[0]), ':', '/' };
                if (append_checked(absolute, sizeof(absolute), &alen, drive, 3) != 0) return -1;
                const char* rest = c + 2;
                while (*rest == '/') ++rest;
                if (append_checked(absolute, sizeof(absolute), &alen, rest, strlen(rest)) != 0) return -1;
            } else {
                if (append_checked(absolute, sizeof(absolute), &alen, "/", 1) != 0) return -1;
                if (append_checked(absolute, sizeof(absolute), &alen, c, strlen(c)) != 0) return -1;
            }
            if (alen == 0 || absolute[alen - 1] != '/') {
                if (append_checked(absolute, sizeof(absolute), &alen, "/", 1) != 0) return -1;
            }
        } else {
            if (append_checked(absolute, sizeof(absolute), &alen, "/", 1) != 0) return -1;
        }
        if (append_checked(absolute, sizeof(absolute), &alen, p, strlen(p)) != 0) return -1;
    }

    /* Split into segments and resolve . / .. in place in `out`. */
    char built[SSSVNX_FS_PATH_MAX];
    size_t blen = 0;
    built[0] = '\0';
    if (has_drive) {
        char drive[3] = { fold_ascii(absolute[0]), ':', '/' };
        if (append_checked(built, sizeof(built), &blen, drive, 3) != 0) return -1;
    } else {
        if (append_checked(built, sizeof(built), &blen, "/", 1) != 0) return -1;
    }

    const char* s = absolute + (has_drive ? 2 : 0);
    while (*s != '\0') {
        while (*s == '/') ++s;
        if (*s == '\0') break;
        const char* start = s;
        while (*s != '\0' && *s != '/') ++s;
        size_t seg_len = (size_t)(s - start);
        if (seg_len == 1 && start[0] == '.') continue;
        if (seg_len == 2 && start[0] == '.' && start[1] == '.') {
            /* Pop the previous path segment, but never above the root. */
            size_t root_len = has_drive ? 3u : 1u;
            if (blen > root_len) {
                size_t cut = blen;
                if (cut > root_len && built[cut - 1] == '/') --cut;
                while (cut > root_len && built[cut - 1] != '/') --cut;
                if (cut > root_len && built[cut - 1] == '/') --cut;
                if (cut < root_len) cut = root_len;
                blen = cut;
                built[blen] = '\0';
            }
            continue;
        }
        if (blen > 0 && built[blen - 1] != '/') {
            if (append_checked(built, sizeof(built), &blen, "/", 1) != 0) return -1;
        }
        for (size_t i = 0; i < seg_len; ++i) {
            char c = fold_ascii(start[i]);
            if (append_checked(built, sizeof(built), &blen, &c, 1) != 0) return -1;
        }
    }
    if (blen == 0) {
        if (append_checked(built, sizeof(built), &blen, "/", 1) != 0) return -1;
    }
    if (blen + 1 > cap) return -1;
    memcpy(out, built, blen + 1);
    return 0;
}

int sssvnx_path_normalize(const char* path, char* out, size_t cap) {
    return sssvnx_path_normalize_with_cwd(path, NULL, out, cap);
}

int sssvnx_path_equal(const char* a, const char* b) {
    if (a == NULL || b == NULL) return 0;
    char na[SSSVNX_FS_PATH_MAX];
    char nb[SSSVNX_FS_PATH_MAX];
    if (sssvnx_path_normalize(a, na, sizeof(na)) != 0) return 0;
    if (sssvnx_path_normalize(b, nb, sizeof(nb)) != 0) return 0;
    return strcmp(na, nb) == 0 ? 1 : 0;
}

int sssvnx_fs_probe(const char* path, SssvnxFsProbe* out) {
    if (path == NULL || out == NULL) return -1;
    memset(out, 0, sizeof(*out));
    struct stat st;
    if (stat(path, &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            return 0;
        }
        return -1;
    }
    out->exists = 1;
    out->is_dir = fs_is_dir_mode((unsigned int)st.st_mode);
    out->is_regular = fs_is_reg_mode((unsigned int)st.st_mode);
    out->size = st.st_size > 0 ? (uint64_t)st.st_size : 0;
    return 0;
}

int sssvnx_fs_read_prefix(const char* path, void* out, size_t cap, size_t* got) {
    if (got != NULL) *got = 0;
    if (path == NULL || (out == NULL && cap != 0)) return -1;
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        if (errno == ENOENT || errno == ENOTDIR) return 1;
        return -1;
    }
    size_t n = 0;
    if (cap > 0) {
        n = fread(out, 1, cap, f);
        if (ferror(f)) {
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    if (got != NULL) *got = n;
    return 0;
}

static int path_exists(const char* path, int* is_dir) {
    struct stat st;
    if (stat(path, &st) != 0) {
        if (is_dir != NULL) *is_dir = 0;
        return 0;
    }
    if (is_dir != NULL) *is_dir = fs_is_dir_mode((unsigned int)st.st_mode);
    return 1;
}

int sssvnx_fs_ensure_dir(const char* dir_path) {
    if (dir_path == NULL || dir_path[0] == '\0') return -1;
    char path[SSSVNX_FS_PATH_MAX];
    size_t len = strlen(dir_path);
    if (len + 1 > sizeof(path)) return -1;
    for (size_t i = 0; i <= len; ++i) {
        char c = dir_path[i];
        if (c == '\\') c = '/';
        path[i] = c;
    }
    path[len] = '\0';

    /* Preserve the sdmc:/drive/root prefix (the device root already exists);
       never try to create the device prefix itself as an ordinary directory. */
    if (starts_with_ci(path, "sdmc:") && path[5] != '/' && path[5] != '\0') {
        return -1;
    }
    const size_t root_len = sssvnx_fs_root_prefix_len(path);
    int is_dir = 0;
    /* Trim trailing slashes (except root). */
    size_t end = len;
    while (end > root_len && path[end - 1] == '/') {
        path[--end] = '\0';
    }
    if (end == 0 || end <= root_len) {
        if (root_len == 0) return -1;
        if (path_exists(path, &is_dir)) return is_dir ? 0 : 1;
        /* A bare root/device path must already exist; never create it. */
        return -1;
    }
    for (size_t i = root_len; i < end; ++i) {
        if (path[i] != '/') continue;
        if (i == 0 || path[i - 1] == '/') continue;
        char saved = path[i];
        path[i] = '\0';
        if (*path != '\0') {
            if (path_exists(path, &is_dir)) {
                if (!is_dir) return 1;
            } else {
                if (fs_mkdir(path) != 0) {
                    if (!(path_exists(path, &is_dir) && is_dir)) return -1;
                }
            }
        }
        path[i] = saved;
    }
    if (path_exists(path, &is_dir)) {
        if (!is_dir) return 1;
        return 0;
    }
    if (fs_mkdir(path) != 0) {
        if (path_exists(path, &is_dir) && is_dir) return 0;
        return -1;
    }
    return 0;
}

int sssvnx_fs_is_rom_image_path(const char* path) {
    if (path == NULL) return 0;
    SssvnxFsProbe probe;
    if (sssvnx_fs_probe(path, &probe) != 0 || !probe.exists ||
        !probe.is_regular || probe.size != SSSVNX_FS_ROM_IMAGE_BYTES) {
        return 0;
    }
    unsigned char header[4];
    size_t got = 0;
    if (sssvnx_fs_read_prefix(path, header, sizeof(header), &got) != 0 ||
        got != sizeof(header)) {
        return 0;
    }
    if (header[0] == 0x80 && header[1] == 0x37 && header[2] == 0x12 &&
        header[3] == 0x40) {
        return 1;
    }
    if (header[0] == 0x37 && header[1] == 0x80 && header[2] == 0x40 &&
        header[3] == 0x12) {
        return 1;
    }
    if (header[0] == 0x40 && header[1] == 0x12 && header[2] == 0x37 &&
        header[3] == 0x80) {
        return 1;
    }
    return 0;
}

int sssvnx_fs_file_starts_with(const char* path, const char* prefix,
                               size_t prefix_len) {
    if (path == NULL || prefix == NULL) return -1;
    if (prefix_len == 0) return 1;
    unsigned char header[128];
    if (prefix_len > sizeof(header)) return -1;
    size_t got = 0;
    int rc = sssvnx_fs_read_prefix(path, header, prefix_len, &got);
    if (rc == 1) return 0;
    if (rc != 0) return -1;
    if (got != prefix_len) return 0;
    return memcmp(header, prefix, prefix_len) == 0 ? 1 : 0;
}

int sssvnx_fs_make_unique_sibling(const char* base, const char* suffix,
                                  char* out, size_t cap) {
    if (base == NULL || suffix == NULL || out == NULL || cap == 0) return -1;
    for (int i = 0; i < 1000; ++i) {
        int n;
        if (i == 0) {
            n = snprintf(out, cap, "%s%s", base, suffix);
        } else {
            n = snprintf(out, cap, "%s%s.%d", base, suffix, i);
        }
        if (n <= 0 || (size_t)n >= cap) return -1;
        struct stat st;
        if (stat(out, &st) != 0 && errno == ENOENT) {
            return 0;
        }
    }
    return -1;
}

typedef struct {
    const unsigned char* p;
    size_t n;
    size_t i;
} FsJson;

static void fs_json_ws(FsJson* j) {
    while (j->i < j->n) {
        unsigned char c = j->p[j->i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++j->i;
        } else {
            break;
        }
    }
}

static int fs_json_hex(unsigned char c, unsigned* out) {
    if (c >= '0' && c <= '9') { *out = (unsigned)(c - '0'); return 0; }
    if (c >= 'a' && c <= 'f') { *out = (unsigned)(c - 'a' + 10); return 0; }
    if (c >= 'A' && c <= 'F') { *out = (unsigned)(c - 'A' + 10); return 0; }
    return -1;
}

static int fs_json_string(FsJson* j) {
    if (j->i >= j->n || j->p[j->i] != '"') return 0;
    ++j->i;
    while (j->i < j->n) {
        unsigned char c = j->p[j->i++];
        if (c == '"') return 1;
        if (c < 0x20) return 0;
        if (c == '\\') {
            if (j->i >= j->n) return 0;
            unsigned char e = j->p[j->i++];
            if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' ||
                e == 'n' || e == 'r' || e == 't') {
                continue;
            }
            if (e == 'u') {
                if (j->i + 4 > j->n) return 0;
                for (int k = 0; k < 4; ++k) {
                    unsigned v = 0;
                    if (fs_json_hex(j->p[j->i + (size_t)k], &v) != 0) return 0;
                }
                j->i += 4;
                continue;
            }
            return 0;
        }
    }
    return 0;
}

static int fs_json_number(FsJson* j) {
    size_t start = j->i;
    if (j->i < j->n && j->p[j->i] == '-') ++j->i;
    if (j->i >= j->n) return 0;
    if (j->p[j->i] == '0') {
        ++j->i;
    } else if (j->p[j->i] >= '1' && j->p[j->i] <= '9') {
        while (j->i < j->n && j->p[j->i] >= '0' && j->p[j->i] <= '9') ++j->i;
    } else {
        return 0;
    }
    if (j->i < j->n && j->p[j->i] == '.') {
        ++j->i;
        size_t digits = j->i;
        while (j->i < j->n && j->p[j->i] >= '0' && j->p[j->i] <= '9') ++j->i;
        if (j->i == digits) return 0;
    }
    if (j->i < j->n && (j->p[j->i] == 'e' || j->p[j->i] == 'E')) {
        ++j->i;
        if (j->i < j->n && (j->p[j->i] == '+' || j->p[j->i] == '-')) ++j->i;
        size_t digits = j->i;
        while (j->i < j->n && j->p[j->i] >= '0' && j->p[j->i] <= '9') ++j->i;
        if (j->i == digits) return 0;
    }
    return j->i > start;
}

static int fs_json_value(FsJson* j, int depth);

static int fs_json_array(FsJson* j, int depth) {
    if (depth > 64 || j->i >= j->n || j->p[j->i] != '[') return 0;
    ++j->i;
    fs_json_ws(j);
    if (j->i < j->n && j->p[j->i] == ']') { ++j->i; return 1; }
    for (;;) {
        if (!fs_json_value(j, depth + 1)) return 0;
        fs_json_ws(j);
        if (j->i >= j->n) return 0;
        if (j->p[j->i] == ',') { ++j->i; fs_json_ws(j); continue; }
        if (j->p[j->i] == ']') { ++j->i; return 1; }
        return 0;
    }
}

static int fs_json_object(FsJson* j, int depth) {
    if (depth > 64 || j->i >= j->n || j->p[j->i] != '{') return 0;
    ++j->i;
    fs_json_ws(j);
    if (j->i < j->n && j->p[j->i] == '}') { ++j->i; return 1; }
    for (;;) {
        if (!fs_json_string(j)) return 0;
        fs_json_ws(j);
        if (j->i >= j->n || j->p[j->i] != ':') return 0;
        ++j->i;
        fs_json_ws(j);
        if (!fs_json_value(j, depth + 1)) return 0;
        fs_json_ws(j);
        if (j->i >= j->n) return 0;
        if (j->p[j->i] == ',') { ++j->i; fs_json_ws(j); continue; }
        if (j->p[j->i] == '}') { ++j->i; return 1; }
        return 0;
    }
}

static int fs_json_value(FsJson* j, int depth) {
    fs_json_ws(j);
    if (j->i >= j->n) return 0;
    unsigned char c = j->p[j->i];
    if (c == '"') return fs_json_string(j);
    if (c == '{') return fs_json_object(j, depth);
    if (c == '[') return fs_json_array(j, depth);
    if (c == '-' || (c >= '0' && c <= '9')) return fs_json_number(j);
    if (j->n - j->i >= 4 && memcmp(j->p + j->i, "true", 4) == 0) { j->i += 4; return 1; }
    if (j->n - j->i >= 5 && memcmp(j->p + j->i, "false", 5) == 0) { j->i += 5; return 1; }
    if (j->n - j->i >= 4 && memcmp(j->p + j->i, "null", 4) == 0) { j->i += 4; return 1; }
    return 0;
}

int sssvnx_fs_is_json_object_path(const char* path) {
    SssvnxFsProbe probe;
    if (path == NULL || sssvnx_fs_probe(path, &probe) != 0) return -1;
    if (!probe.exists) return 1; /* missing is safe to create */
    if (!probe.is_regular || probe.size == 0 || probe.size > 1024u * 1024u) return 0;
    if (sssvnx_fs_is_rom_image_path(path)) return 0;
    FILE* f = fopen(path, "rb");
    if (f == NULL) return -1;
    size_t size = (size_t)probe.size;
    unsigned char* data = (unsigned char*)malloc(size);
    if (data == NULL) { fclose(f); return -1; }
    size_t got = fread(data, 1, size, f);
    int read_err = ferror(f);
    fclose(f);
    if (read_err || got != size) { free(data); return -1; }
    FsJson j = { data, size, 0 };
    fs_json_ws(&j);
    int valid = fs_json_object(&j, 0);
    if (valid) {
        fs_json_ws(&j);
        valid = (j.i == j.n);
    }
    free(data);
    return valid;
}
