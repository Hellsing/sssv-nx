/*
 * Host-test boundary doubles for the real staged overlay2_72C680.c loader.
 *
 * These definitions provide the platform/game-engine boundary only:
 *   - linker ROM symbols are absolute byte offsets supplied by the generated
 *     test ld_symbols.us.h (same values as the target segment table);
 *   - dma_read copies verified ROM slices into the game's real destination
 *     objects and records every request;
 *   - section consumers that need live game state (spawning, scripts, camera,
 *     water) record calls and return inert test entities;
 *   - terrain_map.c is linked for real, not doubled;
 *   - UnpackRNC/bzero_sssv/memcpy_sssv come from the pinned/staged production
 *     sources.
 * The doubles do not prove gameplay/rendering behavior.
 */

#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

#include <ultra64.h>
#include "structs.h"
#include "functions.h"
#include "functions.us.h"
#include "camera.h"

#include "level_loader_host_shared.h"

/* Optional oversized definitions for the canary build. The arrays that have
   incomplete extern declarations keep the production type and gain trailer
   bytes; fixed-size production arrays stay exactly declared and are checked by
   ASan in the asan build. */
#ifdef TEST_GUARD
#define GUARD_BYTES 64
#else
#define GUARD_BYTES 0
#endif

#define TEST_GFXSPECIFIC_BYTES 16000
#ifndef SSSVNX_TEST_GFXSPECIFIC_BYTES
#define SSSVNX_TEST_GFXSPECIFIC_BYTES TEST_GFXSPECIFIC_BYTES
#endif

u8 gFramebuffer[2][320 * 240 * 2];
u8 D_800BA760[(40 * 0xAB8) + (15 * 0x800) + GUARD_BYTES];
u8 gfxspecific[SSSVNX_TEST_GFXSPECIFIC_BYTES + GUARD_BYTES];
u32 D_80100000[65536 + (GUARD_BYTES / 4)];
u8 *gSegment5Base;
struct050 gAnimalState;
Objects D_801E9EB8;
u16 gWaypointPathCount;
ObjectData D_803A8528_7B9BD8[247];
u8 D_803B1D20_7C33D0[512 + GUARD_BYTES];
s16 gCurrentAnimalIndex;
s16 gNumAnimalsInLevel;
ScreenTransition gScreenTransition;
struct064 D_803E1D30[256 + (GUARD_BYTES / 12)];
struct116 D_803E2930[256 + (GUARD_BYTES / 8)];
CmdWrapper D_803E4D40[1666];
u16 D_803E8E54;
WaypointData *gWaypointPaths[64];
u8 gWaypointPathBuffer[1100 + GUARD_BYTES];
LevelRegion gLevelRegions[65 + (GUARD_BYTES / 8)];
Collision D_803E9840[16];
s16 D_803F28C2;
LevelConfig D_803F2D50;
struct105 D_803A6D14_7B83C4[128];
struct074 D_803A7114_7B87C4[128];
FrameContext gFrameContext[2];

/* Test-owned inert entities/animals for loader consumers. */
Entity g_test_avatar_entities[128];
Entity g_test_animal_entities[64];
Animal2 g_test_animal2[64];
Animal g_test_animals[64];

TestDmaCall g_dma_calls[TEST_DMA_LOG_MAX];
unsigned g_dma_call_count;
unsigned g_dma_invalid_count;
int g_dma_abort_armed;
jmp_buf g_dma_abort_jmp;
int g_level_fail_calls;
char g_level_fail_reason[TEST_LEVEL_FAIL_REASON_MAX];

static int g_level_override_active;
static uintptr_t g_level_override_offset;
static const unsigned char *g_level_override_data;
static uint32_t g_level_override_length;

void test_set_level_override(uintptr_t offset, const unsigned char *data,
                             uint32_t length) {
    g_level_override_active = 1;
    g_level_override_offset = offset;
    g_level_override_data = data;
    g_level_override_length = length;
}

void test_clear_level_override(void) {
    g_level_override_active = 0;
    g_level_override_offset = 0;
    g_level_override_data = NULL;
    g_level_override_length = 0;
}

