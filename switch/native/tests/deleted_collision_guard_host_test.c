/*
 * Host regression: deleted-entity collision-grid sentinel in the INTRO script.
 *
 * Compiles the real staged include/structs.h and production translation units:
 *   - switch/native/src/level_compat.c (production level command/can decoder),
 *   - staged or pinned overlay2_725D10.c (run_entity_script,
 *     execute_entity_command, evaluate_entity_condition, get/set_game_state),
 *   - staged or pinned overlay2_6D9330.c (func_802C83CC_6D9A7C deletion),
 *   - staged or pinned ssv/collist2.c (register/update/remove collision grid),
 *   - staged ssv/collision.c (or pinned for the RED control)
 *     (check_collision_against_animals_6C8C7C).
 *
 * The test decodes the actual locally extracted INTRO command section
 * (425 commands) and the actual INTRO animal section through the production
 * decoder. The animal section supplies fixture field checks; the script is
 * loaded from the Session-34 mid-script state (base 33 / relative count 9,
 * global commands 42, 43, 44) rather than replaying spawn setup from count 0.
 * It runs the real interpreter and deletion, then directly calls the real
 * collision-grid lookup on the deleted animal. The uninstrumented
 * post-return caller chain is established by source audit, not compiled here.
 *
 * Unrelated external game symbols not reached by this path are left unresolved
 * for the linker (--unresolved-symbols=ignore-all); the only test-provided
 * globals are the animal state/species containers and two lookup constants.
 * The path under test uses real interpreter, deletion, list and collision code.
 */

#include <ultra64.h>
#include "common.h"
#include "states.h"
#include "variables.us.h"

extern int printf(const char *format, ...);

extern const unsigned char sssvnx_test_intro_commands[];
extern const unsigned long sssvnx_test_intro_commands_len;
extern const unsigned char sssvnx_test_intro_can[];
extern const unsigned long sssvnx_test_intro_can_len;

extern int sssv_native_decode_level_commands(
    const unsigned char *src, unsigned long src_len, unsigned char *dst,
    unsigned long dst_capacity, unsigned int *out_count, char *reason,
    unsigned long reason_size);
extern int sssv_native_decode_level_can(
    unsigned char *data, unsigned long len, unsigned int *out_count,
    char *reason, unsigned long reason_size);

extern void set_game_state(Animal *arg0, s16 arg1, s32 arg2);
extern s32 get_game_state(Animal *arg0, s32 arg1);
extern void load_commands_into_object(Entity *arg0, CmdWrapper cmds[], u8 count);
extern void run_entity_script(Entity *arg0);
extern void func_802C83CC_6D9A7C(Animal *arg0);
extern void register_entity_collision(Entity *arg0);
extern void update_entity_collision_grid(Entity *arg0);
extern u8 check_collision_against_animals_6C8C7C(
    Animal *arg0, Animal *arg1, s32 x, s32 y, s32 z, u8 *arg5, u16 arg6);

/* Test containers / constants for unrelated game globals. */
struct050 gAnimalState;
s16 gCurrentAnimalIndex;
s16 gNumAnimalsInLevel;
u16 D_803B1BAC_7C325C[16] = {
    0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
    0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
};
s32 D_803A05B4_7B1C64 = 0x40000;

typedef struct {
    u16 id;
    s16 x;
    s16 z;
    s16 y;
    s16 rotation;
    s16 health;
    s16 unkC;
    s16 unkE;
} CanRecord; /* 16-byte wire record, host order after decode */

_Static_assert(sizeof(CmdType61) == 8, "CmdType61 size");
_Static_assert(sizeof(Cmd) == 8, "Cmd union size");
_Static_assert(sizeof(CmdWrapper) == 10, "CmdWrapper size");
_Static_assert(sizeof(CanRecord) == 16, "CanRecord size");

static int g_checks;
static int g_failures;

static void check(int condition, const char *what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        printf("FAIL: %s\n", what);
    }
}

static void zero_bytes(void *p, unsigned long n) {
    unsigned char *b = (unsigned char *)p;
    while (n--) {
        *b++ = 0;
    }
}

static void copy_bytes(void *dst, const void *src, unsigned long n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) {
        *d++ = *s++;
    }
}

