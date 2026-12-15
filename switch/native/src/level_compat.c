/*
 * Portable big-endian level-data decoder for the native SSSV source route.
 *
 * No game headers or platform dependencies live here; the same source is
 * host-tested against synthetic malformed fixtures and the verified ROM INTRO
 * stream. Callers own destination storage and pass its real capacity.
 */

#include "sssvnx_level.h"

#include <string.h>

static void set_reason(char *reason, size_t reason_size, const char *text) {
    if (reason == NULL || reason_size == 0) {
        return;
    }
    size_t i = 0;
    if (text != NULL) {
        while (text[i] != '\0' && i + 1 < reason_size) {
            reason[i] = text[i];
            ++i;
        }
    }
    reason[i] = '\0';
}

static int fail(char *reason, size_t reason_size, const char *token) {
    set_reason(reason, reason_size, token);
    return -1;
}

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void write_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value & 0xFFu);
    p[1] = (uint8_t)((value >> 8) & 0xFFu);
}

static void write_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value & 0xFFu);
    p[1] = (uint8_t)((value >> 8) & 0xFFu);
    p[2] = (uint8_t)((value >> 16) & 0xFFu);
    p[3] = (uint8_t)((value >> 24) & 0xFFu);
}

static void swap16_at(uint8_t *data, size_t offset) {
    const uint16_t value = read_be16(data + offset);
    write_le16(data + offset, value);
}

int sssv_native_level_chunk_info(const uint8_t *src, size_t src_available,
                                 size_t dst_capacity, SssvLevelChunkInfo *out,
                                 char *reason, size_t reason_size) {
    if (src == NULL || out == NULL) {
        return fail(reason, reason_size, "chunk-buffer");
    }
    if (src_available >= 3 && src[0] == 'R' && src[1] == 'N' && src[2] == 'C') {
        if (src_available < 18) {
            return fail(reason, reason_size, "chunk-rnc-header");
        }
        const uint8_t method = src[3];
        if (method != 1) {
            return fail(reason, reason_size, "chunk-rnc-method");
        }
        const uint32_t usize = read_be32(src + 4);
        const uint32_t csize = read_be32(src + 8);
        if (usize == 0 || (size_t)usize > dst_capacity) {
            return fail(reason, reason_size, "chunk-rnc-usize");
        }
        if (csize == 0 || (size_t)csize > src_available - 18u) {
            return fail(reason, reason_size, "chunk-rnc-csize");
        }
        out->is_rnc = 1;
        out->method = method;
        out->compressed_total = 18u + csize;
        out->uncompressed_size = usize;
        return 0;
    }
    if (src_available < 4) {
        return fail(reason, reason_size, "chunk-raw-header");
    }
    const uint32_t length = read_be32(src);
    if ((size_t)length > dst_capacity) {
        return fail(reason, reason_size, "chunk-raw-capacity");
    }
    if ((size_t)length > src_available - 4u) {
        return fail(reason, reason_size, "chunk-raw-length");
    }
    out->is_rnc = 0;
    out->method = 0;
    out->compressed_total = 4u + length;
    out->uncompressed_size = length;
    return 0;
}

int sssv_native_decode_level_dat(const uint8_t *src, size_t src_len,
                                 uint8_t *dst, size_t dst_len,
                                 char *reason, size_t reason_size) {
    if (src == NULL || dst == NULL) {
        return fail(reason, reason_size, "dat-buffer");
    }
    if (src_len != SSSVNX_LEVEL_CONFIG_WIRE_BYTES ||
        dst_len < SSSVNX_LEVEL_CONFIG_WIRE_BYTES) {
        return fail(reason, reason_size, "dat-size");
    }
    if (src != dst) {
        memcpy(dst, src, SSSVNX_LEVEL_CONFIG_WIRE_BYTES);
    }
    /* 16-bit fields 0x00..0x22 (18 fields). */
    for (size_t off = 0; off <= 0x22; off += 2) {
        swap16_at(dst, off);
    }
    /* defined 16-bit fields after the two opaque padding runs */
    swap16_at(dst, 0x40); /* sourceFovY */
    swap16_at(dst, 0x42); /* primDepthOffset */
    swap16_at(dst, 0x4C); /* waterMode */
    swap16_at(dst, 0x4E); /* startHeading */
    swap16_at(dst, 0x50); /* cameraHeading */
    swap16_at(dst, 0x52); /* textureBank */
    /* pad24 (0x24..0x3F), pad44 (0x44..0x4B), byte fields 0x54..0x78 and
       pad79 (0x79..0x9F) are deliberately copied unchanged. */
    return 0;
}