/* Consumer call counters/snapshots inspected by the test. */
unsigned g_dma_calls_total;
unsigned g_spawn_object_calls;
unsigned g_spawn_animal_calls;
unsigned g_load_commands_calls;
unsigned g_geo_consumer_calls;
unsigned g_cam_consumer_calls;
unsigned g_terrain_consumer_calls;
unsigned g_region_mask_calls;
unsigned g_water_grid_calls;
unsigned g_load_data_section_calls;
unsigned g_zero_commands_calls;
unsigned g_reset_level_calls;
unsigned g_joi_calls;
unsigned g_cha_calls;
unsigned g_func_8012A400_calls;
unsigned g_func_8012AC8C_calls;
unsigned g_water_wave_table_calls;

typedef struct {
    u8 id;
    s16 x, z, y, z_rotation, angle, scale;
    Entity *obj;
} TestObjectSpawn;
TestObjectSpawn g_object_spawns[128];

typedef struct {
    s16 id, x, z, y, rotation, health;
    Animal2 *result;
    Animal *animal;
    Entity *entity;
} TestAnimalSpawn;
TestAnimalSpawn g_animal_spawns[32];

typedef struct {
    Entity *object;
    CmdWrapper *commands;
    u8 count;
} TestCommandLoad;
TestCommandLoad g_command_loads[64];

u8 g_geo_snapshot[0x25800];
u32 g_geo_snapshot_bytes;

void test_reset_dma_log(void) {
    memset(g_dma_calls, 0, sizeof(g_dma_calls));
    g_dma_call_count = 0;
    g_dma_invalid_count = 0;
}

void test_reset_level_fail(void) {
    g_level_fail_calls = 0;
    g_level_fail_reason[0] = '\0';
}

void test_reset_doubles(void) {
    test_reset_dma_log();
    test_reset_level_fail();
    test_clear_level_override();
    g_dma_calls_total = 0;
    g_spawn_object_calls = 0;
    g_spawn_animal_calls = 0;
    g_load_commands_calls = 0;
    g_geo_consumer_calls = 0;
    g_cam_consumer_calls = 0;
    g_terrain_consumer_calls = 0;
    g_region_mask_calls = 0;
    g_water_grid_calls = 0;
    g_load_data_section_calls = 0;
    g_zero_commands_calls = 0;
    g_reset_level_calls = 0;
    g_joi_calls = 0;
    g_cha_calls = 0;
    g_func_8012A400_calls = 0;
    g_func_8012AC8C_calls = 0;
    g_water_wave_table_calls = 0;
    g_geo_snapshot_bytes = 0;
    memset(g_object_spawns, 0, sizeof(g_object_spawns));
    memset(g_animal_spawns, 0, sizeof(g_animal_spawns));
    memset(g_command_loads, 0, sizeof(g_command_loads));
    memset(g_geo_snapshot, 0, sizeof(g_geo_snapshot));
    memset(&gAnimalState, 0, sizeof(gAnimalState));
    memset(&D_801E9EB8, 0, sizeof(D_801E9EB8));
    memset(D_803A8528_7B9BD8, 0, sizeof(D_803A8528_7B9BD8));
    memset(&D_803F2D50, 0, sizeof(D_803F2D50));
    memset(D_803A6D14_7B83C4, 0, sizeof(D_803A6D14_7B83C4));
    memset(D_803A7114_7B87C4, 0, sizeof(D_803A7114_7B87C4));
    memset(D_803E1D30, 0, sizeof(D_803E1D30));
    memset(D_803E2930, 0, sizeof(D_803E2930));
    memset(D_803E4D40, 0, sizeof(D_803E4D40));
    memset(gLevelRegions, 0, sizeof(gLevelRegions));
    memset(gWaypointPaths, 0, sizeof(gWaypointPaths));
    memset(gWaypointPathBuffer, 0, sizeof(gWaypointPathBuffer));
    memset(D_803B1D20_7C33D0, 0, sizeof(D_803B1D20_7C33D0));
    memset(gFramebuffer, 0, sizeof(gFramebuffer));
    memset(D_800BA760, 0, sizeof(D_800BA760));
    memset(gfxspecific, 0, sizeof(gfxspecific));
    memset(D_80100000, 0, sizeof(D_80100000));
    gNumAnimalsInLevel = 0;
    gCurrentAnimalIndex = 0;
    D_801E9EB8.unk0 = D_803A8528_7B9BD8;
    gWaypointPathCount = 0;
    D_803E8E54 = 0;
    g_dma_abort_armed = 0;
    gSegment5Base = NULL;
}

