/*
 * Portable O2R/ZIP-store asset archive + transactional startup store.
 * No third-party dependency; host and Horizon share the same code.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "sssvnx_archive.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sssvnx_fs.h"

#define ZIP_LOCAL_SIG 0x04034B50u
#define ZIP_CENTRAL_SIG 0x02014B50u
#define ZIP_EOCD_SIG 0x06054B50u
#define ZIP_FLAG_UTF8 0x0800u
#define MANIFEST_HEADER_SIZE 88u
#define MANIFEST_ENTRY_FIXED 24u

#if defined(SSSVNX_ARCHIVE_TEST_HOOK) && SSSVNX_ARCHIVE_TEST_HOOK
static int g_fault_code = SSSVNX_ARCHIVE_FAULT_NONE;
static uint64_t g_fault_param = 0;
static uint32_t g_fault_write_calls = 0;

void sssvnx_archive_test_set_fault(int fault, uint64_t param) {
    g_fault_code = fault;
    g_fault_param = param;
    g_fault_write_calls = 0;
}

void sssvnx_archive_test_clear_faults(void) {
    g_fault_code = SSSVNX_ARCHIVE_FAULT_NONE;
    g_fault_param = 0;
    g_fault_write_calls = 0;
}

static int fault_take(int code) {
    if (g_fault_code == code) {
        g_fault_code = SSSVNX_ARCHIVE_FAULT_NONE;
        return 1;
    }
    return 0;
}
#else
static int fault_take(int code) {
    (void)code;
    return 0;
}
#endif

static int open_new_exclusive(const char* path, FILE** out) {
    if (path == NULL || out == NULL) return -1;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return -1;
    FILE* f = fdopen(fd, "wb");
    if (f == NULL) {
        close(fd);
        return -1;
    }
    *out = f;
    return 0;
}

typedef struct {
    const uint8_t* data;
    uint32_t size;
    uint32_t crc;
    uint32_t local_offset;
    char* name;
} ZipEntry;

struct SssvnxArchive {
    uint8_t* file_data;
    size_t file_size;
    uint32_t entry_count; /* assets + manifest.bin + manifest.json */
    ZipEntry* entries;
    SssvnxArchiveInfo info;
    /* manifest asset entries (for apply mapping) */
    uint32_t manifest_assets;
    uint32_t* asset_sizes;
    uint32_t* asset_crcs;
};

static void set_reason(char* reason, size_t cap, const char* text) {
    if (reason == NULL || cap == 0) return;
    size_t n = 0;
    if (text != NULL) {
        while (text[n] != '\0' && n + 1 < cap) {
            reason[n] = text[n];
            ++n;
        }
    }
    reason[n] = '\0';
}

static uint16_t rd_le16(const uint8_t* p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t rd_le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd_le64(const uint8_t* p) {
    return (uint64_t)rd_le32(p) | ((uint64_t)rd_le32(p + 4) << 32);
}
static void wr_le16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}
static void wr_le32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)(v >> 24);
}
static void wr_le64(uint8_t* p, uint64_t v) {
    wr_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
    wr_le32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t crc32_bytes(const uint8_t* data, size_t len) {
    /* Stateless bitwise CRC-32 (IEEE): safe for concurrent callers and avoids
       a lazily initialized shared table. */
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) {
            crc = (crc & 1u) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static int valid_asset_name(const char* name) {
    if (name == NULL || name[0] == '\0') return 0;
    for (const char* p = name; *p != '\0'; ++p) {
        const char c = *p;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return 0;
        }
    }
    return 1;
}

typedef struct {
    const char* s;
    size_t len;
    size_t pos;
} JsonParser;

static void jp_skip_ws(JsonParser* p) {
    while (p->pos < p->len) {
        const char c = p->s[p->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++p->pos;
        } else {
            break;
        }
    }
}

static int jp_hex(char c, int* out) {
    if (c >= '0' && c <= '9') { *out = c - '0'; return 0; }
    if (c >= 'a' && c <= 'f') { *out = c - 'a' + 10; return 0; }
    if (c >= 'A' && c <= 'F') { *out = c - 'A' + 10; return 0; }
    return -1;
}

static int jp_string(JsonParser* p, char* out, size_t cap) {
    jp_skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '"') return -1;
    ++p->pos;
    size_t n = 0;
    while (p->pos < p->len) {
        unsigned char c = (unsigned char)p->s[p->pos++];
        if (c == '"') {
            if (out != NULL && cap > 0) {
                if (n >= cap) return -1;
                out[n] = '\0';
            }
            return 0;
        }
        if (c < 0x20) return -1;
        if (c == '\\') {
            if (p->pos >= p->len) return -1;
            char e = p->s[p->pos++];
            switch (e) {
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case 'u': {
                    if (p->pos + 4 > p->len) return -1;
                    int v = 0;
                    for (int k = 0; k < 4; ++k) {
                        int h = 0;
                        if (jp_hex(p->s[p->pos + (size_t)k], &h) != 0) return -1;
                        v = (v << 4) | h;
                    }
                    p->pos += 4;
                    if (v <= 0 || v > 0x7E) return -1;
                    c = (unsigned char)v;
                    break;
                }
                default:
                    return -1;
            }
        }
        /* Manifest strings are restricted to printable ASCII; escaped control
           bytes are never allowed (prevents log/marker injection). */
        if (c < 0x20 || c > 0x7E) return -1;
        if (out != NULL && cap > 0) {
            if (n + 1 >= cap) return -1;
            out[n++] = (char)c;
        }
    }
    return -1;
}

static int jp_uint(JsonParser* p, uint64_t* out) {
    jp_skip_ws(p);
    if (p->pos >= p->len) return -1;
    if (p->s[p->pos] < '0' || p->s[p->pos] > '9') return -1;
    uint64_t v = 0;
    size_t digits = 0;
    while (p->pos < p->len) {
        const char c = p->s[p->pos];
        if (c < '0' || c > '9') break;
        if (digits == 1 && v == 0) return -1; /* no leading zeros */
        const uint64_t d = (uint64_t)(c - '0');
        if (v > (UINT64_MAX - d) / 10u) return -1;
        v = v * 10u + d;
        ++digits;
        ++p->pos;
    }
    if (digits == 0) return -1;
    *out = v;
    return 0;
}