int sssv_native_validate_level_mat(size_t src_len, size_t dst_capacity,
                                   char *reason, size_t reason_size) {
    if (src_len != 256u * 12u) {
        return fail(reason, reason_size, "mat-size");
    }
    if (dst_capacity < src_len) {
        return fail(reason, reason_size, "mat-capacity");
    }
    return 0;
}

int sssv_native_validate_level_map(size_t src_len, size_t dst_capacity,
                                   char *reason, size_t reason_size) {
    if (src_len != 65u * 97u * 8u) {
        return fail(reason, reason_size, "map-size");
    }
    if (dst_capacity < src_len) {
        return fail(reason, reason_size, "map-capacity");
    }
    return 0;
}

/* bit k means swap the halfword at payload offset 2*k. 0xFF means unknown. */
static uint8_t command_swap_mask(uint16_t type, const uint8_t *payload) {
    switch (type) {
    case 0x01: case 0x02: case 0x03: {
        uint8_t mask = 0x08; /* offset 6: jump/chain/deferred target */
        const uint8_t subtype = (uint8_t)(payload[0] & 0x3Fu);
        if (subtype == 2 || subtype == 3 || subtype == 9 || subtype == 23) {
            mask |= 0x02; /* offset 2: state/expression */
        }
        if (subtype >= 17 && subtype <= 21) {
            mask |= 0x06; /* offsets 2 and 4: two expressions */
        }
        return mask;
    }
    /* CmdRegular: four s16 fields. */
    case 0x0F: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x2B:
    case 0x2C: case 0x2E: case 0x2F: case 0x31: case 0x39: case 0x3A:
    case 0x3E: case 0x3F: case 0x40: case 0x42: case 0x43: case 0x45:
    case 0x46: case 0x4B: case 0x4C: case 0x51: case 0x54: case 0x56:
    case 0x57: case 0x58: case 0x5B: case 0x5C: case 0x5E: case 0x61:
    case 0x62: case 0x63:
        return 0x0F;
    /* CmdSimple: one s16 at offset 0. */
    case 0x04: case 0x05: case 0x06: case 0x08: case 0x0B:
    case 0x1F: case 0x20: case 0x21: case 0x22: case 0x24:
        return 0x01;
    /* No payload fields consumed. */
    case 0x00: case 0x07: case 0x09: case 0x0A: case 0x12: case 0x13:
    case 0x28: case 0x2D: case 0x30: case 0x37: case 0x38: case 0x3B:
    case 0x3C: case 0x41: case 0x49: case 0x55: case 0x5A: case 0x5D:
        return 0x00;
    /* Command-specific union layouts from include/structs.h. */
    case 0x0C: return 0x04; /* CmdType12 action at 4 */
    case 0x0D: return 0x07; /* CmdType13 unk0/unk2/unk4 */
    case 0x0E: return 0x01; /* CmdType14 u16 */
    case 0x10: return 0x00; /* CmdType16 all bytes */
    case 0x11: return 0x0E; /* CmdType17 x/z/y at 2/4/6 */
    case 0x14: return 0x03; /* CmdType20 unk0/unk2 */
    case 0x15: return 0x00; /* CmdType21 all bytes */
    case 0x16: return 0x00; /* CmdType22 all bytes */
    case 0x17: return 0x09; /* CmdType23 u16 at 0 and 6 */
    case 0x18: return 0x09; /* CmdType24 F at 0, Time at 6 */
    case 0x1D: return 0x03; /* CmdType29 u16 at 0, 2 */
    case 0x1E: return 0x07; /* CmdType30 three s16 */
    case 0x23: return 0x01; /* CmdType35 u16 */
    case 0x25: return 0x08; /* CmdType37 u16 at 6 */
    case 0x26: return 0x07; /* CmdType38 id/volume/pitch */
    case 0x27: return 0x00; /* CmdType39 id byte */
    case 0x29: case 0x2A: return 0x01; /* CmdType41 u16 */
    case 0x32: return 0x0E; /* CmdType50 s16 at 2/4/6 */
    case 0x33: return 0x01; /* CmdType51 u16 */
    case 0x34: return 0x00; /* CmdDummy bytes */
    case 0x35: return 0x04; /* CmdType53 action at 4 */
    case 0x36: return 0x01; /* CmdType54 u16 */
    case 0x3D: return 0x07; /* CmdType61 three s16 + bytes */
    case 0x44: return 0x03; /* CmdType68 u16 at 0, 2 */
    case 0x47: return 0x01; /* CmdType71 u16 at 0 */
    case 0x48: return 0x01; /* CmdType72 u16 */
    case 0x4A: return 0x01; /* CmdType74 u16 */
    case 0x4D: case 0x4E: case 0x4F: return 0x00; /* CmdType77 bytes */
    case 0x50: return 0x00; /* CmdDummy bytes */
    case 0x52: return 0x03; /* CmdType82 s16 at 0, 2 */
    case 0x53: return 0x01; /* CmdType83 u16 */
    case 0x59: return 0x00; /* CmdType89 bytes */
    case 0x5F: return 0x00; /* CmdType95 bytes */
    case 0x60: return 0x0E; /* CmdType96 x/z/y at 2/4/6 */
    case 0x64: return 0x00; /* CmdDummy bytes */
    case 0x65: return 0x06; /* CmdType101 s16 at 2, 4 */
    default:
        return 0xFF;
    }
}