/* ------------------------------------------------------------------------- */
/* Platform doubles                                                          */
/* ------------------------------------------------------------------------- */

void osWritebackDCacheAll(void) {}

void osViBlack(u8 active) {
    (void)active;
}

void osSyncPrintf(const char *fmt, ...) {
    (void)fmt;
}

void dma_read(u8 *devAddr, void *vAddr, s32 nbytes) {
    const uintptr_t offset = (uintptr_t)devAddr;
    ++g_dma_calls_total;
    TestDmaCall *call = NULL;
    if (g_dma_call_count < TEST_DMA_LOG_MAX) {
        call = &g_dma_calls[g_dma_call_count++];
        call->offset = offset;
        call->destination = vAddr;
        call->bytes = nbytes;
        call->valid = 0;
        call->matched_length = 0;
    }
    int valid = 0;
    if (g_level_override_active && offset == g_level_override_offset) {
        if (nbytes >= 0 && (uint32_t)nbytes <= g_level_override_length) {
            valid = 1;
            if (call != NULL) {
                call->valid = 1;
                call->matched_length = g_level_override_length;
            }
            if (vAddr != NULL && nbytes > 0) {
                memcpy(vAddr, g_level_override_data, (size_t)nbytes);
            }
        }
    }
    for (size_t i = 0; !valid && i < g_test_rom_slice_count; ++i) {
        const TestRomSlice *s = &g_test_rom_slices[i];
        if ((uintptr_t)s->offset == offset && nbytes >= 0 &&
            (uint32_t)nbytes <= s->length) {
            valid = 1;
            if (call != NULL) {
                call->valid = 1;
                call->matched_length = s->length;
            }
            if (vAddr != NULL && nbytes > 0) {
                memcpy(vAddr, s->data, (size_t)nbytes);
            }
            break;
        }
    }
    if (!valid) {
        ++g_dma_invalid_count;
        if (g_dma_abort_armed) {
            longjmp(g_dma_abort_jmp, 1);
        }
    }
}

void sssv_native_level_fail(const char *reason) {
    ++g_level_fail_calls;
    if (g_level_fail_calls == 1) {
        size_t n = 0;
        if (reason != NULL) {
            while (reason[n] != '\0' && n + 1 < sizeof(g_level_fail_reason)) {
                g_level_fail_reason[n] = reason[n];
                ++n;
            }
        }
        g_level_fail_reason[n] = '\0';
    }
}

/* ------------------------------------------------------------------------- */
/* Game-engine boundary doubles                                              */
/* ------------------------------------------------------------------------- */

Entity *spawn_object(u8 id, s16 x, s16 z, s16 y, s32 xVel, s32 zVel,
                     s32 yVel, s16 zRotation, s16 yRotation, u16 scale) {
    (void)xVel; (void)zVel; (void)yVel; (void)yRotation;
    const unsigned index = g_spawn_object_calls++;
    Entity *entity = &g_test_avatar_entities[index % 128];
    memset(entity, 0, sizeof(*entity));
    if (index < 128) {
        g_object_spawns[index].id = id;
        g_object_spawns[index].x = x;
        g_object_spawns[index].z = z;
        g_object_spawns[index].y = y;
        g_object_spawns[index].z_rotation = zRotation;
        g_object_spawns[index].angle = yRotation;
        g_object_spawns[index].scale = (s16)scale;
        g_object_spawns[index].obj = entity;
    }
    return entity;
}