int sssvnx_archive_manifest_json_valid(const char* json, size_t len,
                                       const char* expected_rom_sha256_hex,
                                       uint32_t expected_asset_count,
                                       uint64_t expected_total_bytes,
                                       char* reason, size_t reason_cap) {
    if (json == NULL || expected_rom_sha256_hex == NULL ||
        strlen(expected_rom_sha256_hex) != 64) {
        set_reason(reason, reason_cap, "manifest-json-argument");
        return 0;
    }
    JsonParser p = { json, len, 0 };
    jp_skip_ws(&p);
    if (p.pos >= p.len || p.s[p.pos] != '{') {
        set_reason(reason, reason_cap, "manifest-json-format");
        return 0;
    }
    ++p.pos;
    unsigned seen = 0;
    enum {
        F_NAME = 1u << 0,
        F_VERSION = 1u << 1,
        F_FORMAT = 1u << 2,
        F_FORMAT_VERSION = 1u << 3,
        F_CODE_VERSION = 1u << 4,
        F_ROM = 1u << 5,
        F_COUNT = 1u << 6,
        F_TOTAL = 1u << 7,
    };
    uint32_t format_version = 0;
    uint32_t code_version = 0;
    uint32_t asset_count = 0;
    uint64_t total_bytes = 0;
    char rom_sha[65] = "";
    int first = 1;
    for (;;) {
        jp_skip_ws(&p);
        if (p.pos >= p.len) {
            set_reason(reason, reason_cap, "manifest-json-format");
            return 0;
        }
        if (p.s[p.pos] == '}') {
            ++p.pos;
            break;
        }
        if (!first) {
            if (p.s[p.pos] != ',') {
                set_reason(reason, reason_cap, "manifest-json-format");
                return 0;
            }
            ++p.pos;
            jp_skip_ws(&p);
        }
        first = 0;
        char key[48];
        if (jp_string(&p, key, sizeof(key)) != 0) {
            set_reason(reason, reason_cap, "manifest-json-format");
            return 0;
        }
        jp_skip_ws(&p);
        if (p.pos >= p.len || p.s[p.pos] != ':') {
            set_reason(reason, reason_cap, "manifest-json-format");
            return 0;
        }
        ++p.pos;
        jp_skip_ws(&p);
        if (p.pos >= p.len) {
            set_reason(reason, reason_cap, "manifest-json-format");
            return 0;
        }
        if (strcmp(key, "name") == 0) {
            char val[128];
            if ((seen & F_NAME) != 0 || jp_string(&p, val, sizeof(val)) != 0 ||
                strcmp(val, SSSVNX_ARCHIVE_MANIFEST_NAME) != 0) {
                set_reason(reason, reason_cap, "manifest-json-schema");
                return 0;
            }
            seen |= F_NAME;
        } else if (strcmp(key, "version") == 0) {
            char val[64];
            if ((seen & F_VERSION) != 0 ||
                jp_string(&p, val, sizeof(val)) != 0 ||
                strcmp(val, SSSVNX_ARCHIVE_MANIFEST_VERSION) != 0) {
                set_reason(reason, reason_cap, "manifest-json-schema");
                return 0;
            }
            seen |= F_VERSION;
        } else if (strcmp(key, "format") == 0) {
            char val[64];
            if ((seen & F_FORMAT) != 0 ||
                jp_string(&p, val, sizeof(val)) != 0 ||
                strcmp(val, "sssvnx-o2r") != 0) {
                set_reason(reason, reason_cap, "manifest-json-schema");
                return 0;
            }
            seen |= F_FORMAT;
        } else if (strcmp(key, "format_version") == 0) {
            uint64_t v = 0;
            if ((seen & F_FORMAT_VERSION) != 0 || jp_uint(&p, &v) != 0 ||
                v != SSSVNX_ARCHIVE_VERSION) {
                set_reason(reason, reason_cap, "manifest-json-version");
                return 0;
            }
            format_version = (uint32_t)v;
            seen |= F_FORMAT_VERSION;
        } else if (strcmp(key, "code_version") == 0) {
            uint64_t v = 0;
            if ((seen & F_CODE_VERSION) != 0 || jp_uint(&p, &v) != 0 ||
                v != 1u) {
                set_reason(reason, reason_cap, "manifest-json-schema");
                return 0;
            }
            code_version = (uint32_t)v;
            seen |= F_CODE_VERSION;
        } else if (strcmp(key, "rom_sha256") == 0) {
            char val[80];
            if ((seen & F_ROM) != 0 || jp_string(&p, val, sizeof(val)) != 0 ||
                strlen(val) != 64) {
                set_reason(reason, reason_cap, "manifest-json-rom");
                return 0;
            }
            for (size_t i = 0; i < 64; ++i) {
                int h = 0;
                if (jp_hex(val[i], &h) != 0) {
                    set_reason(reason, reason_cap, "manifest-json-rom");
                    return 0;
                }
                char up = (val[i] >= 'a' && val[i] <= 'f') ? (char)(val[i] - 'a' + 'A') : val[i];
                rom_sha[i] = up;
            }
            rom_sha[64] = '\0';
            seen |= F_ROM;
        } else if (strcmp(key, "asset_count") == 0) {
            uint64_t v = 0;
            if ((seen & F_COUNT) != 0 || jp_uint(&p, &v) != 0 ||
                v != (uint64_t)expected_asset_count) {
                set_reason(reason, reason_cap, "manifest-json-count");
                return 0;
            }
            asset_count = (uint32_t)v;
            seen |= F_COUNT;
        } else if (strcmp(key, "total_bytes") == 0) {
            uint64_t v = 0;
            if ((seen & F_TOTAL) != 0 || jp_uint(&p, &v) != 0 ||
                v != expected_total_bytes) {
                set_reason(reason, reason_cap, "manifest-json-total");
                return 0;
            }
            total_bytes = v;
            seen |= F_TOTAL;
        } else {
            set_reason(reason, reason_cap, "manifest-json-schema");
            return 0;
        }
    }
    jp_skip_ws(&p);
    if (p.pos != p.len) {
        set_reason(reason, reason_cap, "manifest-json-trailing");
        return 0;
    }
    const unsigned required = F_NAME | F_VERSION | F_FORMAT | F_FORMAT_VERSION |
                              F_CODE_VERSION | F_ROM | F_COUNT | F_TOTAL;
    if (seen != required) {
        set_reason(reason, reason_cap, "manifest-json-schema");
        return 0;
    }
    (void)format_version;
    (void)code_version;
    (void)asset_count;
    (void)total_bytes;
    for (size_t i = 0; i < 64; ++i) {
        char want = expected_rom_sha256_hex[i];
        if (want >= 'a' && want <= 'f') want = (char)(want - 'a' + 'A');
        if (rom_sha[i] != want) {
            set_reason(reason, reason_cap, "manifest-json-rom");
            return 0;
        }
    }
    return 1;
}

static int read_entire_file(const char* path, uint8_t** out_data,
                            size_t* out_size, char* reason, size_t reason_cap) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        set_reason(reason, reason_cap, "archive-open");
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        set_reason(reason, reason_cap, "archive-seek");
        return -1;
    }
    long end = ftell(f);
    if (end <= 0 || end > 64 * 1024 * 1024) {
        fclose(f);
        set_reason(reason, reason_cap, "archive-size");
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        set_reason(reason, reason_cap, "archive-seek");
        return -1;
    }
    uint8_t* data = (uint8_t*)malloc((size_t)end);
    if (data == NULL) {
        fclose(f);
        set_reason(reason, reason_cap, "archive-alloc");
        return -1;
    }
    const size_t got = fread(data, 1, (size_t)end, f);
    fclose(f);
    if (got != (size_t)end) {
        free(data);
        set_reason(reason, reason_cap, "archive-read");
        return -1;
    }
    *out_data = data;
    *out_size = (size_t)end;
    return 0;
}

static int write_all(FILE* f, const void* data, size_t len) {
#if defined(SSSVNX_ARCHIVE_TEST_HOOK) && SSSVNX_ARCHIVE_TEST_HOOK
    if (g_fault_code == SSSVNX_ARCHIVE_FAULT_WRITE) {
        if (g_fault_write_calls >= g_fault_param) {
            g_fault_code = SSSVNX_ARCHIVE_FAULT_NONE;
            /* Simulate a short/interrupted write on a partially written file. */
            if (len > 0) {
                const size_t partial = len > 1 ? len / 2 : 0;
                if (partial > 0) (void)fwrite(data, 1, partial, f);
            }
            return -1;
        }
        ++g_fault_write_calls;
    }
#endif
    return len == 0 || fwrite(data, 1, len, f) == len ? 0 : -1;
}