int sssv_native_decode_level_commands(const uint8_t *src, size_t src_len,
                                      uint8_t *dst, size_t dst_capacity,
                                      uint32_t *out_count,
                                      char *reason, size_t reason_size) {
    if (src == NULL || dst == NULL || out_count == NULL) {
        return fail(reason, reason_size, "cmd-buffer");
    }
    if (src_len < 2) {
        return fail(reason, reason_size, "cmd-header");
    }
    const uint32_t byte_count = read_be16(src);
    if (byte_count < 2u) {
        return fail(reason, reason_size, "cmd-header");
    }
    if ((size_t)byte_count != src_len) {
        return fail(reason, reason_size, "cmd-byte-count");
    }
    if ((byte_count - 2u) % SSSVNX_LEVEL_COMMAND_RECORD_BYTES != 0) {
        return fail(reason, reason_size, "cmd-payload-size");
    }
    const uint32_t count =
        (byte_count - 2u) / SSSVNX_LEVEL_COMMAND_RECORD_BYTES;
    if (count > SSSVNX_LEVEL_COMMAND_CAPACITY ||
        (size_t)count * SSSVNX_LEVEL_COMMAND_RECORD_BYTES > dst_capacity) {
        return fail(reason, reason_size, "cmd-capacity");
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *raw = src + 2u + (size_t)i * 10u;
        uint8_t *out = dst + (size_t)i * 10u;
        const uint16_t cmd_type = read_be16(raw);
        const uint8_t mask = command_swap_mask(cmd_type, raw + 2);
        if (mask == 0xFF) {
            return fail(reason, reason_size, "cmd-type");
        }
        memcpy(out, raw, 10);
        write_le16(out, cmd_type);
        for (unsigned k = 0; k < 4; ++k) {
            if ((mask & (1u << k)) != 0) {
                const size_t off = 2u + (size_t)k * 2u;
                write_le16(out + off, read_be16(raw + off));
            }
        }
    }
    *out_count = count;
    return 0;
}

static int decode_counted_records(uint8_t *data, size_t len,
                                  size_t record_size, size_t swap_prefix,
                                  uint32_t max_count, uint32_t *out_count,
                                  const char *count_token, const char *size_token,
                                  char *reason, size_t reason_size) {
    if (data == NULL || out_count == NULL) {
        return fail(reason, reason_size, "record-buffer");
    }
    if (len < 2) {
        return fail(reason, reason_size, count_token);
    }
    const uint16_t count = read_be16(data);
    if (count > 0x7FFFu || (uint32_t)count > max_count) {
        return fail(reason, reason_size, count_token);
    }
    if ((size_t)count > (len - 2u) / record_size ||
        2u + (size_t)count * record_size != len) {
        return fail(reason, reason_size, size_token);
    }
    write_le16(data, count);
    for (size_t i = 0; i < (size_t)count; ++i) {
        uint8_t *record = data + 2u + i * record_size;
        for (size_t off = 0; off < swap_prefix; off += 2) {
            swap16_at(record, off);
        }
    }
    *out_count = count;
    return 0;
}

int sssv_native_decode_level_cob(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    return decode_counted_records(data, len, 22u, 20u, 0x7FFFu, out_count,
                                  "cob-count", "cob-size", reason, reason_size);
}

int sssv_native_decode_level_can(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    return decode_counted_records(data, len, 16u, 16u, 0x7FFFu, out_count,
                                  "can-count", "can-size", reason, reason_size);
}

int sssv_native_decode_level_joi(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    return decode_counted_records(data, len, 6u, 6u, 0x7FFFu, out_count,
                                  "joi-count", "joi-size", reason, reason_size);
}

int sssv_native_decode_level_cha(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    return decode_counted_records(data, len, 26u, 24u, 0x7FFFu, out_count,
                                  "cha-count", "cha-size", reason, reason_size);
}

