/*
 * Runtime asset descriptors and extraction decoders for the native SSSV route.
 *
 * The executable contains only BSS skeletons, address descriptors and compact
 * extraction recipes. All original game data bytes come from the verified ROM
 * (first launch archive creation) or from the validated local O2R archive.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SSSVNX_AK_RAW8 = 1,          /* portable byte copy (glyph/padding/raw) */
    SSSVNX_AK_BE16 = 2,          /* array of big-endian 16-bit values */
    SSSVNX_AK_VTX = 3,           /* Vtx array: BE fields -> host Vtx */
    SSSVNX_AK_GFX = 4,           /* Gfx array: BE words -> host Gfx */
    SSSVNX_AK_RIGKEYFRAME = 5,   /* 7xBE16 RigKeyframe records */
    SSSVNX_AK_DEMOINPUT = 6,     /* DemoInput records */
    SSSVNX_AK_IMAGE_RAW = 7,     /* extracted image/palette bytes */
    SSSVNX_AK_IMAGE_RNC = 8,     /* RNC stream bytes */
    SSSVNX_AK_IMAGE_BIN = 9,     /* extracted binary asset bytes */
    SSSVNX_AK_ZERO = 10,         /* deliberate zero-filled source placeholder */
    SSSVNX_AK_TYPED = 11,        /* typed generated overlay/standalone data */
    SSSVNX_AK_OBJECTDATA = 12,   /* ObjectData table with pointer bindings */
    SSSVNX_AK_RIGANIM = 13,      /* RigAnimation with keyframe bindings */
    SSSVNX_AK_IMAGE_GLYPH = 14,  /* glyph width table (byte copy) */
} SssvnxAssetKind;

enum {
    SSSVNX_ADF_GFX_AVOID_UB_VTX = 1u << 0,
};

typedef enum {
    SSSVNX_ELEM_U8 = 1,
    SSSVNX_ELEM_S16 = 2,
    SSSVNX_ELEM_U16 = 3,
    SSSVNX_ELEM_S32 = 4,
    SSSVNX_ELEM_F32 = 5,
    SSSVNX_ELEM_S077 = 6,
    SSSVNX_ELEM_S098 = 7,
    SSSVNX_ELEM_S099 = 8,
    SSSVNX_ELEM_S107 = 9,
} SssvnxElemKind;

typedef struct {
    uint32_t rom_offset;
    uint32_t count;
    uint16_t elem_kind;
    uint16_t elem_size;
} SssvnxTypedRecipe;

typedef struct {
    uint16_t row;
    uint8_t field; /* 0 dl1, 1 dl2, 2 dl3, 3 collision, 4 callback */
    uint8_t reserved;
    const void* host_ptr;
} SssvnxObjectBinding;

typedef struct {
    uint32_t rom_offset;
    uint32_t count;      /* rows */
    uint16_t n64_stride; /* 0x9C */
    uint16_t reserved;
    const SssvnxObjectBinding* bindings;
    uint32_t binding_count;
    uint32_t reserved2;
} SssvnxObjectDataRecipe;

typedef struct {
    uint32_t rom_offset;
    uint32_t track_count; /* 10 */
    const void* arrays[10]; /* host RigKeyframe array pointers (or null) */
    uint32_t expected_ptrs[10]; /* N64 pointer tokens in ROM */
} SssvnxRigAnimationRecipe;

typedef struct {
    const SssvnxTypedRecipe* typed;
    uint32_t typed_count;
    const SssvnxObjectDataRecipe* object_data;
    uint32_t object_data_count;
    const SssvnxRigAnimationRecipe* rig_anim;
    uint32_t rig_anim_count;
} SssvnxAssetRecipes;

typedef struct {
    const char* name;
    uint32_t id;
    uint32_t name_hash;
    void* dest;
    uint32_t capacity;
    uint32_t rom_offset;
    uint32_t size;
    uint32_t aux; /* index into the recipe table for its kind */
    uint16_t kind;
    uint16_t flags;
} SssvnxAssetDescriptor;

typedef void (*SssvnxAssetProgress)(void* user, uint32_t completed,
                                    uint32_t total, const char* phase);

/* Decode one canonical portable byte stream into its BSS destination. */
int sssvnx_asset_decode(const SssvnxAssetDescriptor* asset,
                        const SssvnxAssetRecipes* recipes,
                        const uint8_t* bytes, uint32_t bytes_size,
                        char* reason, size_t reason_cap);

/* Extract canonical bytes for an asset from the verified ROM. */
int sssvnx_asset_extract_rom(const SssvnxAssetDescriptor* asset,
                             const uint8_t* rom, uint32_t rom_size,
                             uint32_t* out_rom_offset, uint32_t* out_size,
                             char* reason, size_t reason_cap);

/* Validate/apply descriptors directly from ROM (host/oracle path). */
int sssvnx_assets_apply_from_rom(const uint8_t* rom, uint32_t rom_size,
                                 const SssvnxAssetDescriptor* assets,
                                 uint32_t asset_count,
                                 const SssvnxAssetRecipes* recipes,
                                 SssvnxAssetProgress progress, void* user,
                                 char* reason, size_t reason_cap);

uint32_t sssvnx_asset_name_hash(const char* name);

/* Generated table for the linked game build (sssvnx_asset_table.c). */
extern const SssvnxAssetDescriptor g_sssvnx_assets[];
extern const uint32_t g_sssvnx_asset_count;
extern const SssvnxAssetRecipes g_sssvnx_asset_recipes;

#ifdef __cplusplus
}
#endif