static int append_local_entry(FILE* f, const char* name, const uint8_t* data,
                              uint32_t size, uint32_t* out_offset,
                              uint32_t* out_crc, char* reason, size_t cap) {
    const uint16_t name_len = (uint16_t)strlen(name);
    long pos = ftell(f);
    if (pos < 0 || (uint64_t)pos > 0xFFFFFFFFu) {
        set_reason(reason, cap, "archive-offset");
        return -1;
    }
    uint32_t crc = crc32_bytes(data, size);
    uint8_t hdr[30];
    wr_le32(hdr + 0, ZIP_LOCAL_SIG);
    wr_le16(hdr + 4, 20);
    wr_le16(hdr + 6, ZIP_FLAG_UTF8);
    wr_le16(hdr + 8, 0);
    wr_le16(hdr + 10, 0);
    wr_le16(hdr + 12, 0);
    wr_le32(hdr + 14, crc);
    wr_le32(hdr + 18, size);
    wr_le32(hdr + 22, size);
    wr_le16(hdr + 26, name_len);
    wr_le16(hdr + 28, 0);
    if (write_all(f, hdr, sizeof(hdr)) != 0 ||
        write_all(f, name, name_len) != 0 ||
        write_all(f, data, size) != 0) {
        set_reason(reason, cap, "archive-write");
        return -1;
    }
    *out_offset = (uint32_t)pos;
    *out_crc = crc;
    return 0;
}

static int append_central_entry(FILE* f, const char* name, uint32_t crc,
                                uint32_t size, uint32_t local_offset) {
    const uint16_t name_len = (uint16_t)strlen(name);
    uint8_t hdr[46];
    wr_le32(hdr + 0, ZIP_CENTRAL_SIG);
    wr_le16(hdr + 4, 20);
    wr_le16(hdr + 6, 20);
    wr_le16(hdr + 8, ZIP_FLAG_UTF8);
    wr_le16(hdr + 10, 0);
    wr_le16(hdr + 12, 0);
    wr_le16(hdr + 14, 0);
    wr_le32(hdr + 16, crc);
    wr_le32(hdr + 20, size);
    wr_le32(hdr + 24, size);
    wr_le16(hdr + 28, name_len);
    wr_le16(hdr + 30, 0);
    wr_le16(hdr + 32, 0);
    wr_le16(hdr + 34, 0);
    wr_le16(hdr + 36, 0);
    wr_le32(hdr + 38, 0);
    wr_le32(hdr + 42, local_offset);
    return (write_all(f, hdr, sizeof(hdr)) == 0 &&
            write_all(f, name, name_len) == 0) ? 0 : -1;
}

typedef struct {
    char* name;        /* "assets/<sym>" */
    uint32_t size;
    uint32_t crc;
    uint32_t rom_offset;
    uint16_t kind;
    uint16_t flags;
    uint32_t local_offset;
} BuildEntry;

static void report_progress(void (*progress)(void*, const SssvnxArchiveProgress*),
                            void* user, uint32_t done, uint32_t total,
                            const char* phase) {
    if (progress == NULL) return;
    SssvnxArchiveProgress p;
    p.completed = done;
    p.total = total;
    p.phase = phase;
    progress(user, &p);
}

int sssvnx_archive_build(const char* temp_path,
                         const uint8_t* rom, uint32_t rom_size,
                         const char* rom_sha256_hex,
                         const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                         const SssvnxAssetRecipes* recipes,
                         void (*progress)(void* user, const SssvnxArchiveProgress* p),
                         void* user, char* reason, size_t reason_cap) {
    (void)recipes;
    if (temp_path == NULL || rom == NULL || assets == NULL ||
        rom_sha256_hex == NULL || strlen(rom_sha256_hex) != 64 ||
        asset_count == 0 || asset_count > 60000u) {
        set_reason(reason, reason_cap, "archive-argument");
        return -1;
    }
    BuildEntry* entries = (BuildEntry*)calloc(asset_count, sizeof(BuildEntry));
    if (entries == NULL) {
        set_reason(reason, reason_cap, "archive-alloc");
        return -1;
    }
    /* Total manifest size upper bound: headers + names. */
    size_t manifest_cap = MANIFEST_HEADER_SIZE + (size_t)asset_count * (MANIFEST_ENTRY_FIXED + 256);
    uint8_t* manifest = (uint8_t*)malloc(manifest_cap);
    if (manifest == NULL) {
        free(entries);
        set_reason(reason, reason_cap, "archive-alloc");
        return -1;
    }
    FILE* f = NULL;
    if (open_new_exclusive(temp_path, &f) != 0) {
        free(manifest);
        free(entries);
        set_reason(reason, reason_cap,
                   (errno == EEXIST) ? "archive-temp-exists"
                                     : "archive-temp-open");
        return -1;
    }
    int ok = 0;
    uint64_t total_bytes = 0;
    for (uint32_t i = 0; i < asset_count; ++i) {
        const SssvnxAssetDescriptor* a = &assets[i];
        if (!valid_asset_name(a->name)) {
            set_reason(reason, reason_cap, "archive-name");
            goto done;
        }
        uint32_t off = 0, size = 0;
        if (sssvnx_asset_extract_rom(a, rom, rom_size, &off, &size,
                                     reason, reason_cap) != 0) {
            goto done;
        }
        size_t nlen = strlen(a->name) + strlen("assets/") + 1;
        char* ename = (char*)malloc(nlen);
        if (ename == NULL) {
            set_reason(reason, reason_cap, "archive-alloc");
            goto done;
        }
        snprintf(ename, nlen, "assets/%s", a->name);
        uint32_t crc = 0, local_offset = 0;
        const uint8_t* blob = size ? rom + off : (const uint8_t*)"";
        if (append_local_entry(f, ename, blob, size, &local_offset, &crc,
                               reason, reason_cap) != 0) {
            free(ename);
            goto done;
        }
        entries[i].name = ename;
        entries[i].size = size;
        entries[i].crc = crc;
        entries[i].rom_offset = a->rom_offset;
        entries[i].kind = a->kind;
        entries[i].flags = a->flags;
        entries[i].local_offset = local_offset;
        total_bytes += size;
        report_progress(progress, user, i + 1u, asset_count, "extract");
    }
    if (total_bytes > 0xFFFFFFFFu) {
        set_reason(reason, reason_cap, "archive-too-large");
        goto done;
    }
    /* Build binary manifest. */
    size_t mpos = 0;
    memcpy(manifest, SSSVNX_ARCHIVE_MAGIC, 8);
    wr_le32(manifest + 8, SSSVNX_ARCHIVE_VERSION);
    wr_le32(manifest + 12, asset_count);
    wr_le64(manifest + 16, total_bytes);
    memcpy(manifest + 24, rom_sha256_hex, 64);
    mpos = MANIFEST_HEADER_SIZE;
    for (uint32_t i = 0; i < asset_count; ++i) {
        const size_t nlen = strlen(assets[i].name);
        if (mpos + MANIFEST_ENTRY_FIXED + nlen > manifest_cap || nlen > 0xFFFFu) {
            set_reason(reason, reason_cap, "archive-manifest");
            goto done;
        }
        wr_le16(manifest + mpos + 0, (uint16_t)nlen);
        wr_le16(manifest + mpos + 2, entries[i].kind);
        wr_le16(manifest + mpos + 4, entries[i].flags);
        wr_le16(manifest + mpos + 6, 0);
        wr_le32(manifest + mpos + 8, entries[i].size);
        wr_le32(manifest + mpos + 12, entries[i].crc);
        wr_le32(manifest + mpos + 16, entries[i].rom_offset);
        wr_le32(manifest + mpos + 20, 0);
        memcpy(manifest + mpos + MANIFEST_ENTRY_FIXED, assets[i].name, nlen);
        mpos += MANIFEST_ENTRY_FIXED + nlen;
    }
    char json[512];
    int json_len = snprintf(
        json, sizeof(json),
        "{\"name\":\"%s\",\"version\":\"%s\",\"format\":\"sssvnx-o2r\","
        "\"format_version\":%u,\"code_version\":1,\"rom_sha256\":\"%s\","
        "\"asset_count\":%u,\"total_bytes\":%llu}\n",
        SSSVNX_ARCHIVE_MANIFEST_NAME, SSSVNX_ARCHIVE_MANIFEST_VERSION,
        SSSVNX_ARCHIVE_VERSION, rom_sha256_hex, asset_count,
        (unsigned long long)total_bytes);
    if (json_len <= 0 || (size_t)json_len >= sizeof(json)) {
        set_reason(reason, reason_cap, "archive-manifest");
        goto done;
    }
    uint32_t manifest_off = 0, manifest_crc = 0;
    if (append_local_entry(f, "manifest.bin", manifest, (uint32_t)mpos,
                           &manifest_off, &manifest_crc, reason, reason_cap) != 0) {
        goto done;
    }
    uint32_t json_off = 0, json_crc = 0;
    if (append_local_entry(f, "manifest.json", (const uint8_t*)json,
                           (uint32_t)json_len, &json_off, &json_crc,
                           reason, reason_cap) != 0) {
        goto done;
    }
    long cd_start = ftell(f);
    if (cd_start < 0) {
        set_reason(reason, reason_cap, "archive-write");
        goto done;
    }
    for (uint32_t i = 0; i < asset_count; ++i) {
        if (append_central_entry(f, entries[i].name, entries[i].crc,
                                 entries[i].size, entries[i].local_offset) != 0) {
            set_reason(reason, reason_cap, "archive-write");
            goto done;
        }
    }
    if (append_central_entry(f, "manifest.bin", manifest_crc,
                             (uint32_t)mpos, manifest_off) != 0 ||
        append_central_entry(f, "manifest.json", json_crc,
                             (uint32_t)json_len, json_off) != 0) {
        set_reason(reason, reason_cap, "archive-write");
        goto done;
    }
    long cd_end = ftell(f);
    if (cd_end < 0 || (uint64_t)(cd_end - cd_start) > 0xFFFFFFFFu ||
        (uint64_t)cd_start > 0xFFFFFFFFu) {
        set_reason(reason, reason_cap, "archive-write");
        goto done;
    }
    uint32_t total_entries = asset_count + 2u;
    uint8_t eocd[22];
    wr_le32(eocd + 0, ZIP_EOCD_SIG);
    wr_le16(eocd + 4, 0);
    wr_le16(eocd + 6, 0);
    wr_le16(eocd + 8, (uint16_t)total_entries);
    wr_le16(eocd + 10, (uint16_t)total_entries);
    wr_le32(eocd + 12, (uint32_t)(cd_end - cd_start));
    wr_le32(eocd + 16, (uint32_t)cd_start);
    wr_le16(eocd + 20, 0);
    if (write_all(f, eocd, sizeof(eocd)) != 0 || fflush(f) != 0) {
        set_reason(reason, reason_cap, "archive-write");
        goto done;
    }
    if (fclose(f) != 0) {
        f = NULL;
        set_reason(reason, reason_cap, "archive-close");
        goto done;
    }
    f = NULL;
    ok = 1;
done:
    if (f != NULL) fclose(f);
    for (uint32_t i = 0; i < asset_count; ++i) free(entries[i].name);
    free(entries);
    free(manifest);
    if (!ok) remove(temp_path);
    return ok ? 0 : -1;
}

