/* Runtime asset extraction decoders (portable C, host + Horizon). */
#include "sssvnx_assets.h"

#include <stdlib.h>
#include <string.h>

static void reason_set(char* reason, size_t cap, const char* text) {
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

static uint16_t rd_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t rd_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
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

uint32_t sssvnx_asset_name_hash(const char* name) {
    uint32_t h = 2166136261u;
    if (name == NULL) return 0;
    for (const unsigned char* p = (const unsigned char*)name; *p != 0; ++p) {
        h ^= *p;
        h *= 16777619u;
    }
    return h;
}

static int decode_vtx(uint8_t* dst, const uint8_t* src, uint32_t size) {
    if ((size % 16u) != 0u) return -1;
    for (uint32_t i = 0; i < size; i += 16u) {
        uint8_t* d = dst + i;
        const uint8_t* s = src + i;
        /* Vtx_t { s16 ob[3]; u16 flag; s16 tc[2]; u8 cn[4]; } */
        wr_le16(d + 0, rd_be16(s + 0));
        wr_le16(d + 2, rd_be16(s + 2));
        wr_le16(d + 4, rd_be16(s + 4));
        wr_le16(d + 6, rd_be16(s + 6));
        wr_le16(d + 8, rd_be16(s + 8));
        wr_le16(d + 10, rd_be16(s + 10));
        memcpy(d + 12, s + 12, 4);
    }
    return 0;
}

static int decode_gfx(uint8_t* dst, const uint8_t* src, uint32_t size,
                      uint16_t flags) {
    if ((size % 8u) != 0u) return -1;
    for (uint32_t i = 0; i < size; i += 8u) {
        wr_le32(dst + i, rd_be32(src + i));
        wr_le32(dst + i + 4u, rd_be32(src + i + 4u));
    }
    if ((flags & SSSVNX_ADF_GFX_AVOID_UB_VTX) != 0u && size >= 8u) {
        /* Decompiler AVOID_UB correction: gsSPVertex(..., 5, 0) instead of
           the cartridge's 12. This is executable-source intent, not a copy of
           any ROM payload. */
        wr_le32(dst, 0x0400144Fu);
    }
    return 0;
}

static int decode_be16(uint8_t* dst, const uint8_t* src, uint32_t size) {
    if ((size % 2u) != 0u) return -1;
    for (uint32_t i = 0; i < size; i += 2u) {
        wr_le16(dst + i, rd_be16(src + i));
    }
    return 0;
}

static int decode_rigkeyframe(uint8_t* dst, const uint8_t* src, uint32_t size) {
    if ((size % 14u) != 0u) return -1;
    for (uint32_t i = 0; i < size; i += 14u) {
        for (int f = 0; f < 7; ++f) {
            wr_le16(dst + i + (uint32_t)f * 2u, rd_be16(src + i + (uint32_t)f * 2u));
        }
    }
    return 0;
}

static int decode_demoinput(uint8_t* dst, const uint8_t* src, uint32_t size) {
    if ((size % 6u) != 0u) return -1;
    for (uint32_t i = 0; i < size; i += 6u) {
        uint8_t* d = dst + i;
        const uint8_t* s = src + i;
        wr_le16(d, rd_be16(s));
        d[2] = s[2];
        d[3] = s[3];
        wr_le16(d + 4, rd_be16(s + 4));
    }
    return 0;
}

static int decode_typed(uint8_t* dst, uint32_t cap, const uint8_t* src,
                        uint32_t src_size, const SssvnxTypedRecipe* recipe) {
    if (recipe == NULL) return -1;
    uint32_t stride = 0;
    switch (recipe->elem_kind) {
        case SSSVNX_ELEM_U8: stride = 1; break;
        case SSSVNX_ELEM_S16:
        case SSSVNX_ELEM_U16: stride = 2; break;
        case SSSVNX_ELEM_S32:
        case SSSVNX_ELEM_F32: stride = 4; break;
        case SSSVNX_ELEM_S077: stride = 6; break;
        case SSSVNX_ELEM_S098: stride = 8; break;
        case SSSVNX_ELEM_S099: stride = 24; break;
        case SSSVNX_ELEM_S107: stride = 14; break;
        default: return -1;
    }
    if (recipe->elem_size != stride) return -1;
    const uint64_t need = (uint64_t)recipe->count * stride;
    if (need != src_size || need > cap || (src_size % stride) != 0u) return -1;
    const uint32_t count = recipe->count;
    switch (recipe->elem_kind) {
        case SSSVNX_ELEM_U8:
            memcpy(dst, src, src_size);
            return 0;
        case SSSVNX_ELEM_S16:
        case SSSVNX_ELEM_U16:
            return decode_be16(dst, src, src_size);
        case SSSVNX_ELEM_S32:
        case SSSVNX_ELEM_F32:
            for (uint32_t i = 0; i < src_size; i += 4u) {
                wr_le32(dst + i, rd_be32(src + i));
            }
            return 0;
        case SSSVNX_ELEM_S077:
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* s = src + i * 6u;
                uint8_t* d = dst + i * 6u;
                wr_le16(d + 0, rd_be16(s + 0));
                wr_le16(d + 2, rd_be16(s + 2));
                wr_le16(d + 4, rd_be16(s + 4));
            }
            return 0;
        case SSSVNX_ELEM_S098:
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* s = src + i * 8u;
                uint8_t* d = dst + i * 8u;
                wr_le32(d + 0, rd_be32(s + 0));
                wr_le16(d + 4, rd_be16(s + 4));
                d[6] = 0;
                d[7] = 0;
            }
            return 0;
        case SSSVNX_ELEM_S099:
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t* s = src + i * 24u;
                uint8_t* d = dst + i * 24u;
                wr_le16(d + 0, rd_be16(s + 0));
                d[2] = s[2];
                d[3] = s[3];
                wr_le16(d + 4, rd_be16(s + 4));
                d[6] = s[6];
                memcpy(d + 7, s + 7, 4);
                d[11] = s[11];
                d[12] = s[12];
                d[13] = s[13];
                wr_le16(d + 14, rd_be16(s + 14));
                wr_le16(d + 16, rd_be16(s + 16));
                memcpy(d + 18, s + 18, 6);
            }
            return 0;
        case SSSVNX_ELEM_S107:
            return decode_rigkeyframe(dst, src, src_size);
        default:
            return -1;
    }
}

