/*
 * Real staged production Overlay-2 INTRO level-loader host regression.
 *
 * Drives load_level_data(36) from the pinned/staged overlay2_72C680.c with
 * the verified local US 1.0 INTRO ROM data and compares decoded native
 * destinations against an independently generated oracle header. Build with
 * -DTEST_GUARD for the adjacent canary build and without it for ASan.
 */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <ultra64.h>
#include "common.h"
#include "camera.h"

#include "level_loader_host_shared.h"
#include "expected_intro.h"

extern unsigned g_dma_calls_total;
extern unsigned g_dma_invalid_count;
extern unsigned g_spawn_object_calls;
extern unsigned g_spawn_animal_calls;
extern unsigned g_load_commands_calls;
extern unsigned g_geo_consumer_calls;
extern unsigned g_cam_consumer_calls;
extern unsigned g_region_mask_calls;
extern unsigned g_water_grid_calls;
extern unsigned g_load_data_section_calls;
extern unsigned g_zero_commands_calls;
extern unsigned g_joi_calls;
extern unsigned g_cha_calls;
extern unsigned g_terrain_consumer_calls;

extern Entity g_test_avatar_entities[128];
extern Entity g_test_animal_entities[64];
extern u8 g_geo_snapshot[0x25800];
typedef struct {
    u8 id;
    s16 x, z, y, z_rotation, angle, scale;
    Entity *obj;
} TestObjectSpawn;
typedef struct {
    s16 id, x, z, y, rotation, health;
    Animal2 *result;
    Animal *animal;
    Entity *entity;
} TestAnimalSpawn;
typedef struct {
    Entity *object;
    CmdWrapper *commands;
    u8 count;
} TestCommandLoad;
extern TestObjectSpawn g_object_spawns[128];
extern TestAnimalSpawn g_animal_spawns[32];
extern TestCommandLoad g_command_loads[64];

static int g_checks;
static int g_failures;

static void check(int condition, const char *what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        if (g_failures <= 40) {
            printf("FAIL: %s\n", what);
        }
    }
}

static void check_mem(const void *actual, const void *expected, size_t bytes,
                      const char *what) {
    const unsigned char *a = (const unsigned char *)actual;
    const unsigned char *e = (const unsigned char *)expected;
    size_t i;
    for (i = 0; i < bytes; ++i) {
        if (a[i] != e[i]) {
            break;
        }
    }
    ++g_checks;
    if (i != bytes) {
        ++g_failures;
        if (g_failures <= 40) {
            printf("FAIL: %s (first diff at 0x%llX actual=0x%02X expected=0x%02X)\n",
                   what, (unsigned long long)i, a[i], e[i]);
        }
    }
}

static void put_be16(unsigned char *p, unsigned v) {
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)(v & 0xFF);
}

static void put_be32(unsigned char *p, unsigned long v) {
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)((v >> 16) & 0xFF);
    p[2] = (unsigned char)((v >> 8) & 0xFF);
    p[3] = (unsigned char)(v & 0xFF);
}

static void check_level_failure(const char *label, const char *expected_reason) {
    char what[96];
    snprintf(what, sizeof(what), "%s fail calls", label);
    check(g_level_fail_calls == 1, what);
    snprintf(what, sizeof(what), "%s reason '%s' (got '%s')", label,
             expected_reason, g_level_fail_reason);
    check(strcmp((u8 *)g_level_fail_reason, (u8 *)expected_reason) == 0, what);
    snprintf(what, sizeof(what), "%s no invalid DMA", label);
    check(g_dma_invalid_count == 0, what);
    snprintf(what, sizeof(what), "%s emitted only the level DMA", label);
    check(g_dma_call_count == 1, what);
}