int sssv_native_decode_level_rng(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    if (data == NULL || out_count == NULL) {
        return fail(reason, reason_size, "rng-buffer");
    }
    if (len < 2) {
        return fail(reason, reason_size, "rng-count");
    }
    const uint16_t count = read_be16(data);
    if (count > SSSVNX_LEVEL_REGION_CAPACITY - 1u) {
        return fail(reason, reason_size, "rng-count");
    }
    if (2u + (size_t)count * 8u != len) {
        return fail(reason, reason_size, "rng-size");
    }
    write_le16(data, count);
    for (size_t i = 0; i < (size_t)count; ++i) {
        swap16_at(data + 2u + i * 8u, 6u);
    }
    *out_count = count;
    return 0;
}

int sssv_native_decode_level_paf(uint8_t *data, size_t len,
                                 uint32_t *out_count, uint32_t *out_bytes_used,
                                 char *reason, size_t reason_size) {
    if (data == NULL || out_count == NULL || out_bytes_used == NULL) {
        return fail(reason, reason_size, "paf-buffer");
    }
    if (len < 2) {
        return fail(reason, reason_size, "paf-header");
    }
    const uint16_t count = read_be16(data);
    if (count > SSSVNX_LEVEL_WAYPOINT_COUNT_CAPACITY) {
        return fail(reason, reason_size, "paf-count");
    }
    size_t ptr = 2u;
    for (size_t i = 0; i < (size_t)count; ++i) {
        if (ptr >= len) {
            return fail(reason, reason_size, "paf-record");
        }
        const size_t points = data[ptr++];
        const size_t need = points * 3u;
        if (need > len - ptr) {
            return fail(reason, reason_size, "paf-record");
        }
        if (ptr - 2u + need > SSSVNX_LEVEL_WAYPOINT_BYTES_CAPACITY) {
            return fail(reason, reason_size, "paf-capacity");
        }
        ptr += need;
    }
    const size_t used = ptr - 2u;
    const size_t expected = 2u + used;
    const size_t padded = expected + (expected & 1u);
    if (len != padded) {
        return fail(reason, reason_size, "paf-size");
    }
    if (padded != expected && data[expected] != 0) {
        return fail(reason, reason_size, "paf-pad");
    }
    write_le16(data, count);
    *out_count = count;
    *out_bytes_used = (uint32_t)used;
    return 0;
}

int sssv_native_decode_level_geo(uint8_t *data, size_t len,
                                 uint32_t *out_faces,
                                 char *reason, size_t reason_size) {
    if (data == NULL || out_faces == NULL) {
        return fail(reason, reason_size, "geo-buffer");
    }
    size_t offset = 0;
    unsigned cells = 0;
    uint32_t faces = 0;
    while (cells < 24u) {
        if (len - offset < 52u) {
            return fail(reason, reason_size, "geo-truncated");
        }
        if (faces >= SSSVNX_LEVEL_GEO_MAX_FACES) {
            return fail(reason, reason_size, "geo-faces");
        }
        const uint16_t flags = read_be16(data + offset);
        write_le16(data + offset, flags);
        for (unsigned k = 0; k < 4u; ++k) {
            const size_t base_vertex = offset + 4u + (size_t)k * 12u;
            swap16_at(data + base_vertex, 0u); /* tc0 */
            swap16_at(data + base_vertex, 2u); /* tc1 */
            swap16_at(data + base_vertex, 8u); /* unk8 */
        }
        ++faces;
        offset += 52u;
        if ((flags & 0x0002u) != 0) {
            ++cells;
        }
    }
    if (len - offset != 4u || data[offset] != 0u || data[offset + 1] != 0u ||
        data[offset + 2] != 0u || data[offset + 3] != 0u) {
        return fail(reason, reason_size, "geo-tail");
    }
    *out_faces = faces;
    return 0;
}

int sssv_native_decode_level_cam(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size) {
    if (data == NULL || out_count == NULL) {
        return fail(reason, reason_size, "cam-buffer");
    }
    if (len < 2) {
        return fail(reason, reason_size, "cam-count");
    }
    const uint16_t count = read_be16(data);
    if (count > SSSVNX_LEVEL_CAMERA_CAPACITY) {
        return fail(reason, reason_size, "cam-count");
    }
    if (2u + (size_t)count * 8u + (size_t)count * 20u != len) {
        return fail(reason, reason_size, "cam-size");
    }
    write_le16(data, count);
    const size_t b_base = 2u + (size_t)count * 8u;
    for (size_t i = 0; i < (size_t)count; ++i) {
        uint8_t *record = data + b_base + i * 20u;
        for (size_t off = 4; off < 20; off += 2) {
            swap16_at(record, off);
        }
    }
    *out_count = count;
    return 0;
}