static int decode_objectdata(uint8_t* dst, uint32_t cap, const uint8_t* src,
                             uint32_t src_size,
                             const SssvnxObjectDataRecipe* recipe) {
    if (recipe == NULL || recipe->n64_stride != 0x9C || recipe->count > 4096 ||
        recipe->binding_count > 4096u ||
        (recipe->binding_count > 0 && recipe->bindings == NULL)) {
        return -1;
    }
    if ((uint64_t)recipe->count * recipe->n64_stride != src_size) return -1;
    /* Host ObjectData layout verified by the target ABI contract:
       0x00 u16 objectType; 0x02 u8 category; 0x03 u8 renderMode;
       0x04 dl1, 0x0C dl2, 0x14 dl3 (3 pointers, 8-byte);
       0x1C unk10 s32; 0x20 unk14 u8; 0x21 orientationMode u8;
       0x22 unk16 u16; 0x28 collision pointer;
       ... scalar block follows at 0x30; callback at 0x98? Use the host
       struct definition in compat/generated C instead of hard-coded offsets? */
    /* The generated skeleton C exposes the exact field layout through the
       ObjectData type; decode with offsetof-derived constants emitted in
       recipes would be overkill. We frame the host layout explicitly here and
       pin it with static assertions in the generated skeleton. */
    /* Host layout (LP64):
       0x00 u16 objectType, 0x02 u8 category, 0x03 u8 renderMode,
       0x04 padding (pointer alignment), 0x08 void* dl1, 0x10 void* dl2,
       0x18 void* dl3, 0x20 s32 unk10, 0x24 u8 unk14, 0x25 u8 orientationMode,
       0x26 u16 unk16, 0x28 void* collision,
       0x30 u16 collisionIdx, 0x32 s16 pad1E,
       0x34 s32 unk20[5][4] (80 bytes) -> 0x84,
       0x84 u16 unk70, 0x86 u16 depth, 0x88 s16 width,
       0x8A s16 bodyHeight, 0x8C s16 headHeight, 0x8E u16 collideHeight,
       0x90 u16 mass, 0x92 s16 frictionMultiplier, 0x94 s16 unk80,
       0x96 u8 behaviourFlags, 0x97 u8 unk83, 0x98 callback ptr,
       0xA0 u8 unk88, 0xA1 u8 unk89, 0xA2 u8 maxHealth, 0xA3 u8 armour,
       0xA4 u8 collisionDamageFactor, 0xA5 u8 contactDamage,
       0xA6 u16 unk8E, 0xA8 u8 unk90,0xA9 unk91,0xAA unk92,0xAB unk93,
       0xAC s8 unk94, 0xAD u8 pad95, 0xAE u8 shadow, 0xAF u8 shadowScaleX,
       0xB0 u8 shadowScaleY, 0xB1 s8 shadowAlpha, 0xB2 s16 unk9A,
       size 0xB8. */
    const uint32_t host_stride = 0xB8u;
    if ((uint64_t)recipe->count * host_stride > cap) return -1;
    memset(dst, 0, (size_t)recipe->count * host_stride);
    for (uint32_t r = 0; r < recipe->count; ++r) {
        const uint8_t* s = src + (uint64_t)r * recipe->n64_stride;
        uint8_t* d = dst + (uint64_t)r * host_stride;
        wr_le16(d + 0x00, rd_be16(s + 0x00));
        d[0x02] = s[0x02];
        d[0x03] = s[0x03];
        wr_le32(d + 0x20, rd_be32(s + 0x10));
        d[0x24] = s[0x14];
        d[0x25] = s[0x15];
        wr_le16(d + 0x26, rd_be16(s + 0x16));
        wr_le16(d + 0x30, rd_be16(s + 0x1C));
        wr_le16(d + 0x32, rd_be16(s + 0x1E));
        for (uint32_t w = 0; w < 20u; ++w) {
            wr_le32(d + 0x34 + w * 4u, rd_be32(s + 0x20 + w * 4u));
        }
        wr_le16(d + 0x84, rd_be16(s + 0x70));
        wr_le16(d + 0x86, rd_be16(s + 0x72));
        wr_le16(d + 0x88, rd_be16(s + 0x74));
        wr_le16(d + 0x8A, rd_be16(s + 0x76));
        wr_le16(d + 0x8C, rd_be16(s + 0x78));
        wr_le16(d + 0x8E, rd_be16(s + 0x7A));
        wr_le16(d + 0x90, rd_be16(s + 0x7C));
        wr_le16(d + 0x92, rd_be16(s + 0x7E));
        wr_le16(d + 0x94, rd_be16(s + 0x80));
        d[0x96] = s[0x82];
        d[0x97] = s[0x83];
        d[0xA0] = s[0x88];
        d[0xA1] = s[0x89];
        d[0xA2] = s[0x8A];
        d[0xA3] = s[0x8B];
        d[0xA4] = s[0x8C];
        d[0xA5] = s[0x8D];
        wr_le16(d + 0xA6, rd_be16(s + 0x8E));
        d[0xA8] = s[0x90];
        d[0xA9] = s[0x91];
        d[0xAA] = s[0x92];
        d[0xAB] = s[0x93];
        d[0xAC] = s[0x94];
        d[0xAD] = s[0x95];
        d[0xAE] = s[0x96];
        d[0xAF] = s[0x97];
        d[0xB0] = s[0x98];
        d[0xB1] = s[0x99];
        wr_le16(d + 0xB2, rd_be16(s + 0x9A));
    }
    for (uint32_t i = 0; i < recipe->binding_count; ++i) {
        const SssvnxObjectBinding* b = &recipe->bindings[i];
        if (b->row >= recipe->count) return -1;
        uint8_t* d = dst + (uint64_t)b->row * host_stride;
        uintptr_t ptr = (uintptr_t)b->host_ptr;
        switch (b->field) {
            case 0: memcpy(d + 0x08, &ptr, sizeof(ptr)); break;
            case 1: memcpy(d + 0x10, &ptr, sizeof(ptr)); break;
            case 2: memcpy(d + 0x18, &ptr, sizeof(ptr)); break;
            case 3: memcpy(d + 0x28, &ptr, sizeof(ptr)); break;
            case 4: memcpy(d + 0x98, &ptr, sizeof(ptr)); break;
            default: return -1;
        }
    }
    return 0;
}