static void archive_free(SssvnxArchive* ar) {
    if (ar == NULL) return;
    if (ar->entries != NULL) {
        for (uint32_t i = 0; i < ar->entry_count; ++i) {
            free(ar->entries[i].name);
        }
        free(ar->entries);
    }
    free(ar->asset_sizes);
    free(ar->asset_crcs);
    free(ar->file_data);
    free(ar);
}

void sssvnx_archive_close(SssvnxArchive* archive) {
    archive_free(archive);
}

static int parse_manifest(SssvnxArchive* ar, const ZipEntry* me,
                          const char* expected_sha,
                          const SssvnxAssetDescriptor* assets, uint32_t count,
                          char* reason, size_t cap) {
    if (me->data == NULL || me->size < MANIFEST_HEADER_SIZE) {
        set_reason(reason, cap, "manifest-size");
        return -1;
    }
    const uint8_t* m = me->data;
    if (memcmp(m, SSSVNX_ARCHIVE_MAGIC, 8) != 0) {
        set_reason(reason, cap, "manifest-magic");
        return -1;
    }
    if (rd_le32(m + 8) != SSSVNX_ARCHIVE_VERSION) {
        set_reason(reason, cap, "manifest-version");
        return -1;
    }
    if (rd_le32(m + 12) != count) {
        set_reason(reason, cap, "manifest-count");
        return -1;
    }
    if (expected_sha != NULL &&
        (strlen(expected_sha) != 64 || memcmp(m + 24, expected_sha, 64) != 0)) {
        set_reason(reason, cap, "manifest-rom");
        return -1;
    }
    const uint64_t total = rd_le64(m + 16);
    size_t pos = MANIFEST_HEADER_SIZE;
    uint64_t sum = 0;
    ar->asset_sizes = (uint32_t*)calloc(count, sizeof(uint32_t));
    ar->asset_crcs = (uint32_t*)calloc(count, sizeof(uint32_t));
    if (ar->asset_sizes == NULL || ar->asset_crcs == NULL) {
        set_reason(reason, cap, "manifest-alloc");
        return -1;
    }
    for (uint32_t i = 0; i < count; ++i) {
        if (pos + MANIFEST_ENTRY_FIXED > me->size) {
            set_reason(reason, cap, "manifest-truncated");
            return -1;
        }
        const uint16_t nlen = rd_le16(m + pos + 0);
        const uint16_t kind = rd_le16(m + pos + 2);
        const uint16_t flags = rd_le16(m + pos + 4);
        const uint16_t reserved = rd_le16(m + pos + 6);
        const uint32_t size = rd_le32(m + pos + 8);
        const uint32_t crc = rd_le32(m + pos + 12);
        const uint32_t rom_offset = rd_le32(m + pos + 16);
        const uint32_t reserved2 = rd_le32(m + pos + 20);
        if (reserved != 0 || reserved2 != 0 ||
            pos + MANIFEST_ENTRY_FIXED + nlen > me->size) {
            set_reason(reason, cap, "manifest-entry");
            return -1;
        }
        const char* name = (const char*)(m + pos + MANIFEST_ENTRY_FIXED);
        const SssvnxAssetDescriptor* a = &assets[i];
        if (strlen(a->name) != nlen || memcmp(a->name, name, nlen) != 0 ||
            kind != a->kind || flags != a->flags ||
            rom_offset != a->rom_offset) {
            set_reason(reason, cap, "manifest-descriptor");
            return -1;
        }
        if (a->kind == SSSVNX_AK_IMAGE_RNC) {
            if (size < 18u || size > a->capacity) {
                set_reason(reason, cap, "manifest-rnc");
                return -1;
            }
        } else if (a->kind == SSSVNX_AK_ZERO) {
            if (size != 0) {
                set_reason(reason, cap, "manifest-zero");
                return -1;
            }
        } else if (size != a->size) {
            set_reason(reason, cap, "manifest-size-mismatch");
            return -1;
        }
        if (size > a->capacity) {
            set_reason(reason, cap, "manifest-capacity");
            return -1;
        }
        /* Central entry i+1 must be assets/<name> with matching metadata. */
        const ZipEntry* ze = &ar->entries[i];
        char expect_name[320];
        const size_t elen = strlen(a->name) + 8;
        if (elen >= sizeof(expect_name)) {
            set_reason(reason, cap, "manifest-name");
            return -1;
        }
        memcpy(expect_name, "assets/", 7);
        memcpy(expect_name + 7, a->name, strlen(a->name) + 1);
        if (ze->name == NULL || strcmp(ze->name, expect_name) != 0 ||
            ze->size != size || ze->crc != crc) {
            set_reason(reason, cap, "manifest-zip-mismatch");
            return -1;
        }
        ar->asset_sizes[i] = size;
        ar->asset_crcs[i] = crc;
        sum += size;
        pos += MANIFEST_ENTRY_FIXED + nlen;
    }
    if (pos != me->size || sum != total) {
        set_reason(reason, cap, "manifest-total");
        return -1;
    }
    return 0;
}

