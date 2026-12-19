/*
 * Portable ROM discovery / normalization / SHA-256 verification.
 *
 * The only authoritative identity check is SHA-256 over the complete
 * normalized 8 MiB image. Header CRC/name/country fields are recorded for
 * diagnostics and never accept an image on their own.
 */
#include "sssvnx_rom_core.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "sssvnx_rom_identity.h"
#include "sssvnx_sha256.h"

static void set_reason(char* reason, size_t cap, const char* text) {
    if (reason == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    if (text != NULL) {
        while (text[n] != '\0' && n + 1 < cap) {
            reason[n] = text[n];
            ++n;
        }
    }
    reason[n] = '\0';
}

static void copy_text(char* out, size_t cap, const char* text) {
    if (out == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    if (text != NULL) {
        while (text[n] != '\0' && n + 1 < cap) {
            out[n] = text[n];
            ++n;
        }
    }
    out[n] = '\0';
}

static char sanitize_char(unsigned char c) {
    return (c >= 0x20 && c <= 0x7e) ? (char)c : '_';
}

static void sanitize_text(const uint8_t* in, size_t max, char* out,
                          size_t cap) {
    if (out == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    for (size_t i = 0; i < max && n + 1 < cap; ++i) {
        out[n++] = sanitize_char(in[i]);
    }
    while (n > 0 && out[n - 1] == ' ') {
        --n;
    }
    out[n] = '\0';
}

static void hex_encode(const uint8_t* bytes, size_t len, char* out,
                       size_t cap) {
    static const char digits[] = "0123456789ABCDEF";
    if (out == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    for (size_t i = 0; i < len && n + 2 < cap; ++i) {
        out[n++] = digits[bytes[i] >> 4];
        out[n++] = digits[bytes[i] & 15u];
    }
    out[n] = '\0';
}

SssvnxRomOrder sssvnx_rom_order_from_header(const uint8_t header[4]) {
    if (header == NULL) {
        return SSSVNX_ROM_ORDER_UNKNOWN;
    }
    if (header[0] == 0x80 && header[1] == 0x37 && header[2] == 0x12 &&
        header[3] == 0x40) {
        return SSSVNX_ROM_ORDER_Z64;
    }
    if (header[0] == 0x37 && header[1] == 0x80 && header[2] == 0x40 &&
        header[3] == 0x12) {
        return SSSVNX_ROM_ORDER_V64;
    }
    if (header[0] == 0x40 && header[1] == 0x12 && header[2] == 0x37 &&
        header[3] == 0x80) {
        return SSSVNX_ROM_ORDER_N64;
    }
    return SSSVNX_ROM_ORDER_UNKNOWN;
}

const char* sssvnx_rom_order_name(SssvnxRomOrder order) {
    switch (order) {
        case SSSVNX_ROM_ORDER_Z64: return "z64";
        case SSSVNX_ROM_ORDER_V64: return "v64";
        case SSSVNX_ROM_ORDER_N64: return "n64";
        default: return "unknown";
    }
}

int sssvnx_rom_normalize(uint8_t* data, size_t size, SssvnxRomOrder order) {
    if (data == NULL || (size % 4u) != 0u) {
        return -1;
    }
    if (order == SSSVNX_ROM_ORDER_Z64) {
        return 0;
    }
    if (order == SSSVNX_ROM_ORDER_V64) {
        for (size_t i = 0; i + 1 < size; i += 2) {
            const uint8_t a = data[i];
            data[i] = data[i + 1];
            data[i + 1] = a;
        }
        return 0;
    }
    if (order == SSSVNX_ROM_ORDER_N64) {
        for (size_t i = 0; i + 3 < size; i += 4) {
            const uint8_t a = data[i];
            const uint8_t b = data[i + 1];
            data[i] = data[i + 3];
            data[i + 1] = data[i + 2];
            data[i + 2] = b;
            data[i + 3] = a;
        }
        return 0;
    }
    return -1;
}

const char* sssvnx_rom_status_name(SssvnxRomStatus status) {
    switch (status) {
        case SSSVNX_ROM_OK: return "ok";
        case SSSVNX_ROM_ERR_ARGUMENT: return "argument";
        case SSSVNX_ROM_ERR_OPEN: return "open";
        case SSSVNX_ROM_ERR_SIZE: return "size";
        case SSSVNX_ROM_ERR_ORDER: return "pi-header";
        case SSSVNX_ROM_ERR_READ: return "read";
        case SSSVNX_ROM_ERR_ALLOC: return "alloc";
        case SSSVNX_ROM_ERR_HASH: return "sha256";
        case SSSVNX_ROM_ERR_NOT_FOUND: return "missing";
        default: return "unknown";
    }
}

SssvnxRomStatus sssvnx_rom_status_from_reason(const char* reason) {
    if (reason == NULL) {
        return SSSVNX_ROM_ERR_ARGUMENT;
    }
    if (strcmp(reason, "open") == 0) return SSSVNX_ROM_ERR_OPEN;
    if (strcmp(reason, "size") == 0) return SSSVNX_ROM_ERR_SIZE;
    if (strcmp(reason, "pi-header") == 0 || strcmp(reason, "order") == 0)
        return SSSVNX_ROM_ERR_ORDER;
    if (strcmp(reason, "read") == 0) return SSSVNX_ROM_ERR_READ;
    if (strcmp(reason, "alloc") == 0) return SSSVNX_ROM_ERR_ALLOC;
    if (strcmp(reason, "sha256") == 0 || strcmp(reason, "hash") == 0 ||
        strcmp(reason, "corrupt") == 0)
        return SSSVNX_ROM_ERR_HASH;
    if (strcmp(reason, "missing") == 0 || strcmp(reason, "not-found") == 0)
        return SSSVNX_ROM_ERR_NOT_FOUND;
    return SSSVNX_ROM_ERR_ARGUMENT;
}

static SssvnxRomStatus probe_into(const char* path, uint8_t** out_buffer,
                                  SssvnxRomInfo* out_info, char* reason,
                                  size_t reason_cap) {
    if (reason != NULL && reason_cap > 0) reason[0] = '\0';
    if (out_buffer != NULL) *out_buffer = NULL;
    if (path == NULL || path[0] == '\0' || out_buffer == NULL) {
        set_reason(reason, reason_cap, "argument");
        return SSSVNX_ROM_ERR_ARGUMENT;
    }
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        set_reason(reason, reason_cap, "open");
        return SSSVNX_ROM_ERR_OPEN;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        set_reason(reason, reason_cap, "seek");
        return SSSVNX_ROM_ERR_READ;
    }
    const long length = ftell(file);
    if (length != (long)SSSVNX_ROM_SIZE) {
        fclose(file);
        set_reason(reason, reason_cap, "size");
        return SSSVNX_ROM_ERR_SIZE;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        set_reason(reason, reason_cap, "rewind");
        return SSSVNX_ROM_ERR_READ;
    }
    uint8_t header[4];
    if (fread(header, 1, sizeof(header), file) != sizeof(header)) {
        fclose(file);
        set_reason(reason, reason_cap, "read");
        return SSSVNX_ROM_ERR_READ;
    }
    const SssvnxRomOrder order = sssvnx_rom_order_from_header(header);
    if (order == SSSVNX_ROM_ORDER_UNKNOWN) {
        fclose(file);
        set_reason(reason, reason_cap, "pi-header");
        return SSSVNX_ROM_ERR_ORDER;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        set_reason(reason, reason_cap, "rewind");
        return SSSVNX_ROM_ERR_READ;
    }
    uint8_t* buffer = (uint8_t*)malloc(SSSVNX_ROM_SIZE);
    if (buffer == NULL) {
        fclose(file);
        set_reason(reason, reason_cap, "alloc");
        return SSSVNX_ROM_ERR_ALLOC;
    }
    const size_t got = fread(buffer, 1, SSSVNX_ROM_SIZE, file);
    const int read_error = ferror(file);
    fclose(file);
    if (read_error || got != SSSVNX_ROM_SIZE) {
        free(buffer);
        set_reason(reason, reason_cap, "read");
        return SSSVNX_ROM_ERR_READ;
    }
    if (sssvnx_rom_normalize(buffer, SSSVNX_ROM_SIZE, order) != 0) {
        free(buffer);
        set_reason(reason, reason_cap, "order");
        return SSSVNX_ROM_ERR_ORDER;
    }
    uint8_t digest[32];
    sssvnx_sha256(buffer, SSSVNX_ROM_SIZE, digest);
    if (!sssvnx_sha256_equal(digest, SSSVNX_ROM_SHA256_BYTES)) {
        free(buffer);
        set_reason(reason, reason_cap, "sha256");
        return SSSVNX_ROM_ERR_HASH;
    }
    if (out_info != NULL) {
        memset(out_info, 0, sizeof(*out_info));
        copy_text(out_info->path, sizeof(out_info->path), path);
        out_info->order = order;
        out_info->size = SSSVNX_ROM_SIZE;
        hex_encode(digest, sizeof(digest), out_info->sha256_hex,
                   sizeof(out_info->sha256_hex));
        out_info->crc1 = ((uint32_t)buffer[0x10] << 24) |
                         ((uint32_t)buffer[0x11] << 16) |
                         ((uint32_t)buffer[0x12] << 8) | buffer[0x13];
        out_info->crc2 = ((uint32_t)buffer[0x14] << 24) |
                         ((uint32_t)buffer[0x15] << 16) |
                         ((uint32_t)buffer[0x16] << 8) | buffer[0x17];
        sanitize_text(buffer + 0x20, 0x14, out_info->image_name,
                      sizeof(out_info->image_name));
        out_info->country = sanitize_char(buffer[0x3E]);
    }
    *out_buffer = buffer;
    set_reason(reason, reason_cap, "ok");
    return SSSVNX_ROM_OK;
}

SssvnxRomStatus sssvnx_rom_probe_file(const char* path, uint8_t** out_buffer,
                                      SssvnxRomInfo* out_info, char* reason,
                                      size_t reason_cap) {
    return probe_into(path, out_buffer, out_info, reason, reason_cap);
}

typedef struct {
    char path[SSSVNX_ROM_PATH_MAX];
    uint64_t size;
    SssvnxRomOrder order;
    int rejected;
    char reason[SSSVNX_ROM_REASON_MAX];
} ScanCandidate;

static int compare_candidates(const void* a, const void* b) {
    const ScanCandidate* ca = (const ScanCandidate*)a;
    const ScanCandidate* cb = (const ScanCandidate*)b;
    return strcmp(ca->path, cb->path);
}

static int add_candidate(ScanCandidate* list, int count, int cap,
                         const char* path, uint64_t size, SssvnxRomOrder order,
                         int rejected, const char* reason) {
    if (count >= cap) {
        return count;
    }
    memset(&list[count], 0, sizeof(list[count]));
    copy_text(list[count].path, sizeof(list[count].path), path);
    list[count].size = size;
    list[count].order = order;
    list[count].rejected = rejected;
    copy_text(list[count].reason, sizeof(list[count].reason),
              reason != NULL ? reason : "");
    return count + 1;
}

static int path_seen(const ScanCandidate* list, int count, const char* path) {
    for (int i = 0; i < count; ++i) {
        if (strcmp(list[i].path, path) == 0) return 1;
    }
    return 0;
}

static int join_dir_file(char* out, size_t cap, const char* dir,
                         const char* name) {
    if (out == NULL || cap == 0 || dir == NULL || name == NULL) return -1;
    size_t len = strlen(dir);
    const int need_slash = len > 0 && dir[len - 1] != '/' && dir[len - 1] != '\\';
    const int n = snprintf(out, cap, "%s%s%s", dir,
                           need_slash ? "/" : "", name);
    return (n > 0 && (size_t)n < cap) ? 0 : -1;
}

SssvnxRomStatus sssvnx_rom_select(const char* explicit_path,
                                  const char* const* dirs, size_t dir_count,
                                  uint8_t** out_buffer, SssvnxRomInfo* out_info,
                                  SssvnxRomSelection* out_selection,
                                  char* reason, size_t reason_cap) {
    if (out_buffer != NULL) *out_buffer = NULL;
    if (reason != NULL && reason_cap > 0) reason[0] = '\0';
    if (out_selection != NULL) {
        memset(out_selection, 0, sizeof(*out_selection));
        out_selection->status = SSSVNX_ROM_ERR_NOT_FOUND;
        copy_text(out_selection->reason, sizeof(out_selection->reason),
                  "missing");
    }
    if (out_buffer == NULL) {
        set_reason(reason, reason_cap, "argument");
        return SSSVNX_ROM_ERR_ARGUMENT;
    }

    if (explicit_path != NULL) {
        if (explicit_path[0] == '\0') {
            set_reason(reason, reason_cap, "argument");
            if (out_selection != NULL) {
                out_selection->status = SSSVNX_ROM_ERR_ARGUMENT;
                copy_text(out_selection->reason, sizeof(out_selection->reason),
                          "argument");
            }
            return SSSVNX_ROM_ERR_ARGUMENT;
        }
        char local_reason[SSSVNX_ROM_REASON_MAX];
        SssvnxRomInfo info;
        uint8_t* buffer = NULL;
        const SssvnxRomStatus rc =
            probe_into(explicit_path, &buffer, &info, local_reason,
                       sizeof(local_reason));
        if (out_selection != NULL) {
            out_selection->status = (int)rc;
            copy_text(out_selection->reason, sizeof(out_selection->reason),
                      local_reason);
            if (rc == SSSVNX_ROM_OK) {
                copy_text(out_selection->selected_path,
                          sizeof(out_selection->selected_path), explicit_path);
                if (out_selection->candidate_count < SSSVNX_ROM_MAX_CANDIDATES) {
                    copy_text(
                        out_selection->candidates[out_selection->candidate_count].path,
                        sizeof(out_selection->candidates[0].path), explicit_path);
                    out_selection->candidates[out_selection->candidate_count].size =
                        SSSVNX_ROM_SIZE;
                    copy_text(
                        out_selection->candidates[out_selection->candidate_count].status,
                        sizeof(out_selection->candidates[0].status), "valid");
                    out_selection->candidate_count++;
                }
            } else {
                out_selection->rejected_candidates = 1;
                if (out_selection->candidate_count < SSSVNX_ROM_MAX_CANDIDATES) {
                    copy_text(
                        out_selection->candidates[out_selection->candidate_count].path,
                        sizeof(out_selection->candidates[0].path), explicit_path);
                    out_selection->candidates[out_selection->candidate_count].size =
                        0;
                    copy_text(
                        out_selection->candidates[out_selection->candidate_count].status,
                        sizeof(out_selection->candidates[0].status), local_reason);
                    out_selection->candidate_count++;
                }
            }
        }
        set_reason(reason, reason_cap, local_reason);
        if (rc == SSSVNX_ROM_OK) {
            *out_buffer = buffer;
            if (out_info != NULL) *out_info = info;
        }
        return rc;
    }

    ScanCandidate* candidates = (ScanCandidate*)calloc(
        SSSVNX_ROM_MAX_SCANNED, sizeof(ScanCandidate));
    if (candidates == NULL) {
        set_reason(reason, reason_cap, "alloc");
        if (out_selection != NULL) {
            out_selection->status = SSSVNX_ROM_ERR_ALLOC;
            copy_text(out_selection->reason, sizeof(out_selection->reason),
                      "alloc");
        }
        return SSSVNX_ROM_ERR_ALLOC;
    }
    int count = 0;
    int scanned = 0;
    if (dirs != NULL) {
        for (size_t d = 0; d < dir_count && d < SSSVNX_ROM_MAX_DIRS; ++d) {
            const char* dir = dirs[d];
            if (dir == NULL || dir[0] == '\0') continue;
            DIR* handle = opendir(dir);
            if (handle == NULL) continue;
            struct dirent* entry;
            while ((entry = readdir(handle)) != NULL) {
                if (strcmp(entry->d_name, ".") == 0 ||
                    strcmp(entry->d_name, "..") == 0) {
                    continue;
                }
                if (scanned >= SSSVNX_ROM_MAX_SCANNED) break;
                char path[SSSVNX_ROM_PATH_MAX];
                if (join_dir_file(path, sizeof(path), dir, entry->d_name) != 0) {
                    continue;
                }
                if (path_seen(candidates, count, path)) {
                    continue;
                }
                struct stat st;
                if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
                    continue;
                }
                ++scanned;
                uint64_t size = (uint64_t)st.st_size;
                uint8_t header[4];
                FILE* f = fopen(path, "rb");
                if (f == NULL) {
                    continue;
                }
                const size_t got = fread(header, 1, sizeof(header), f);
                fclose(f);
                const SssvnxRomOrder order =
                    got == sizeof(header) ? sssvnx_rom_order_from_header(header)
                                          : SSSVNX_ROM_ORDER_UNKNOWN;
                if (order == SSSVNX_ROM_ORDER_UNKNOWN) {
                    if (size == (uint64_t)SSSVNX_ROM_SIZE) {
                        count = add_candidate(candidates, count,
                                              SSSVNX_ROM_MAX_SCANNED, path, size,
                                              order, 1, "pi-header");
                    }
                    continue;
                }
                if (size != (uint64_t)SSSVNX_ROM_SIZE) {
                    count = add_candidate(candidates, count,
                                          SSSVNX_ROM_MAX_SCANNED, path, size,
                                          order, 1, "size");
                    continue;
                }
                count = add_candidate(candidates, count, SSSVNX_ROM_MAX_SCANNED,
                                      path, size, order, 0, "");
            }
            closedir(handle);
        }
    }
    if (count > 1) {
        qsort(candidates, (size_t)count, sizeof(candidates[0]),
              compare_candidates);
    }
    if (out_selection != NULL) {
        out_selection->scanned_files = scanned;
    }
    if (count == 0) {
        free(candidates);
        set_reason(reason, reason_cap, "missing");
        if (out_selection != NULL) {
            out_selection->status = SSSVNX_ROM_ERR_NOT_FOUND;
            copy_text(out_selection->reason, sizeof(out_selection->reason),
                      "missing");
        }
        return SSSVNX_ROM_ERR_NOT_FOUND;
    }
    char last_reason[SSSVNX_ROM_REASON_MAX] = "corrupt";
    for (int i = 0; i < count; ++i) {
        const ScanCandidate* c = &candidates[i];
        if (out_selection != NULL &&
            out_selection->candidate_count < SSSVNX_ROM_MAX_CANDIDATES) {
            SssvnxRomCandidate* dst =
                &out_selection->candidates[out_selection->candidate_count++];
            copy_text(dst->path, sizeof(dst->path), c->path);
            dst->size = c->size;
            copy_text(dst->status, sizeof(dst->status),
                      c->rejected ? c->reason : "candidate");
        }
        if (c->rejected) {
            copy_text(last_reason, sizeof(last_reason), c->reason);
            if (out_selection != NULL) {
                out_selection->rejected_candidates++;
            }
            continue;
        }
        char local_reason[SSSVNX_ROM_REASON_MAX];
        SssvnxRomInfo info;
        uint8_t* buffer = NULL;
        const SssvnxRomStatus rc =
            probe_into(c->path, &buffer, &info, local_reason,
                       sizeof(local_reason));
        if (rc == SSSVNX_ROM_OK) {
            if (out_selection != NULL) {
                out_selection->status = SSSVNX_ROM_OK;
                copy_text(out_selection->reason, sizeof(out_selection->reason),
                          "ok");
                copy_text(out_selection->selected_path,
                          sizeof(out_selection->selected_path), c->path);
                if (out_selection->candidate_count > 0) {
                    copy_text(
                        out_selection->candidates[out_selection->candidate_count - 1]
                            .status,
                        sizeof(out_selection->candidates[0].status), "valid");
                }
            }
            *out_buffer = buffer;
            if (out_info != NULL) *out_info = info;
            free(candidates);
            set_reason(reason, reason_cap, "ok");
            return SSSVNX_ROM_OK;
        }
        copy_text(last_reason, sizeof(last_reason), local_reason);
        if (out_selection != NULL) {
            out_selection->rejected_candidates++;
            if (out_selection->candidate_count > 0) {
                copy_text(
                    out_selection->candidates[out_selection->candidate_count - 1]
                        .status,
                    sizeof(out_selection->candidates[0].status), local_reason);
            }
        }
    }
    free(candidates);
    set_reason(reason, reason_cap, last_reason);
    if (out_selection != NULL) {
        const SssvnxRomStatus st = sssvnx_rom_status_from_reason(last_reason);
        out_selection->status = (int)st;
        copy_text(out_selection->reason, sizeof(out_selection->reason),
                  last_reason);
    }
    return sssvnx_rom_status_from_reason(last_reason);
}