Animal2 *spawn_animal(s16 x, s16 z, s16 y, s16 rotation, s16 health, s16 id,
                      s8 arg6) {
    (void)arg6;
    const unsigned index = g_spawn_animal_calls++;
    Animal2 *result = &g_test_animal2[index % 64];
    Entity *entity = &g_test_animal_entities[index % 64];
    memset(result, 0, sizeof(*result));
    memset(entity, 0, sizeof(*entity));
    result->animal = (Animal *)entity;
    if (index < 64) {
        g_animal_spawns[index].id = id;
        g_animal_spawns[index].x = x;
        g_animal_spawns[index].z = z;
        g_animal_spawns[index].y = y;
        g_animal_spawns[index].rotation = rotation;
        g_animal_spawns[index].health = health;
        g_animal_spawns[index].result = result;
        g_animal_spawns[index].animal = (Animal *)entity;
        g_animal_spawns[index].entity = entity;
    }
    if (gNumAnimalsInLevel < 50) {
        gAnimalState.animals[gNumAnimalsInLevel].animal = (Animal *)entity;
        ++gNumAnimalsInLevel;
    }
    return result;
}

void *func_802C93E8_6DAA98(s32 arg0) {
    (void)arg0;
    return &g_test_avatar_entities[0];
}

void func_802C9900_6DAFB0(Entity *arg0, Entity *arg1, u8 arg2) {
    (void)arg0; (void)arg1; (void)arg2;
    ++g_joi_calls;
}

s16 func_802DD090_6EE740(s16 numSegments, s32 length, u8 arg2, s8 arg3,
                         s8 arg4, s32 arg5, s32 arg6, s32 arg7, u8 arg8,
                         u8 arg9, Entity *argA, Entity *argB, s16 argC,
                         s16 argD, s16 argE, s16 argF, s16 arg10, s16 arg11) {
    (void)numSegments; (void)length; (void)arg2; (void)arg3; (void)arg4;
    (void)arg5; (void)arg6; (void)arg7; (void)arg8; (void)arg9; (void)argA;
    (void)argB; (void)argC; (void)argD; (void)argE; (void)argF; (void)arg10;
    (void)arg11;
    ++g_cha_calls;
    return 0;
}

void load_commands_into_object(Entity *arg0, CmdWrapper cmds[], u8 count) {
    if (g_load_commands_calls < 64) {
        g_command_loads[g_load_commands_calls].object = arg0;
        g_command_loads[g_load_commands_calls].commands = cmds;
        g_command_loads[g_load_commands_calls].count = count;
    }
    ++g_load_commands_calls;
}

void load_data_section(u8 arg0) {
    (void)arg0;
    ++g_load_data_section_calls;
}

void func_80304170_715820(void) {}

void func_80304194_715844(void) {}

void func_80314788_725E38(void) {
    memset(D_803E4D40, 0, sizeof(D_803E4D40));
    D_803E8E54 = 0;
    ++g_zero_commands_calls;
}

void build_level_region_collision_masks(void) {
    ++g_region_mask_calls;
}

void initialize_water_wave_tables(void) {
    ++g_water_wave_table_calls;
}

void initialize_water_grid(FrameContext *arg0) {
    (void)arg0;
    ++g_water_grid_calls;
}

void func_8029B9B8_6AD068(Animal *animal, Entity *teleporter) {
    (void)animal; (void)teleporter;
}

void func_802FD8CC_70EF7C(void) {}
void reset_camera(void) {}
void reset_level_lighting(void) {}
void func_802FE4C4_70FB74(void) {}
void reset_trails(void) {}
void func_802C85EC_6D9C9C(void) {}
void func_8012A400(void) { ++g_func_8012A400_calls; }
void func_8012AC8C(void) { ++g_func_8012AC8C_calls; }
void run_entity_script(Entity *arg0) { (void)arg0; }

void func_8034401C_7556CC(void) {
    ++g_cam_consumer_calls;
}

void func_80344240_7558F0(void) {
    ++g_geo_consumer_calls;
    memcpy(g_geo_snapshot, D_80100000, sizeof(g_geo_snapshot));
    g_geo_snapshot_bytes = sizeof(g_geo_snapshot);
}