int sssvnx_archive_open_validate(const char* path,
                                 const uint8_t* rom, uint32_t rom_size,
                                 const char* expected_rom_sha256_hex,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 SssvnxArchive** out_archive,
                                 SssvnxArchiveInfo* out_info,
                                 char* reason, size_t reason_cap) {
    if (out_archive != NULL) *out_archive = NULL;
    if (path == NULL || rom == NULL || rom_size == 0 || assets == NULL ||
        asset_count == 0 || asset_count > 60000u) {
        set_reason(reason, reason_cap, "archive-argument");
        return -1;
    }
    SssvnxArchive* ar = (SssvnxArchive*)calloc(1, sizeof(SssvnxArchive));
    if (ar == NULL) {
        set_reason(reason, reason_cap, "archive-alloc");
        return -1;
    }
    if (read_entire_file(path, &ar->file_data, &ar->file_size,
                         reason, reason_cap) != 0) {
        archive_free(ar);
        return -1;
    }
    const uint8_t* d = ar->file_data;
    const size_t n = ar->file_size;
    if (n < 22 || n > 0xFFFFFFFFu) {
        set_reason(reason, reason_cap, "zip-size");
        archive_free(ar);
        return -1;
    }
    /* Locate EOCD within the final 65557 bytes. */
    size_t eocd = (size_t)-1;
    size_t min_pos = n > 65557u ? n - 65557u : 0;
    for (size_t i = n - 22u + 1u; i-- > min_pos;) {
        if (rd_le32(d + i) == ZIP_EOCD_SIG) {
            const uint16_t comment_len = rd_le16(d + i + 20);
            if (i + 22u + comment_len == n) {
                eocd = i;
                break;
            }
        }
    }
    if (eocd == (size_t)-1) {
        set_reason(reason, reason_cap, "zip-eocd");
        archive_free(ar);
        return -1;
    }
    const uint16_t disk = rd_le16(d + eocd + 4);
    const uint16_t cd_disk = rd_le16(d + eocd + 6);
    const uint16_t this_entries = rd_le16(d + eocd + 8);
    const uint16_t total_entries = rd_le16(d + eocd + 10);
    const uint32_t cd_size = rd_le32(d + eocd + 12);
    const uint32_t cd_offset = rd_le32(d + eocd + 16);
    if (disk != 0 || cd_disk != 0 || this_entries != total_entries ||
        total_entries != asset_count + 2u ||
        (uint64_t)cd_offset + cd_size != eocd) {
        set_reason(reason, reason_cap, "zip-eocd-fields");
        archive_free(ar);
        return -1;
    }
    ar->entry_count = total_entries;
    ar->entries = (ZipEntry*)calloc(total_entries, sizeof(ZipEntry));
    if (ar->entries == NULL) {
        set_reason(reason, reason_cap, "zip-alloc");
        archive_free(ar);
        return -1;
    }
    size_t pos = cd_offset;
    const size_t cd_end = (size_t)cd_offset + cd_size;
    for (uint32_t i = 0; i < total_entries; ++i) {
        if (pos + 46u > cd_end || rd_le32(d + pos) != ZIP_CENTRAL_SIG) {
            set_reason(reason, reason_cap, "zip-central");
            archive_free(ar);
            return -1;
        }
        const uint16_t flags = rd_le16(d + pos + 8);
        const uint16_t method = rd_le16(d + pos + 10);
        const uint32_t crc = rd_le32(d + pos + 16);
        const uint32_t csize = rd_le32(d + pos + 20);
        const uint32_t usize = rd_le32(d + pos + 24);
        const uint16_t nlen = rd_le16(d + pos + 28);
        const uint16_t elen = rd_le16(d + pos + 30);
        const uint16_t clen = rd_le16(d + pos + 32);
        const uint32_t loff = rd_le32(d + pos + 42);
        if (method != 0 || (flags & ~ZIP_FLAG_UTF8) != 0 || csize != usize ||
            pos + 46u + nlen + elen + clen > cd_end || nlen == 0) {
            set_reason(reason, reason_cap, "zip-central-entry");
            archive_free(ar);
            return -1;
        }
        if ((uint64_t)loff + 30u > n || rd_le32(d + loff) != ZIP_LOCAL_SIG) {
            set_reason(reason, reason_cap, "zip-local");
            archive_free(ar);
            return -1;
        }
        const uint16_t lflags = rd_le16(d + loff + 6);
        const uint16_t lmethod = rd_le16(d + loff + 8);
        const uint32_t lcrc = rd_le32(d + loff + 14);
        const uint32_t lsize = rd_le32(d + loff + 18);
        const uint32_t lusize = rd_le32(d + loff + 22);
        const uint16_t lnlen = rd_le16(d + loff + 26);
        const uint16_t lelen = rd_le16(d + loff + 28);
        if (lmethod != 0 || lflags != flags || lcrc != crc || lsize != csize ||
            lusize != usize || lnlen != nlen ||
            (uint64_t)loff + 30u + lnlen + lelen + csize > n) {
            set_reason(reason, reason_cap, "zip-local-entry");
            archive_free(ar);
            return -1;
        }
        const uint8_t* cname = d + pos + 46u;
        const uint8_t* lname = d + loff + 30u;
        if (memcmp(cname, lname, nlen) != 0) {
            set_reason(reason, reason_cap, "zip-name-mismatch");
            archive_free(ar);
            return -1;
        }
        const uint8_t* payload = d + loff + 30u + lnlen + lelen;
        /* Bind the entry name and size to the descriptor/manifest layout
           before hashing, so overlapping or oversized entries cannot force
           unbounded CRC work and unknown names fail early. */
        char expect_name[320];
        uint32_t min_size = 0, max_size = 0;
        if (i < asset_count) {
            const SssvnxAssetDescriptor* a = &assets[i];
            const size_t alen = strlen(a->name);
            if (alen + 7u >= sizeof(expect_name)) {
                set_reason(reason, reason_cap, "manifest-name");
                archive_free(ar);
                return -1;
            }
            memcpy(expect_name, "assets/", 7);
            memcpy(expect_name + 7, a->name, alen + 1);
            uint32_t eoff = 0, esize = 0;
            if (sssvnx_asset_extract_rom(a, rom, rom_size, &eoff, &esize,
                                         reason, reason_cap) != 0) {
                archive_free(ar);
                return -1;
            }
            min_size = esize;
            max_size = esize;
        } else if (i == asset_count) {
            snprintf(expect_name, sizeof(expect_name), "manifest.bin");
            min_size = MANIFEST_HEADER_SIZE;
            const size_t manifest_cap = MANIFEST_HEADER_SIZE +
                (size_t)asset_count * (MANIFEST_ENTRY_FIXED + 256u);
            max_size = manifest_cap > 0xFFFFFFFFu ? 0xFFFFFFFFu
                                                  : (uint32_t)manifest_cap;
        } else {
            snprintf(expect_name, sizeof(expect_name), "manifest.json");
            min_size = 40;
            max_size = 1024;
        }
        if (strlen(expect_name) != nlen ||
            memcmp(cname, expect_name, nlen) != 0) {
            set_reason(reason, reason_cap, "zip-entry-name");
            archive_free(ar);
            return -1;
        }
        if (csize < min_size || csize > max_size) {
            set_reason(reason, reason_cap, "zip-entry-size");
            archive_free(ar);
            return -1;
        }
        if (crc32_bytes(payload, csize) != crc) {
            set_reason(reason, reason_cap, "zip-crc");
            archive_free(ar);
            return -1;
        }
        char* ename = (char*)malloc((size_t)nlen + 1u);
        if (ename == NULL) {
            set_reason(reason, reason_cap, "zip-alloc");
            archive_free(ar);
            return -1;
        }
        memcpy(ename, cname, nlen);
        ename[nlen] = '\0';
        ar->entries[i].name = ename;
        ar->entries[i].data = payload;
        ar->entries[i].size = csize;
        ar->entries[i].crc = crc;
        ar->entries[i].local_offset = loff;
        pos += 46u + nlen + elen + clen;
    }
    if (pos != cd_end) {
        set_reason(reason, reason_cap, "zip-central-tail");
        archive_free(ar);
        return -1;
    }
    /* Fixed layout: assets..., manifest.bin, manifest.json. */
    const ZipEntry* mbin = &ar->entries[asset_count];
    const ZipEntry* mjson = &ar->entries[asset_count + 1u];
    if (strcmp(mbin->name, "manifest.bin") != 0 ||
        strcmp(mjson->name, "manifest.json") != 0) {
        set_reason(reason, reason_cap, "zip-manifest-order");
        archive_free(ar);
        return -1;
    }
    if (parse_manifest(ar, mbin, expected_rom_sha256_hex, assets,
                       asset_count, reason, reason_cap) != 0) {
        archive_free(ar);
        return -1;
    }
    /* Strict JSON schema check (types, required fields, no duplicates or
       trailing data).  Substring matching is intentionally not used. */
    if (mjson->size < 40 || mjson->size > 1024) {
        set_reason(reason, reason_cap, "json-size");
        archive_free(ar);
        return -1;
    }
    char jbuf[1025];
    memcpy(jbuf, mjson->data, mjson->size);
    jbuf[mjson->size] = '\0';
    {
        char manifest_sha[65];
        const char* expected_sha = expected_rom_sha256_hex;
        if (expected_sha == NULL) {
            memcpy(manifest_sha, mbin->data + 24, 64);
            manifest_sha[64] = '\0';
            expected_sha = manifest_sha;
        }
        if (strlen(expected_sha) != 64) {
            set_reason(reason, reason_cap, "manifest-rom");
            archive_free(ar);
            return -1;
        }
        if (!sssvnx_archive_manifest_json_valid(
                jbuf, mjson->size, expected_sha, asset_count,
                rd_le64(mbin->data + 16), reason, reason_cap)) {
            archive_free(ar);
            return -1;
        }
    }
    /* Authenticate archive payload bytes against the verified ROM buffer.
       Manifest hashes/CRCs are self-supplied, so only this comparison binds
       the archive to the verified ROM identity. */
    for (uint32_t i = 0; i < asset_count; ++i) {
        uint32_t eoff = 0, esize = 0;
        if (sssvnx_asset_extract_rom(&assets[i], rom, rom_size, &eoff,
                                     &esize, reason, reason_cap) != 0) {
            archive_free(ar);
            return -1;
        }
        const ZipEntry* e = &ar->entries[i];
        if (e->size != esize ||
            (esize != 0 && memcmp(e->data, rom + eoff, esize) != 0)) {
            set_reason(reason, reason_cap, "archive-rom-mismatch");
            archive_free(ar);
            return -1;
        }
    }
    ar->info.version = SSSVNX_ARCHIVE_VERSION;
    ar->info.asset_count = asset_count;
    ar->info.entry_count = total_entries;
    ar->info.total_bytes = rd_le64(mbin->data + 16);
    ar->info.file_size = n;
    memcpy(ar->info.rom_sha256, mbin->data + 24, 64);
    ar->info.rom_sha256[64] = '\0';
    snprintf(ar->info.path, sizeof(ar->info.path), "%s", path);
    if (out_info != NULL) *out_info = ar->info;
    if (out_archive != NULL) {
        *out_archive = ar;
    } else {
        archive_free(ar);
    }
    return 0;
}