static int decode_riganim(uint8_t* dst, uint32_t cap, const uint8_t* src,
                          uint32_t src_size,
                          const SssvnxRigAnimationRecipe* recipe) {
    if (recipe == NULL || recipe->track_count != 10 || src_size < 84u) return -1;
    const uint32_t need = 8u + recipe->track_count * 16u; /* host LP64 */
    if (need > cap) return -1;
    memset(dst, 0, need);
    const uint16_t track_count = rd_be16(src);
    wr_le16(dst, track_count);
    for (uint32_t i = 0; i < recipe->track_count; ++i) {
        const uint32_t n64_ptr = rd_be32(src + 4u + i * 8u);
        const uint16_t count = rd_be16(src + 4u + i * 8u + 4u);
        if (n64_ptr != recipe->expected_ptrs[i]) return -1;
        uintptr_t ptr = (uintptr_t)recipe->arrays[i];
        if (n64_ptr == 0 && ptr != 0) return -1;
        if (n64_ptr != 0 && ptr == 0) return -1;
        uint8_t* d = dst + 8u + i * 16u;
        memcpy(d, &ptr, sizeof(ptr));
        wr_le16(d + 8, count);
    }
    return 0;
}

int sssvnx_asset_extract_rom(const SssvnxAssetDescriptor* asset,
                             const uint8_t* rom, uint32_t rom_size,
                             uint32_t* out_rom_offset, uint32_t* out_size,
                             char* reason, size_t reason_cap) {
    if (asset == NULL || rom == NULL || out_rom_offset == NULL ||
        out_size == NULL) {
        reason_set(reason, reason_cap, "argument");
        return -1;
    }
    if (asset->kind == SSSVNX_AK_ZERO) {
        *out_rom_offset = 0;
        *out_size = 0;
        return 0;
    }
    uint32_t size = asset->size;
    if (asset->kind == SSSVNX_AK_IMAGE_RNC) {
        if (asset->rom_offset > rom_size || rom_size - asset->rom_offset < 18u) {
            reason_set(reason, reason_cap, "rnc-range");
            return -1;
        }
        const uint8_t* h = rom + asset->rom_offset;
        if (h[0] != 'R' || h[1] != 'N' || h[2] != 'C' || (h[3] != 1 && h[3] != 2)) {
            reason_set(reason, reason_cap, "rnc-header");
            return -1;
        }
        const uint32_t compressed = rd_be32(h + 8);
        if (compressed == 0 || compressed > 0xFFFFFFFFu - 18u) {
            reason_set(reason, reason_cap, "rnc-size");
            return -1;
        }
        size = 18u + compressed;
    }
    if (asset->rom_offset > rom_size || size > rom_size - asset->rom_offset) {
        reason_set(reason, reason_cap, "rom-range");
        return -1;
    }
    if (size > asset->capacity) {
        reason_set(reason, reason_cap, "capacity");
        return -1;
    }
    *out_rom_offset = asset->rom_offset;
    *out_size = size;
    return 0;
}