static uint64_t fnv1a64(const void *data, size_t bytes) {
    const unsigned char *p = (const unsigned char *)data;
    uint64_t h = 0xCBF29CE484222325ULL;
    size_t i;
    for (i = 0; i < bytes; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    test_reset_doubles();
    /* Runtime-only LevelConfig sentinels must survive the .dat prefix copy. */
    D_803F2D50.entranceTeleporter = (Entity *)(uintptr_t)0x11112222u;
    D_803F2D50.exitTeleporter = (Entity *)(uintptr_t)0x33334444u;
    D_803F2D50.unkC4 = 0x1234;
    D_803F2D50.unkC6 = 0x2345;
    D_803F2D50.evoSuitColor = 0x3456;
    D_803F2D50.screenWidth = 0x4567;
    D_803F2D50.ready = 0x5678;
    D_803F2D50.fovY = 99.0f;
    D_803F2D50.titleText[0] = 0x6789;
    D_803F2D50.titleText[41] = 0x789A;

    g_dma_abort_armed = 1;
    const int jumped = setjmp(g_dma_abort_jmp);
    if (jumped == 0) {
        load_level_data(36);
    }

    printf("run: jumped=%d dma_calls=%u/%u invalid=%u fail_calls=%d "
           "fail_reason=%s\n",
           jumped, g_dma_call_count, g_dma_calls_total, g_dma_invalid_count,
           g_level_fail_calls, g_level_fail_reason);
    printf("observed dat: segment=%d textureBank=%d sourceFovY=%d fovY=%.1f "
           "nearClip=%d farClip=%d animalId=%d primDepth=%d\n",
           (int)D_803F2D50.segment, (int)D_803F2D50.textureBank,
           (int)D_803F2D50.sourceFovY, (double)D_803F2D50.fovY,
           (int)D_803F2D50.nearClip, (int)D_803F2D50.farClip,
           (int)D_803F2D50.animalId, (int)D_803F2D50.primDepthOffset);

    check(jumped == 0, "loader completes without invalid DMA abort");
    check(g_dma_invalid_count == 0, "no invalid DMA request");
    check(g_level_fail_calls == 0, "loader reports success");
    check(g_dma_call_count == EXPECTED_DMA_COUNT, "exact DMA call count");
    check(g_dma_calls_total == EXPECTED_DMA_COUNT, "dma_read total count");
    for (unsigned i = 0; i < EXPECTED_DMA_COUNT && i < g_dma_call_count; ++i) {
        const TestDmaCall *c = &g_dma_calls[i];
        const ExpectedDma *e = &expected_dma[i];
        char label[64];
        snprintf(label, sizeof(label), "dma[%u] valid/offset/bytes", i);
        check(c->valid == 1 && c->offset == (uintptr_t)e->offset &&
              (uint32_t)c->bytes == e->bytes, label);
        snprintf(label, sizeof(label), "dma[%u] destination", i);
        if (e->dest_kind == 0) {
            check(c->destination == (void *)D_80100000, label);
        } else if (e->dest_kind == 1) {
            check(c->destination == (void *)gfxspecific, label);
        } else {
            check(0, label);
        }
    }

    check_mem(&D_803F2D50, expected_dat_prefix, sizeof(expected_dat_prefix),
              "LevelConfig 0xA0 prefix decoded");
    check((int)D_803F2D50.segment == EXPECTED_LEVEL_SEGMENT, "segment");
    check((int)D_803F2D50.textureBank == EXPECTED_LEVEL_TEXTURE_BANK, "textureBank");
    check((int)D_803F2D50.sourceFovY == EXPECTED_LEVEL_SOURCE_FOVY, "sourceFovY");
    check((int)D_803F2D50.nearClip == EXPECTED_LEVEL_NEAR_CLIP, "nearClip");
    check((int)D_803F2D50.farClip == EXPECTED_LEVEL_FAR_CLIP, "farClip");
    check((int)D_803F2D50.animalId == EXPECTED_LEVEL_ANIMAL_ID, "animalId");
    check((int)D_803F2D50.primDepthOffset == EXPECTED_LEVEL_PRIM_DEPTH,
          "primDepthOffset");
    check(D_803F2D50.fovY == (f32)EXPECTED_LEVEL_SOURCE_FOVY,
          "runtime fovY copied from sourceFovY");
    check(D_803F2D50.entranceTeleporter == NULL,
          "entranceTeleporter cleared by load level prologue");
    check(D_803F2D50.exitTeleporter == (Entity *)(uintptr_t)0x33334444u,
          "exitTeleporter runtime field untouched");
    check(D_803F2D50.unkC4 == 0x1234 && D_803F2D50.unkC6 == 0x2345 &&
          D_803F2D50.evoSuitColor == 0x3456 &&
          D_803F2D50.screenWidth == 0x4567 && D_803F2D50.ready == 0x5678 &&
          D_803F2D50.titleText[0] == 0x6789 &&
          D_803F2D50.titleText[41] == 0x789A,
          "runtime-only LevelConfig fields untouched");

    check(D_803E8E54 == EXPECTED_CMD_COUNT, "command count");
    check_mem(D_803E4D40, expected_commands, sizeof(expected_commands),
              "D_803E4D40 converted command table");
    check_mem(D_803E1D30, expected_mat_final, sizeof(expected_mat_final),
              "D_803E1D30 material table after real terrain consumer");
    check(fnv1a64(D_803C0740, sizeof(D_803C0740)) == EXPECTED_GRID_HASH,
          "D_803C0740 terrain grid hash after real terrain consumer");
    check(fnv1a64(D_800BA760, (40 * 0xAB8) + (15 * 0x800)) == EXPECTED_TEXTURE_HASH,
          "D_800BA760 texture unpack hash");
    check(SSSVNX_TEST_GFXSPECIFIC_BYTES >= EXPECTED_OBJECT_SPAN,
          "gfxspecific capacity covers INTRO levelObjects DMA");
    if (SSSVNX_TEST_GFXSPECIFIC_BYTES >= EXPECTED_OBJECT_SPAN) {
        check(fnv1a64(gfxspecific, SSSVNX_TEST_GFXSPECIFIC_BYTES) ==
              EXPECTED_GFXSPECIFIC_HASH, "gfxspecific object segment hash");
    }
#ifdef TEST_GUARD
    {
        const unsigned char *guard = (const unsigned char *)D_800BA760 +
            (40 * 0xAB8) + (15 * 0x800);
        int intact = 1;
        for (unsigned i = 0; i < 64; ++i) {
            if (guard[i] != 0) {
                intact = 0;
                break;
            }
        }
        check(intact, "D_800BA760 canary intact");
    }
    {
        const unsigned char *guard = (const unsigned char *)gfxspecific +
            SSSVNX_TEST_GFXSPECIFIC_BYTES;
        int intact = 1;
        for (unsigned i = 0; i < 64; ++i) {
            if (guard[i] != 0) {
                intact = 0;
                break;
            }
        }
        check(intact, "gfxspecific canary intact");
    }
#endif

    check(g_spawn_object_calls == 7, "7 object spawns");
    check(g_spawn_animal_calls == 7, "7 animal spawns");
    check(g_load_commands_calls == EXPECTED_LOAD_CALL_COUNT,
          "command attachments");
    check(g_geo_consumer_calls == 1, "geometry consumer called once");
    check(g_cam_consumer_calls == 1, "camera consumer called once");
    check(g_region_mask_calls == 1, "region mask builder called once");
    check(g_water_grid_calls == 1, "water grid initializer called once");
    check(g_load_data_section_calls == 1, "load_data_section called once");
    check(g_zero_commands_calls == 1, "command zero helper called once");
    check(g_joi_calls == 0 && g_cha_calls == 0, "empty INTRO joi/cha do not spawn");

    for (unsigned i = 0; i < 7; ++i) {
        const ExpectedCob *e = &expected_cobs[i];
        const TestObjectSpawn *s = &g_object_spawns[i];
        check(s->id == e->id && s->x == e->x && s->z == e->z && s->y == e->y &&
              s->z_rotation == e->zrot && s->angle == e->angle &&
              s->scale == e->scale, "spawn_object decoded arguments");
        if (s->obj != NULL) {
            check(s->obj->unk3E == (u16)e->unkc && s->obj->cmdIndex == (u16)e->unk12,
                  "spawned object unk3E/cmdIndex");
        }
    }
    for (unsigned i = 0; i < 7; ++i) {
        const ExpectedCan *e = &expected_cans[i];
        const TestAnimalSpawn *s = &g_animal_spawns[i];
        check(s->id == e->id && s->x == e->x && s->z == e->z && s->y == e->y &&
              s->rotation == e->rotation && s->health == e->health,
              "spawn_animal decoded arguments");
        if (s->entity != NULL) {
            check(s->entity->cmdIndex == (u16)e->unke,
                  "spawned animal cmdIndex");
        }
    }
    for (unsigned i = 0; i < EXPECTED_LOAD_CALL_COUNT && i < g_load_commands_calls; ++i) {
        const ExpectedLoadCall *e = &expected_load_calls[i];
        const TestCommandLoad *c = &g_command_loads[i];
        check(c->commands == &D_803E4D40[e->command_index] &&
              (int)c->count == e->count, "load_commands_into_object attachment");
    }

    check_mem(D_803E2930, expected_type14, sizeof(expected_type14),
              "D_803E2930 type14 scroll table");
    check_mem(D_803B1D20_7C33D0, expected_type15, sizeof(expected_type15),
              "D_803B1D20_7C33D0 type15 table");
    check_mem(D_803A6D14_7B83C4, expected_cam_a, sizeof(expected_cam_a),
              "D_803A6D14 camera regions");
    check_mem(D_803A7114_7B87C4, expected_cam_b, sizeof(expected_cam_b),
              "D_803A7114 camera configs");
    check_mem(gLevelRegions, expected_regions, sizeof(expected_regions),
              "gLevelRegions decoded table");
    check_mem(gWaypointPathBuffer, expected_waypoint_buffer,
              sizeof(expected_waypoint_buffer), "waypoint path buffer");
    check(gWaypointPathCount == 1 &&
          (u8 *)gWaypointPaths[0] == gWaypointPathBuffer,
          "waypoint path pointer/count");
    check_mem(g_geo_snapshot, expected_geometry, sizeof(expected_geometry),
              "geometry section decoded before real consumer boundary");

    /* Malformed level streams must fail closed through the real staged loader. */
    {
        static unsigned char frame[4224];
        const uintptr_t level_offset = (uintptr_t)expected_dma[0].offset;
        check(expected_dma[0].bytes <= sizeof(frame), "malformed fixture capacity");

        memset(frame, 0, sizeof(frame));
        put_be32(frame, 5000ul);
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("outer raw length", "chunk-raw-length");

        memset(frame, 0, sizeof(frame));
        put_be32(frame, 0ul);
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("empty outer stream", "section-tag");

        memset(frame, 0, sizeof(frame));
        put_be32(frame, 1ul);
        frame[4] = 0xFFu;
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("unknown section type", "section-type");

        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 12;
            put_be32(frame + p, 160ul);
            p += 4;
            put_be16(frame + p + 0x20, 7u);
            put_be16(frame + p + 0x52, 1u);
            p += 160;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("invalid .dat texture bank", "texture-bank");

        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 4;
            put_be32(frame + p, 12ul);
            p += 4;
            put_be16(frame + p, 12u);
            put_be16(frame + p + 2, 0x00FFu);
            p += 12;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("unknown command type", "cmd-type");

        /* .cmd semantic object id 247 (above 246). */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 4;
            put_be32(frame + p, 12ul);
            p += 4;
            put_be16(frame + p, 12u);
            put_be16(frame + p + 2, 16u); /* command type 16 */
            frame[p + 2 + 2] = 247u;      /* payload offset 0 id */
            p += 12;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("command object id", "cmd-index");

        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 10;
            put_be32(frame + p, 52ul);
            p += 4;
            p += 52;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("truncated geometry", "geo-truncated");

        /* .cmd then .cob: reference idx=1, length=1 with one command must
           still reject because load_commands_into_object() reads &cmds[1]. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 4;
            put_be32(frame + p, 12ul);
            p += 4;
            put_be16(frame + p, 12u);
            put_be16(frame + p + 2, 0u);
            p += 12;
            frame[p++] = 0;
            put_be32(frame + p, 24ul);
            p += 4;
            put_be16(frame + p, 1u); /* count */
            /* record at p+2: id=0, reference=1, commandsLength=1 */
            put_be16(frame + p + 2 + 16, 1u);
            frame[p + 2 + 20] = 1u;
            p += 24;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("cob command reference one-past", "cob-command-ref");

        /* The exact valid boundary (ref idx=1, commandsLength=0) must pass
           the .cob guard; trailing unknown section then fails closed. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 4;
            put_be32(frame + p, 12ul);
            p += 4;
            put_be16(frame + p, 12u);
            put_be16(frame + p + 2, 0u);
            p += 12;
            frame[p++] = 0;
            put_be32(frame + p, 24ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2 + 16, 1u);
            p += 24;
            frame[p++] = 0xFFu;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("cob last-command boundary", "section-type");

        /* .cob with object id 247 (above 246 table entries). */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 0;
            put_be32(frame + p, 24ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2, 247u);
            p += 24;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("cob object id", "cob-object-id");

        /* .can with 51 records exceeds the 50-slot animal state. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 1;
            put_be32(frame + p, 818ul);
            p += 4;
            put_be16(frame + p, 51u);
            p += 818;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("can animal capacity", "can-capacity");

        /* .can with animal definition id 68. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 1;
            put_be32(frame + p, 18ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2, 68u);
            p += 18;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("can animal id", "can-id");

        /* .can command index beyond zero commands. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 1;
            put_be32(frame + p, 18ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2 + 12, 1u); /* unkC */
            p += 18;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("can command reference", "can-command-ref");

        /* .joi referenceIdx 8 exceeds unk248[1+idx] capacity (idx < 8). */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 2;
            put_be32(frame + p, 8ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2 + 4, 8u); /* referenceIdx */
            p += 8;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("joi reference idx", "joi-ref");

        /* .cha object ref 170 above 0..169 entity range. */
        memset(frame, 0, sizeof(frame));
        {
            size_t p = 4;
            frame[p++] = 7;
            put_be32(frame + p, 28ul);
            p += 4;
            put_be16(frame + p, 1u);
            put_be16(frame + p + 2 + 14, 170u); /* unkE */
            p += 28;
            put_be32(frame, (unsigned long)(p - 4));
        }
        test_reset_doubles();
        test_set_level_override(level_offset, frame, sizeof(frame));
        load_level_data(36);
        check_level_failure("cha object ref", "cha-ref");
        test_clear_level_override();
    }

    printf("RESULT %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