int sssvnx_archive_validate_path(const char* path,
                                 const uint8_t* rom, uint32_t rom_size,
                                 const char* expected_rom_sha256_hex,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 SssvnxArchiveInfo* out_info,
                                 char* reason, size_t reason_cap) {
    return sssvnx_archive_open_validate(path, rom, rom_size,
                                        expected_rom_sha256_hex,
                                        assets, asset_count, NULL, out_info,
                                        reason, reason_cap);
}

int sssvnx_archive_apply(SssvnxArchive* archive,
                         const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                         const SssvnxAssetRecipes* recipes,
                         void (*progress)(void* user, const SssvnxArchiveProgress* p),
                         void* user, char* reason, size_t reason_cap) {
    if (archive == NULL || assets == NULL ||
        archive->info.asset_count != asset_count) {
        set_reason(reason, reason_cap, "apply-argument");
        return -1;
    }
    for (uint32_t i = 0; i < asset_count; ++i) {
        const ZipEntry* e = &archive->entries[i];
        if (sssvnx_asset_decode(&assets[i], recipes, e->data, e->size,
                                reason, reason_cap) != 0) {
            return -1;
        }
        report_progress(progress, user, i + 1u, asset_count, "apply");
    }
    return 0;
}

static int path_is_regular_file(const char* path) {
    SssvnxFsProbe probe;
    if (sssvnx_fs_probe(path, &probe) != 0) return 0;
    return probe.exists && probe.is_regular;
}

static void parent_directory(const char* path, char* out, size_t cap) {
    if (out == NULL || cap == 0) return;
    size_t len = path != NULL ? strlen(path) : 0;
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) --len;
    while (len > 0 && path[len - 1] != '/' && path[len - 1] != '\\') --len;
    if (len == 0) {
        snprintf(out, cap, ".");
        return;
    }
    if (len == 1) {
        snprintf(out, cap, "/");
        return;
    }
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) --len;
    if (len >= cap) len = cap - 1;
    memcpy(out, path, len);
    out[len] = '\0';
}