int sssvnx_asset_decode(const SssvnxAssetDescriptor* asset,
                        const SssvnxAssetRecipes* recipes,
                        const uint8_t* bytes, uint32_t bytes_size,
                        char* reason, size_t reason_cap) {
    if (asset == NULL || asset->dest == NULL) {
        reason_set(reason, reason_cap, "argument");
        return -1;
    }
    uint8_t* dst = (uint8_t*)asset->dest;
    switch (asset->kind) {
        case SSSVNX_AK_ZERO:
            if (bytes_size != 0) {
                reason_set(reason, reason_cap, "zero-size");
                return -1;
            }
            memset(dst, 0, asset->capacity);
            return 0;
        case SSSVNX_AK_IMAGE_RNC:
            /* RNC length is dynamic (18-byte header + compressed payload) and
               is validated against the ROM/archive stream at extraction. */
            if (bytes_size < 18u || bytes_size > asset->capacity) {
                reason_set(reason, reason_cap, "rnc-size");
                return -1;
            }
            memcpy(dst, bytes, bytes_size);
            return 0;
        case SSSVNX_AK_IMAGE_RAW:
        case SSSVNX_AK_IMAGE_BIN:
        case SSSVNX_AK_IMAGE_GLYPH:
            if (bytes_size != asset->size || bytes_size > asset->capacity) {
                reason_set(reason, reason_cap, "image-size");
                return -1;
            }
            memcpy(dst, bytes, bytes_size);
            return 0;
        case SSSVNX_AK_RAW8:
            if (bytes_size != asset->size || bytes_size > asset->capacity) {
                reason_set(reason, reason_cap, "raw-size");
                return -1;
            }
            memcpy(dst, bytes, bytes_size);
            return 0;
        case SSSVNX_AK_BE16:
            if (bytes_size != asset->size || bytes_size > asset->capacity ||
                decode_be16(dst, bytes, bytes_size) != 0) {
                reason_set(reason, reason_cap, "be16-decode");
                return -1;
            }
            return 0;
        case SSSVNX_AK_VTX:
            if (bytes_size != asset->size || bytes_size > asset->capacity ||
                decode_vtx(dst, bytes, bytes_size) != 0) {
                reason_set(reason, reason_cap, "vtx-decode");
                return -1;
            }
            return 0;
        case SSSVNX_AK_GFX:
            if (bytes_size != asset->size || bytes_size > asset->capacity ||
                decode_gfx(dst, bytes, bytes_size, asset->flags) != 0) {
                reason_set(reason, reason_cap, "gfx-decode");
                return -1;
            }
            return 0;
        case SSSVNX_AK_RIGKEYFRAME:
            if (bytes_size != asset->size || bytes_size > asset->capacity ||
                decode_rigkeyframe(dst, bytes, bytes_size) != 0) {
                reason_set(reason, reason_cap, "rigkeyframe-decode");
                return -1;
            }
            return 0;
        case SSSVNX_AK_DEMOINPUT:
            if (bytes_size != asset->size || bytes_size > asset->capacity ||
                decode_demoinput(dst, bytes, bytes_size) != 0) {
                reason_set(reason, reason_cap, "demoinput-decode");
                return -1;
            }
            return 0;
        case SSSVNX_AK_TYPED: {
            if (recipes == NULL || asset->aux >= recipes->typed_count) {
                reason_set(reason, reason_cap, "typed-recipe");
                return -1;
            }
            if (decode_typed(dst, asset->capacity, bytes, bytes_size,
                             &recipes->typed[asset->aux]) != 0) {
                reason_set(reason, reason_cap, "typed-decode");
                return -1;
            }
            return 0;
        }
        case SSSVNX_AK_OBJECTDATA: {
            if (recipes == NULL ||
                asset->aux >= recipes->object_data_count) {
                reason_set(reason, reason_cap, "object-recipe");
                return -1;
            }
            if (decode_objectdata(dst, asset->capacity, bytes, bytes_size,
                                  &recipes->object_data[asset->aux]) != 0) {
                reason_set(reason, reason_cap, "object-decode");
                return -1;
            }
            return 0;
        }
        case SSSVNX_AK_RIGANIM: {
            if (recipes == NULL || asset->aux >= recipes->rig_anim_count) {
                reason_set(reason, reason_cap, "riganim-recipe");
                return -1;
            }
            if (decode_riganim(dst, asset->capacity, bytes, bytes_size,
                               &recipes->rig_anim[asset->aux]) != 0) {
                reason_set(reason, reason_cap, "riganim-decode");
                return -1;
            }
            return 0;
        }
        default:
            reason_set(reason, reason_cap, "asset-kind");
            return -1;
    }
}

int sssvnx_assets_apply_from_rom(const uint8_t* rom, uint32_t rom_size,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 const SssvnxAssetRecipes* recipes,
                                 SssvnxAssetProgress progress, void* user,
                                 char* reason, size_t reason_cap) {
    if (rom == NULL || assets == NULL) {
        reason_set(reason, reason_cap, "argument");
        return -1;
    }
    for (uint32_t i = 0; i < asset_count; ++i) {
        const SssvnxAssetDescriptor* a = &assets[i];
        uint32_t off = 0, size = 0;
        if (sssvnx_asset_extract_rom(a, rom, rom_size, &off, &size, reason,
                                     reason_cap) != 0) {
            return -1;
        }
        if (sssvnx_asset_decode(a, recipes, size ? rom + off : NULL, size,
                                reason, reason_cap) != 0) {
            return -1;
        }
        if (progress != NULL) progress(user, i + 1u, asset_count, "extract");
    }
    return 0;
}