int sssv_native_decode_level_type14(uint8_t *data, size_t len,
                                    char *reason, size_t reason_size) {
    if (data == NULL) {
        return fail(reason, reason_size, "type14-buffer");
    }
    if (len != SSSVNX_LEVEL_TYPE14_BYTES) {
        return fail(reason, reason_size, "type14-size");
    }
    for (size_t off = 0; off < len; off += 4) {
        write_le32(data + off, read_be32(data + off));
    }
    return 0;
}

int sssv_native_decode_level_type15(uint8_t *data, size_t len,
                                    uint32_t *out_count,
                                    char *reason, size_t reason_size) {
    /* Type 15 entries are opaque 8-byte words; only the count word is
       converted to host order, matching the other counted sections. */
    if (data == NULL || out_count == NULL) {
        return fail(reason, reason_size, "type15-buffer");
    }
    if (len < 2) {
        return fail(reason, reason_size, "type15-count");
    }
    const uint16_t count = read_be16(data);
    if (count > SSSVNX_LEVEL_TYPE15_ENTRIES) {
        return fail(reason, reason_size, "type15-count");
    }
    if (2u + (size_t)count * 8u != len) {
        return fail(reason, reason_size, "type15-size");
    }
    write_le16(data, count);
    *out_count = count;
    return 0;
}

int sssv_native_level_texture_plan(int bank, int level,
                                   SssvLevelTexturePlan *plan,
                                   char *reason, size_t reason_size) {
    static const uint32_t kMipmapBase[4] = {0u, 11u, 21u, 31u};
    static const uint32_t kRegularBase[4] = {0u, 11u, 31u, 21u};
    static const uint32_t kObjectsBase[4] = {0u, 11u, 31u, 21u};
    static const uint32_t kBankPairs[4] = {11u, 10u, 10u, 10u};
    if (plan == NULL) {
        return fail(reason, reason_size, "texture-plan");
    }
    if (bank < 0 || bank > 5) {
        return fail(reason, reason_size, "texture-bank");
    }
    int texture_bank;
    int var_t0;
    if (bank == 4) {
        texture_bank = 5;
        var_t0 = 0;
    } else if (bank == 5) {
        texture_bank = 5;
        var_t0 = 0;
    } else {
        texture_bank = bank;
        var_t0 = bank;
    }
    const int lut_bank = (bank == 4 || bank == 5) ? 0 : bank;
    const int max_level = (int)kBankPairs[lut_bank];
    if (level < 1 || level > max_level) {
        return fail(reason, reason_size, "texture-level");
    }
    const uint32_t level_index = (uint32_t)(level - 1);
    const uint32_t mipmap_pair = kMipmapBase[lut_bank] + level_index;
    const uint32_t regular_pair = kRegularBase[lut_bank] + level_index;
    const uint32_t objects_pair = kObjectsBase[lut_bank] + level_index;
    if (mipmap_pair >= 41u || regular_pair >= 41u || objects_pair >= 41u) {
        return fail(reason, reason_size, "texture-pair");
    }
    plan->input_bank = bank;
    plan->input_level = level;
    plan->lut_bank = lut_bank;
    plan->biome_mipmap_bank = texture_bank;
    plan->biome_regular_bank = var_t0;
    plan->level_index = (int)level_index;
    plan->biome_mipmap_pair = (uint32_t)texture_bank;
    plan->biome_ia16_pair = (uint32_t)texture_bank;
    plan->biome_regular_pair = (uint32_t)var_t0;
    plan->level_mipmap_pair = mipmap_pair;
    plan->level_regular_pair = regular_pair;
    plan->level_objects_pair = objects_pair;
    return 0;
}

int sssv_native_level_span_valid(const void *start, const void *end,
                                 size_t capacity, uint32_t *out_bytes,
                                 char *reason, size_t reason_size) {
    const uintptr_t a = (uintptr_t)start;
    const uintptr_t b = (uintptr_t)end;
    if (a == 0 || b == 0) {
        return fail(reason, reason_size, "span-null");
    }
    if (b <= a) {
        return fail(reason, reason_size, "span-order");
    }
    const uint64_t span = (uint64_t)(b - a);
    if (span > (uint64_t)capacity || span > 0xFFFFFFFFull) {
        return fail(reason, reason_size, "span-capacity");
    }
    if (out_bytes != NULL) {
        *out_bytes = (uint32_t)span;
    }
    return 0;
}