static void file_basename(const char* path, char* out, size_t cap) {
    const char* base = path;
    for (const char* p = path; p != NULL && *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    snprintf(out, cap, "%s", base);
}

static int prefix_case_equal(const char* a, const char* b) {
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return *b == '\0' ? 1 : 0;
}

static int looks_like_owned_archive_prefix(const char* path,
                                           const SssvnxAssetDescriptor* assets,
                                           uint32_t asset_count) {
    if (path == NULL || assets == NULL || asset_count == 0 ||
        !path_is_regular_file(path)) {
        return 0;
    }
    char expected[320];
    const size_t alen = strlen(assets[0].name);
    if (alen + 8u >= sizeof(expected)) return 0;
    memcpy(expected, "assets/", 7);
    memcpy(expected + 7, assets[0].name, alen + 1);
    unsigned char hdr[30 + 256];
    const size_t want = 30u + strlen(expected);
    if (want > sizeof(hdr)) return 0;
    size_t got = 0;
    if (sssvnx_fs_read_prefix(path, hdr, want, &got) != 0 || got < 30u) {
        return 0;
    }
    if (hdr[0] != 'P' || hdr[1] != 'K' || hdr[2] != 3 || hdr[3] != 4) {
        return 0;
    }
    const uint16_t version = (uint16_t)(hdr[4] | (hdr[5] << 8));
    const uint16_t flags = (uint16_t)(hdr[6] | (hdr[7] << 8));
    const uint16_t method = (uint16_t)(hdr[8] | (hdr[9] << 8));
    const uint16_t nlen = (uint16_t)(hdr[26] | (hdr[27] << 8));
    if (version != 20 || (flags & ~0x0800u) != 0 || method != 0 ||
        nlen != strlen(expected) || got < 30u + nlen) {
        return 0;
    }
    return memcmp(hdr + 30u, expected, nlen) == 0 ? 1 : 0;
}

static int compare_paths(const void* a, const void* b) {
    return strcmp((const char*)a, (const char*)b);
}

static int list_backup_candidates(const char* archive_path,
                                  char paths[][592], int max_paths) {
    char dir[560], base[128], prefix[160];
    parent_directory(archive_path, dir, sizeof(dir));
    file_basename(archive_path, base, sizeof(base));
    snprintf(prefix, sizeof(prefix), "%s.bak", base);
    DIR* d = opendir(dir);
    if (d == NULL) return 0;
    int count = 0;
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (count >= max_paths) break;
        if (!prefix_case_equal(ent->d_name, prefix)) continue;
        const char* rest = ent->d_name + strlen(prefix);
        if (*rest != '\0' && *rest != '.') continue;
        char full[592];
        int n;
        if (dir[1] == '\0' && dir[0] == '/') {
            n = snprintf(full, sizeof(full), "/%s", ent->d_name);
        } else {
            n = snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
        }
        if (n <= 0 || (size_t)n >= sizeof(full)) continue;
        SssvnxFsProbe probe;
        if (sssvnx_fs_probe(full, &probe) != 0 || !probe.is_regular) continue;
        snprintf(paths[count], 592, "%s", full);
        ++count;
    }
    closedir(d);
    if (count > 1) {
        qsort(paths, (size_t)count, 592, compare_paths);
    }
    return count;
}

static int try_recover_backup(const char* archive_path,
                              const uint8_t* rom, uint32_t rom_size,
                              const char* rom_sha256_hex,
                              const SssvnxAssetDescriptor* assets,
                              uint32_t asset_count,
                              SssvnxArchiveInfo* out_info,
                              int* out_recovered,
                              char* reason, size_t reason_cap) {
    *out_recovered = 0;
    char candidates[64][592];
    int count = list_backup_candidates(archive_path, candidates, 64);
    if (count <= 0) return 0;
    char vreason[64] = "";
    for (int i = 0; i < count; ++i) {
        if (sssvnx_archive_validate_path(candidates[i], rom, rom_size,
                                         rom_sha256_hex, assets, asset_count,
                                         out_info, vreason, sizeof(vreason)) != 0) {
            continue; /* never delete or rename an unverified backup */
        }
        if (fault_take(SSSVNX_ARCHIVE_FAULT_RECOVER_RENAME) ||
            rename(candidates[i], archive_path) != 0) {
            set_reason(reason, reason_cap, "recover-rename");
            return -1;
        }
        *out_recovered = 1;
        return 0;
    }
    return 0;
}

static int restore_backup_file(const char* backup_path,
                               const char* archive_path) {
    if (backup_path == NULL || backup_path[0] == '\0') return 0;
    return rename(backup_path, archive_path) == 0 ? 0 : -1;
}