int main(void) {
    static unsigned char command_wire[4252];
    static unsigned char can_wire[114];
    static CmdWrapper commands[425];
    static Animal dog;
    static struct035 dog_species;
    CanRecord can_records[8];
    char reason[96];
    unsigned int command_count = 0;
    unsigned int can_count = 0;
    unsigned int i;
    s32 slot_before;
    s32 slot_after;
    u8 hit = 0;
    u8 rc = 0xFF;
    s16 cell0;

    zero_bytes(reason, sizeof(reason));
    zero_bytes(command_wire, sizeof(command_wire));
    zero_bytes(can_wire, sizeof(can_wire));
    zero_bytes(commands, sizeof(commands));
    zero_bytes(can_records, sizeof(can_records));
    zero_bytes(&gAnimalState, sizeof(gAnimalState));
    zero_bytes(&dog, sizeof(dog));
    zero_bytes(&dog_species, sizeof(dog_species));

    printf("layout sizeof(CollisionNode)=%lu sizeof(CmdType61)=%lu "
           "sizeof(CmdWrapper)=%lu\n",
           (unsigned long)sizeof(CollisionNode),
           (unsigned long)sizeof(CmdType61),
           (unsigned long)sizeof(CmdWrapper));
    check(sizeof(CollisionNode) == 24,
          "LP64 CollisionNode is 24 bytes (3 pointers)");
    check(sizeof(CollisionNode) == 3u * sizeof(void *),
          "CollisionNode is three machine pointers");
    check(sssvnx_test_intro_commands_len == sizeof(command_wire),
          "INTRO command section length is 4252");
    check(sssvnx_test_intro_can_len == sizeof(can_wire),
          "INTRO can section length is 114");

    copy_bytes(command_wire, sssvnx_test_intro_commands, sizeof(command_wire));
    if (sssv_native_decode_level_commands(
            command_wire, sizeof(command_wire), (unsigned char *)commands,
            sizeof(commands), &command_count, reason, sizeof(reason)) != 0) {
        printf("FAIL: command decode: %s\n", reason);
        ++g_failures;
        ++g_checks;
        goto done;
    }
    printf("intro commands=%u first_types=0x%04x,0x%04x,0x%04x\n",
           command_count, commands[42].type, commands[43].type,
           commands[44].type);
    check(command_count == 425, "INTRO decoder returns 425 commands");
    check(commands[42].type == 0x0003, "global 42 is wait_until (0x03)");
    check((commands[42].cmd.dummy.unk0 & 0x3Fu) == 5,
          "wait_until uses condition subtype 5");
    check(commands[43].type == 0x003D,
          "global 43 is set_game_state_expr (0x3D)");
    check(commands[43].cmd.type61.unk0 == (s16)0x7FC8,
          "global 43 reads/writes state slot 0x7FC8");
    check(commands[43].cmd.type61.unk2 == 1,
          "global 43 operand is constant 1");
    check(commands[43].cmd.type61.unk6 == 0x49,
          "global 43 destination offset is 0x49");
    check(commands[43].cmd.type61.unk7.unk0 == 2,
          "global 43 high nibble is SUBTRACT (2)");
    check(commands[43].cmd.type61.unk7.unk4 == 0,
          "global 43 low nibble is empty");
    check(commands[44].type == 0x0013,
          "global 44 is delete_or_run_target (0x13)");

    copy_bytes(can_wire, sssvnx_test_intro_can, sizeof(can_wire));
    if (sssv_native_decode_level_can(
            can_wire, sizeof(can_wire), &can_count, reason,
            sizeof(reason)) != 0) {
        printf("FAIL: can decode: %s\n", reason);
        ++g_failures;
        ++g_checks;
        goto done;
    }
    check(can_count == 7, "INTRO can section has 7 animals");
    copy_bytes(&can_records[0], can_wire + 2, 8u * sizeof(s16));
    printf("can[0] id=%u x=%d z=%d y=%d health=%d unkC=%d\n",
           (unsigned)can_records[0].id, can_records[0].x,
           can_records[0].z, can_records[0].y, can_records[0].health,
           can_records[0].unkC);
    check(can_records[0].id == 31, "INTRO first can is DOG id 31");
    check(can_records[0].x == 2375 && can_records[0].z == 864 &&
              can_records[0].y == 2040,
          "INTRO DOG spawn coordinates match extracted data");
    check(can_records[0].health == 127, "INTRO DOG health is 127");

    dog_species.objectType = OB_TYPE_ANIMAL_OFFSET + 31u;
    dog_species.animalType = 31u; /* DOG */
    dog_species.objectCategory = 5;
    dog_species.behaviourFlags.unk1 = 1;
    dog.unk16C = &dog_species;
    dog.position.xPos.w = (s32)((s32)can_records[0].x << 16);
    dog.position.zPos.w = (s32)((s32)can_records[0].z << 16);
    dog.position.yPos.w = (s32)((s32)can_records[0].y << 16);
    dog.yRotation = 0;
    dog.unk4A = 0;
    dog.unk320 = NULL;
    dog.movementMode = MOVEMENT_MODE_NORMAL;
    dog.movementState = MOVEMENT_STATE_GROUND;
    dog.waypointMode = 0; /* WAYPOINT_MODE_NONE: wait_until condition is true */
    dog.unk3C8.unk2 = 0;
    gAnimalState.animals[0].animal = &dog;
    gAnimalState.animals[0].unk0 = &dog_species;
    gNumAnimalsInLevel = 1;
    gCurrentAnimalIndex = 0;

    register_entity_collision((Entity *)&dog);
    printf("grid cell0=%d cell1=%d cell2=%d cell3=%d\n",
           dog.collisionGridCells[0], dog.collisionGridCells[1],
           dog.collisionGridCells[2], dog.collisionGridCells[3]);
    check(dog.collisionGridCells[0] == 2 && dog.collisionGridCells[1] == 7,
          "real collision registration puts DOG in cells 2 and 7");
    check(dog.collisionGridCells[2] == 0x7FFF &&
              dog.collisionGridCells[3] == 0x7FFF,
          "remaining DOG grid cells are 0x7FFF");
    check(gCollisionGridHeads[2].next == &dog.collisionGridNodes[0] &&
              gCollisionGridHeads[7].next == &dog.collisionGridNodes[1],
          "real grid heads point at the live DOG nodes");

    /* Live control: a valid cell index walks the real grid without touching
       the sentinel path. The DOG node skips itself, so no collision callback
       or unrelated game service is invoked. */
    hit = 0;
    rc = check_collision_against_animals_6C8C7C(
        &dog, NULL, 0, 0, 0, &hit, 0);
    check(rc == 0 && hit == 0,
          "live DOG collision lookup returns no collision");

    /* Injected mid-script state matching the Session-34 snapshot: script base
       33, relative count 9 -> global 42, with waypointMode already 0 and the
       slot holding 100 (global 43 will decrement it). The real loader installs
       count 0; commands 33-41 are intentionally not replayed here. */
    set_game_state((Animal *)&dog, (s16)0x7FC8, 100);
    slot_before = get_game_state((Animal *)&dog, 0x7FC8);
    check(slot_before == 100, "state slot 0x7FC8 initializes to 100");
    load_commands_into_object((Entity *)&dog, &commands[33], 9);
    check(dog.commands.unk1A8 == &commands[33],
          "script pointer is global command base 33");
    check(dog.commands.unk19C.count == 9,
          "script starts at relative count 9 (global 42)");
    check(dog.commands.unk19C.payload.type == 0x0003,
          "first loaded payload is wait_until 0x03");
    check(dog.unk248[0] == (Entity *)&dog,
          "load_commands_into_object targets self");

    run_entity_script((Entity *)&dog);
    slot_after = get_game_state((Animal *)&dog, 0x7FC8);
    printf("after script count=%u payload.type=%u slot=%d movementMode=%u "
           "cells=%d,%d,%d,%d\n",
           (unsigned)dog.commands.unk19C.count,
           (unsigned)dog.commands.unk19C.payload.type, slot_after,
           (unsigned)dog.movementMode,
           dog.collisionGridCells[0], dog.collisionGridCells[1],
           dog.collisionGridCells[2], dog.collisionGridCells[3]);
    check(slot_after == 99,
          "global 43 SUBTRACT executed (slot 100 -> 99)");
    check(dog.commands.unk19C.count == 11,
          "script stops at relative count 11 after self delete");
    check(dog.commands.unk19C.payload.type == 0x0013,
          "final dispatched payload is 0x13 delete_or_run_target");
    check(dog.movementMode == MOVEMENT_MODE_DELETED,
          "opcode 0x13 sets MOVEMENT_MODE_DELETED");
    check(dog.collisionGridCells[0] == 0x7FFF &&
              dog.collisionGridCells[1] == 0x7FFF &&
              dog.collisionGridCells[2] == 0x7FFF &&
              dog.collisionGridCells[3] == 0x7FFF,
          "deletion removes all four collision cells (0x7FFF)");
    for (i = 0; i < 40u; ++i) {
        check(gCollisionGridHeads[i].next == NULL,
              "no collision-grid head retains the deleted DOG");
    }
    check(dog.collisionGridNodes[0].next == NULL &&
              dog.collisionGridNodes[0].prev == NULL &&
              dog.collisionGridNodes[0].animal == NULL &&
              dog.collisionGridNodes[1].next == NULL &&
              dog.collisionGridNodes[1].prev == NULL &&
              dog.collisionGridNodes[1].animal == NULL,
          "deleted DOG collision nodes are cleared");

    /* The source-audited post-script movement/collision consumer
       (func_802A935C_6BAA0C -> resolve_movement_and_collision ->
       func_8030E208_71F8B8) calls this real function with the deleted DOG.
       The host test calls it directly after the real script/deletion step.
       On US 1.0 code its cell0 is 0x7FFF and the function reads
       gCollisionGridHeads[0x7FFF] (out of bounds). */
    cell0 = dog.collisionGridCells[0];
    check(cell0 == 0x7FFF,
          "deleted DOG cell0 is the 0x7FFF sentinel before lookup");
    hit = 0;
    rc = check_collision_against_animals_6C8C7C(
        &dog, NULL, 0, 0, 0, &hit, 0);
    printf("deleted lookup rc=%u hit=%u\n", (unsigned)rc, (unsigned)hit);
    check(rc == 0 && hit == 0,
          "deleted-entity lookup returns 0 without out-of-bounds grid read");

done:
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
