#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Portable serialized-level-data boundary for the native SSSV source route.
 *
 * The N64 level streams (svle pack.py) store all multi-byte fields big-endian.
 * Native AArch64 is little-endian, so the production loader must decode fields
 * explicitly against actual input lengths and destination capacities before
 * handing records to the original game consumers. Opaque padding bytes and
 * runtime-only structures are preserved byte-for-byte.
 */

#define SSSVNX_LEVEL_CONFIG_WIRE_BYTES 0xA0u
/* Original copy_or_extract() apparent capacity argument (0x25800), also the
   size of one gFramebuffer plane and below D_80100000's 0x40000 capacity. */
#define SSSVNX_LEVEL_SCRATCH_CAPACITY 0x25800u
/* Actual native D_80100000 capacity (u32[65536]). */
#define SSSVNX_LEVEL_D80100000_CAPACITY 0x40000u
/* Native D_803E4D40 command storage: 1666 * sizeof(CmdWrapper) == 16660. */
#define SSSVNX_LEVEL_COMMAND_CAPACITY 1666u
#define SSSVNX_LEVEL_COMMAND_RECORD_BYTES 10u
/* Native staged gfxspecific capacity (0x9C40): covers the largest
   levelObjects DMA (SMASHING_START 0x9990) and matches the original contiguous
   gfxspecific + D_800B49A0 + D_800B68E0 span (16000+8000+16000). */
#define SSSVNX_LEVEL_OBJECTS_CAPACITY 0x9C40u
/* Native D_800BA760[(40*0xAB8)+(15*0x800)] = 0x224C0. */
#define SSSVNX_LEVEL_TEXTURE_BUFFER_BYTES 0x224C0u
#define SSSVNX_LEVEL_BA16_SLOT 0xAB8u
#define SSSVNX_LEVEL_BA8_SLOT 0x800u
/* Destination offsets/capacities for the five texture regions. The biome
   mipmap slot spans 21 slots on the verified jungle asset; its spill is
   overwritten by the subsequent level mipmap unpack, matching the original
   load order. All regions remain within D_800BA760. */
#define SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET 0u
#define SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET (20u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET (32u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET (40u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET \
    ((40u * SSSVNX_LEVEL_BA16_SLOT) + (5u * SSSVNX_LEVEL_BA8_SLOT))
#define SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_BYTES (21u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_BYTES (12u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_BIOME_IA16_BYTES (8u * SSSVNX_LEVEL_BA16_SLOT)
#define SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_BYTES (5u * SSSVNX_LEVEL_BA8_SLOT)
#define SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_BYTES (10u * SSSVNX_LEVEL_BA8_SLOT)
#define SSSVNX_LEVEL_WAYPOINT_COUNT_CAPACITY 64u
#define SSSVNX_LEVEL_WAYPOINT_BYTES_CAPACITY 1100u
#define SSSVNX_LEVEL_REGION_CAPACITY 65u
#define SSSVNX_LEVEL_CAMERA_CAPACITY 128u
#define SSSVNX_LEVEL_TYPE14_BYTES 2048u
#define SSSVNX_LEVEL_TYPE15_ENTRIES 64u
#define SSSVNX_LEVEL_OBJECT_DATA_COUNT 247u
#define SSSVNX_LEVEL_ANIMAL_DEF_COUNT 68u
#define SSSVNX_LEVEL_OBJECT_ENTITY_COUNT 170u
#define SSSVNX_LEVEL_ANIMAL_SLOT_CAPACITY 50u
#define SSSVNX_LEVEL_JOI_REFERENCE_CAPACITY 8u
/* Maximum verified face count across the 36 US level streams (HOPPA_CHOPPA). */
#define SSSVNX_LEVEL_GEO_MAX_FACES 2083u

typedef struct {
    int is_rnc;
    uint8_t method;
    uint32_t compressed_total;   /* wire bytes consumed, including header */
    uint32_t uncompressed_size;  /* decoded payload length */
} SssvLevelChunkInfo;

/*
 * Bounded RNC level decoder implemented in the staged game src.us/core/rnc.c.
 * src_size is the actual number of readable bytes from src; dst_capacity is
 * the actual byte capacity of dst. Returns 0 on success, negative on rejection.
 */
int sssv_native_unpack_rnc_bounded(const uint8_t *src, uint32_t src_size,
                                   uint8_t *dst, uint32_t dst_capacity,
                                   uint32_t *out_size);

/* Validate an RNC/raw chunk header against the actual remaining input and
   destination capacity. Does not read past src_available. */
int sssv_native_level_chunk_info(const uint8_t *src, size_t src_available,
                                 size_t dst_capacity, SssvLevelChunkInfo *out,
                                 char *reason, size_t reason_size);