int sssvnx_asset_store_boot_ex(const char* archive_path,
                               const char* legacy_archive_path,
                               const uint8_t* rom, uint32_t rom_size,
                               const char* rom_sha256_hex,
                               int rebuild_requested,
                               const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                               const SssvnxAssetRecipes* recipes,
                               void (*progress)(void* user, const SssvnxArchiveProgress* p),
                               void* user,
                               SssvnxAssetStoreResult* out_result,
                               char* reason, size_t reason_cap) {
    if (out_result != NULL) memset(out_result, 0, sizeof(*out_result));
    if (archive_path == NULL || archive_path[0] == '\0' || rom == NULL ||
        assets == NULL || rom_sha256_hex == NULL || out_result == NULL ||
        asset_count == 0) {
        set_reason(reason, reason_cap, "store-argument");
        return -1;
    }
    if (legacy_archive_path != NULL &&
        strcmp(archive_path, legacy_archive_path) == 0) {
        legacy_archive_path = NULL;
    }

    /* Ensure the application-owned cache directory exists.  Never replace a
       file occupying the directory path. */
    char parent[560];
    parent_directory(archive_path, parent, sizeof(parent));
    int dir_rc = sssvnx_fs_ensure_dir(parent);
    if (dir_rc == 1) {
        set_reason(reason, reason_cap, "archive-dir-conflict");
        return -1;
    }
    if (dir_rc != 0) {
        set_reason(reason, reason_cap, "archive-dir-create");
        return -1;
    }

    SssvnxArchive* archive = NULL;
    SssvnxArchiveInfo info;
    memset(&info, 0, sizeof(info));
    char vreason[64] = "";
    int have_valid = 0;
    int existing_owned = 0;
    int existing_exists = 0;

    SssvnxFsProbe primary_probe;
    if (sssvnx_fs_probe(archive_path, &primary_probe) != 0) {
        set_reason(reason, reason_cap, "archive-probe");
        return -1;
    }
    existing_exists = primary_probe.exists;
    if (existing_exists && !primary_probe.is_regular) {
        set_reason(reason, reason_cap, "archive-path-conflict");
        return -1;
    }

    if (existing_exists) {
        if (sssvnx_archive_open_validate(archive_path, rom, rom_size,
                                         rom_sha256_hex, assets, asset_count,
                                         &archive, &info, vreason,
                                         sizeof(vreason)) == 0) {
            have_valid = 1;
            existing_owned = 1;
        } else if (looks_like_owned_archive_prefix(archive_path, assets, asset_count)) {
            existing_owned = 1; /* corrupt/incomplete owned archive; preserve */
        } else {
            set_reason(reason, reason_cap, "archive-path-conflict");
            return -1;
        }
    } else if (!rebuild_requested) {
        /* Crash recovery: restore a strictly validated backup if primary is
           missing.  Invalid/unrecognized backups are left untouched. */
        int recovered = 0;
        if (try_recover_backup(archive_path, rom, rom_size, rom_sha256_hex,
                               assets, asset_count, &info, &recovered,
                               reason, reason_cap) != 0) {
            return -1;
        }
        if (recovered) {
            out_result->recovered_backup = 1;
            if (sssvnx_archive_open_validate(archive_path, rom, rom_size,
                                             rom_sha256_hex, assets, asset_count,
                                             &archive, &info, vreason,
                                             sizeof(vreason)) == 0) {
                have_valid = 1;
                existing_exists = 1;
                existing_owned = 1;
            } else {
                have_valid = 0;
                existing_exists = 1;
                existing_owned = 1;
            }
        } else if (legacy_archive_path != NULL && legacy_archive_path[0] != '\0') {
            SssvnxFsProbe legacy_probe;
            if (sssvnx_fs_probe(legacy_archive_path, &legacy_probe) == 0 &&
                legacy_probe.exists && legacy_probe.is_regular) {
                SssvnxArchiveInfo legacy_info;
                memset(&legacy_info, 0, sizeof(legacy_info));
                if (sssvnx_archive_validate_path(legacy_archive_path, rom, rom_size,
                                                 rom_sha256_hex, assets, asset_count,
                                                 &legacy_info, vreason,
                                                 sizeof(vreason)) == 0) {
                    SssvnxFsProbe recheck;
                    if (sssvnx_fs_probe(archive_path, &recheck) == 0 &&
                        !recheck.exists &&
                        rename(legacy_archive_path, archive_path) == 0) {
                        out_result->migrated_legacy = 1;
                        if (sssvnx_archive_open_validate(archive_path, rom, rom_size,
                                                         rom_sha256_hex, assets,
                                                         asset_count, &archive, &info,
                                                         vreason, sizeof(vreason)) == 0) {
                            have_valid = 1;
                            existing_exists = 1;
                            existing_owned = 1;
                        } else {
                            existing_exists = 1;
                            existing_owned = 1;
                        }
                    }
                    /* If migration rename fails, leave the legacy file
                       untouched and build a fresh archive in the new cache. */
                }
            }
        }
    }

    if (have_valid && !rebuild_requested) {
        if (sssvnx_archive_apply(archive, assets, asset_count, recipes,
                                 progress, user, reason, reason_cap) == 0) {
            sssvnx_archive_close(archive);
            out_result->applied_from_archive = 1;
            out_result->info = info;
            return 0;
        }
        /* Valid structure but decode failure: preserve the old archive while
           attempting a transactional rebuild. */
        sssvnx_archive_close(archive);
        archive = NULL;
        have_valid = 0;
    } else if (have_valid) {
        sssvnx_archive_close(archive);
        archive = NULL;
        have_valid = 0;
    }

    if (existing_exists && !existing_owned) {
        set_reason(reason, reason_cap, "archive-path-conflict");
        return -1;
    }

    /* Build into a unique, newly created temp sibling.  An existing file named
       "*.tmp" is never touched. */
    char tmp_path[592];
    if (sssvnx_fs_make_unique_sibling(archive_path, ".tmp", tmp_path,
                                      sizeof(tmp_path)) != 0) {
        set_reason(reason, reason_cap, "archive-temp-name");
        return -1;
    }
    if (sssvnx_archive_build(tmp_path, rom, rom_size, rom_sha256_hex,
                             assets, asset_count, recipes, progress, user,
                             reason, reason_cap) != 0) {
        return -1;
    }
    report_progress(progress, user, 0, asset_count, "verify");
    if (sssvnx_archive_validate_path(tmp_path, rom, rom_size, rom_sha256_hex,
                                     assets, asset_count, &info,
                                     reason, reason_cap) != 0) {
        remove(tmp_path); /* created exclusively by us */
        return -1;
    }

    /* Promotion transaction: existing owned archive -> unique backup; temp ->
       primary; validate/decode; remove backup only after full success. */
    char bak_path[592];
    bak_path[0] = '\0';
    int have_backup = 0;
    SssvnxFsProbe recheck_primary;
    if (sssvnx_fs_probe(archive_path, &recheck_primary) != 0) {
        remove(tmp_path);
        set_reason(reason, reason_cap, "promote-probe");
        return -1;
    }
    if (recheck_primary.exists) {
        if (!recheck_primary.is_regular ||
            !looks_like_owned_archive_prefix(archive_path, assets, asset_count)) {
            /* Re-check ownership at promotion time (the rebuild can take a
               long time); never backup/delete a foreign file that appeared. */
            remove(tmp_path);
            set_reason(reason, reason_cap, "archive-path-conflict");
            return -1;
        }
        if (sssvnx_fs_make_unique_sibling(archive_path, ".bak", bak_path,
                                          sizeof(bak_path)) != 0) {
            remove(tmp_path);
            set_reason(reason, reason_cap, "promote-backup-name");
            return -1;
        }
        if (fault_take(SSSVNX_ARCHIVE_FAULT_BACKUP_RENAME) ||
            rename(archive_path, bak_path) != 0) {
            remove(tmp_path);
            bak_path[0] = '\0';
            set_reason(reason, reason_cap, "promote-backup");
            return -1;
        }
        have_backup = 1;
    }
    report_progress(progress, user, 0, asset_count, "promote");
    if (fault_take(SSSVNX_ARCHIVE_FAULT_PROMOTE_RENAME) ||
        rename(tmp_path, archive_path) != 0) {
        remove(tmp_path);
        if (have_backup && restore_backup_file(bak_path, archive_path) != 0) {
            set_reason(reason, reason_cap, "promote-restore");
        } else {
            set_reason(reason, reason_cap, "promote-rename");
        }
        return -1;
    }
    if (sssvnx_archive_open_validate(archive_path, rom, rom_size,
                                     rom_sha256_hex, assets, asset_count,
                                     &archive, &info, reason,
                                     reason_cap) != 0) {
        remove(archive_path); /* our newly promoted archive */
        if (have_backup) {
            if (restore_backup_file(bak_path, archive_path) != 0) {
                set_reason(reason, reason_cap, "promote-restore");
            }
        }
        return -1;
    }
    int apply_ok = 0;
#if defined(SSSVNX_ARCHIVE_TEST_HOOK) && SSSVNX_ARCHIVE_TEST_HOOK
    if (fault_take(SSSVNX_ARCHIVE_FAULT_APPLY)) {
        set_reason(reason, reason_cap, "apply-injected");
    } else
#endif
    {
        apply_ok = sssvnx_archive_apply(archive, assets, asset_count, recipes,
                                        progress, user, reason, reason_cap) == 0;
    }
    sssvnx_archive_close(archive);
    if (!apply_ok) {
        remove(archive_path); /* our newly promoted archive */
        if (have_backup) {
            if (restore_backup_file(bak_path, archive_path) != 0) {
                set_reason(reason, reason_cap, "apply-restore");
            }
        }
        return -1;
    }
    if (have_backup) {
        /* Best-effort cleanup after the new archive has been validated AND
           fully decoded.  A leftover backup is harmless and recoverable. */
        (void)remove(bak_path);
    }
    out_result->rebuilt = 1;
    out_result->applied_from_archive = 1;
    out_result->info = info;
    return 0;
}

int sssvnx_asset_store_boot(const char* archive_path,
                            const uint8_t* rom, uint32_t rom_size,
                            const char* rom_sha256_hex,
                            int rebuild_requested,
                            const SssvnxAssetDescriptor* assets, uint32_t asset_count,
                            const SssvnxAssetRecipes* recipes,
                            void (*progress)(void* user, const SssvnxArchiveProgress* p),
                            void* user,
                            SssvnxAssetStoreResult* out_result,
                            char* reason, size_t reason_cap) {
    return sssvnx_asset_store_boot_ex(archive_path, NULL, rom, rom_size,
                                      rom_sha256_hex, rebuild_requested,
                                      assets, asset_count, recipes, progress,
                                      user, out_result, reason, reason_cap);
}