/* .dat: decode the 0xA0-byte serialized LevelConfig prefix into dst. The
   multibyte fields used by LevelConfig are converted to host order; opaque
   padding bytes are copied unchanged. dst must point at the native
   LevelConfig prefix (ABI offsets are pinned by abi_game_contract.c). */
int sssv_native_decode_level_dat(const uint8_t *src, size_t src_len,
                                 uint8_t *dst, size_t dst_len,
                                 char *reason, size_t reason_size);

/* .mat: copy/validate the 256x12-byte material table (all fields are bytes). */
int sssv_native_validate_level_mat(size_t src_len, size_t dst_capacity,
                                   char *reason, size_t reason_size);

/* .map: validate the 65x97x8-byte terrain map before the engine consumer. */
int sssv_native_validate_level_map(size_t src_len, size_t dst_capacity,
                                   char *reason, size_t reason_size);

/* .cmd: decode byte_count-prefixed 10-byte commands into dst (native
   endianness per command type). Returns host command count. */
int sssv_native_decode_level_commands(const uint8_t *src, size_t src_len,
                                      uint8_t *dst, size_t dst_capacity,
                                      uint32_t *out_count,
                                      char *reason, size_t reason_size);

/* Count-prefixed fixed-record sections decoded in place. The count word and
   the host-order record fields are converted; trailing byte fields stay raw. */
int sssv_native_decode_level_cob(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);
int sssv_native_decode_level_can(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);
int sssv_native_decode_level_joi(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);
int sssv_native_decode_level_cha(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);

/* .rng: count-prefixed 8-byte LevelRegion records; only alignment (offset 6)
   is a 16-bit field. */
int sssv_native_decode_level_rng(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);

/* .paf: count-prefixed variable-length waypoint paths. No multi-byte fields
   inside the records; validates every length byte, record bounds, the 1100-byte
   destination capacity and the packer's final 2-byte alignment padding. */
int sssv_native_decode_level_paf(uint8_t *data, size_t len,
                                 uint32_t *out_count, uint32_t *out_bytes_used,
                                 char *reason, size_t reason_size);

/* .geo: 52-byte struct102 face records grouped into 4x6 cells terminated by
   flags bit 0x2. Decodes flags/tc0/tc1/unk8 fields in place up to the 24th cell
   end; validates that each consumed record is within len. */
int sssv_native_decode_level_geo(uint8_t *data, size_t len,
                                 uint32_t *out_faces,
                                 char *reason, size_t reason_size);

/* .cam: count-prefixed struct105[] (all bytes) followed by struct074[]
   (bytes 0..3 raw, eight big-endian u16 fields at offsets 4..18). */
int sssv_native_decode_level_cam(uint8_t *data, size_t len,
                                 uint32_t *out_count,
                                 char *reason, size_t reason_size);

/* type 14: 2048-byte table of 512 big-endian 32-bit words. */
int sssv_native_decode_level_type14(uint8_t *data, size_t len,
                                    char *reason, size_t reason_size);

/* type 15: count-prefixed opaque 8-byte entries (no field conversion; the
   pinned source documents this table as write-only). */
int sssv_native_decode_level_type15(uint8_t *data, size_t len,
                                    uint32_t *out_count,
                                    char *reason, size_t reason_size);

typedef struct {
    int input_bank;
    int input_level;
    int lut_bank;             /* 0..3 */
    int biome_mipmap_bank;    /* 0..5 (city remap for input 4/5) */
    int biome_regular_bank;   /* 0..3 (0 for input 4/5) */
    int level_index;          /* 0-based */
    uint32_t biome_mipmap_pair;
    uint32_t biome_ia16_pair;
    uint32_t biome_regular_pair;
    uint32_t level_mipmap_pair;
    uint32_t level_regular_pair;
    uint32_t level_objects_pair;
} SssvLevelTexturePlan;

/*
 * Validate load_level_texture_data()'s bank/level inputs before narrowing or
 * indexing. Mirrors the original segment remapping (bank 4 -> city 5 -> LUT
 * bank 0; bank 5 -> city mipmap + LUT bank 0) and derives legal level ranges
 * from the actual three flat LUT tables: bank 0 has 11 pairs (europe), the
 * other banks have 10. The regular-texture and object LUTs have their
 * bank 2/3 offsets swapped relative to the mipmap LUT, preserved here.
 */
int sssv_native_level_texture_plan(int bank, int level,
                                   SssvLevelTexturePlan *plan,
                                   char *reason, size_t reason_size);

/* Validate a ROM linker start/end pair as unsigned offsets and bound the span
   by the applicable destination capacity. Avoids pointer-relational UB. */
int sssv_native_level_span_valid(const void *start, const void *end,
                                 size_t capacity, uint32_t *out_bytes,
                                 char *reason, size_t reason_size);

/* Implemented by game_glue.cpp (production) or the host test double. */
void sssv_native_level_fail(const char *reason);

#ifdef __cplusplus
}
#endif
