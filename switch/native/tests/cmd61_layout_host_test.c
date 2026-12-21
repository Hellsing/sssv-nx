/*
 * ROM-free host regression for the CmdType61 operation-byte layout.
 *
 * The pinned mkst/sssv header declares CmdType61.unk7 as
 *   u8 unk0 : 4; u8 unk4 : 4;
 * and the command executor interprets unk7.unk0 as the first (high-nibble on
 * the original N64) operation and unk7.unk4 as the optional second operation.
 * On the little-endian native target the staging transform swaps the two
 * declaration lines so the first declared field is unk4 (low nibble) and the
 * second is unk0 (high nibble), preserving the serialized operation byte.
 *
 * This test includes the actual staged include/structs.h, links the production
 * switch/native/src/level_compat.c decoder, and compiles the real pinned
 * command executor case 0x3D, do_maths_op, get/set_game_state,
 * evaluate_entity_condition case 17, load_commands_into_object and the
 * run_entity_script loop body extracted by build_cmd61_layout_host_test.py.
 * No ROM bytes are embedded or committed.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ultratypes.h"

typedef struct { u64 words[2]; } Vtx, Hilite, Light;
typedef struct { u64 words[8]; } Mtx;
typedef u64 Gfx, Ambient;
typedef struct { u64 words[15]; } Lights7;
typedef struct { u64 words[5]; } uSprite;
typedef struct { u64 words[4]; } LookAt;

#include "structs.h"
#include "states.h"
#include "sssvnx_level.h"

#ifndef MAX_INT
#define MAX_INT 0x7FFFFFFF
#endif
#ifndef AVOID_UB
#define AVOID_UB 1
#endif

_Static_assert(sizeof(CmdType61) == 8, "CmdType61 must remain 8 bytes");
_Static_assert(offsetof(CmdType61, unk0) == 0, "CmdType61.unk0 offset");
_Static_assert(offsetof(CmdType61, unk2) == 2, "CmdType61.unk2 offset");
_Static_assert(offsetof(CmdType61, unk4) == 4, "CmdType61.unk4 offset");
_Static_assert(offsetof(CmdType61, unk6) == 6, "CmdType61.unk6 offset");
_Static_assert(offsetof(CmdType61, unk7) == 7, "CmdType61.unk7 offset");
_Static_assert(sizeof(Cmd) == 8, "Cmd union must remain 8 bytes");
_Static_assert(sizeof(CmdWrapper) == 10, "CmdWrapper must remain 10 bytes");

static s32 gLevelProgress;
static s32 D_803E4CA8[32];

/* Synthesized from exact pinned fragments; see consumer.inc. */
static void set_game_state(Entity *arg0, s16 arg1, s32 arg2) {
    switch (arg1) {
#include "set_tmp.inc"
#include "set_progress.inc"
#include "set_default.inc"
    }
}

static s32 get_game_state(Entity *arg0, s32 arg1) {
    s32 res;
    if (arg1 < 0x7F7F) {
        res = arg1;
    } else {
        switch (arg1) {
#include "get_tmp.inc"
#include "get_progress.inc"
#include "get_default.inc"
        }
    }
    return res;
}

#include "consumer.inc"

static u8 evaluate_entity_condition(Entity *arg0, Cmd *arg1) {
    u8 res = 0;
    switch (arg1->dummy.unk0 & ~0xC0) {
#include "cond17.inc"
    default:
        abort();
    }
    if (arg1->dummy.unk0 & 0x80) {
        res ^= 1;
    }
    return res;
}

static s32 execute_entity_command(Entity *arg0) {
    Commands *cmds = &arg0->commands;
    Entity *temp_s1 = arg0->unk248[0];
    s32 sp7C;
    (void)sp7C;
    switch (cmds->unk19C.payload.type) {
#include "exec_case0.inc"
#include "exec_case1.inc"
#include "exec_case9.inc"
#include "exec_case61.inc"
    default:
        abort();
    }
}

static int g_steps;

static void run_bounded(Entity *arg0) {
    s8 temp_v0;
    g_steps = 0;
    do {
        if (g_steps == 64) {
            return;
        }
        ++g_steps;
#include "script_loop_body.inc"
    } while (temp_v0 == 69);
}

static int decode_wire(const u8 *wire, size_t len, CmdWrapper *out, size_t n) {
    u32 count = 0;
    char reason[80];
    memset(reason, 0, sizeof(reason));
    if (sssv_native_decode_level_commands(wire, len, (u8 *)out, n * 10,
                                          &count, reason, sizeof(reason)) != 0) {
        fprintf(stderr, "decoder failed: %s\n", reason);
        return 0;
    }
    return count == n;
}

static int decode_one(u16 type, const u8 payload[8], CmdWrapper *out) {
    u8 wire[12];
    wire[0] = 0;
    wire[1] = 12;
    wire[2] = (u8)(type >> 8);
    wire[3] = (u8)(type & 0xFF);
    memcpy(wire + 4, payload, 8);
    return decode_wire(wire, sizeof(wire), out, 1);
}

static s32 sample_progress(u8 op, s16 unk0, s16 unk2, s16 unk4) {
    u8 payload[8];
    CmdWrapper cmd;
    Entity e;
    memset(&cmd, 0, sizeof(cmd));
    memset(&e, 0, sizeof(e));
    payload[0] = (u8)((u16)unk0 >> 8);
    payload[1] = (u8)((u16)unk0 & 0xFF);
    payload[2] = (u8)((u16)unk2 >> 8);
    payload[3] = (u8)((u16)unk2 & 0xFF);
    payload[4] = (u8)((u16)unk4 >> 8);
    payload[5] = (u8)((u16)unk4 & 0xFF);
    payload[6] = 36; /* ST_SET_LEVEL_PROGRESS destination index */
    payload[7] = op;
    if (!decode_one(61, payload, &cmd)) {
        return -9999;
    }
    gLevelProgress = 8;
    load_commands_into_object(&e, &cmd, 0);
    if (execute_entity_command(&e) != 69) {
        return -9998;
    }
    return gLevelProgress;
}

int main(void) {
    int checks = 0;
    int failures = 0;
    unsigned decode_wire_errors = 0;
    unsigned field_mismatches = 0;
    unsigned byte_mismatches = 0;

#define CHECK(cond, what)                  \
    do {                                   \
        ++checks;                          \
        if (!(cond)) {                     \
            ++failures;                    \
            if (failures <= 40) {          \
                printf("FAIL: %s\n", what);\
            }                              \
        }                                  \
    } while (0)

    printf("layout sizeof(CmdType61)=%zu unk7_offset=%zu\n",
           sizeof(CmdType61), offsetof(CmdType61, unk7));
    CHECK(sizeof(CmdType61) == 8, "CmdType61 size is 8");
    CHECK(offsetof(CmdType61, unk7) == 7, "CmdType61.unk7 is at offset 7");
    CHECK(sizeof(CmdWrapper) == 10, "CmdWrapper size is 10");

    /* Direct staged-header bitfield declaration-order proof. */
    {
        unsigned i;
        unsigned direct_bad = 0;
        for (i = 0; i < 256u; ++i) {
            CmdType61 c;
            memset(&c, 0, sizeof(c));
            c.unk7.unk0 = (u8)(i >> 4);
            c.unk7.unk4 = (u8)(i & 0x0Fu);
            if (((u8 *)&c)[7] != (u8)i || c.unk7.unk0 != (u8)(i >> 4) ||
                c.unk7.unk4 != (u8)(i & 0x0Fu)) {
                ++direct_bad;
            }
        }
        printf("direct_bitfield_mismatches=%u/256\n", direct_bad);
        CHECK(direct_bad == 0, "staged CmdType61 maps unk0 to high nibble");
    }

    /* Production decoder: all 256 operation bytes, serialized bytes preserved. */
    {
        unsigned i;
        for (i = 0; i < 256u; ++i) {
            const u8 payload[8] = {
                0x12, 0x34, 0x23, 0x45, 0x34, 0x56, 36, (u8)i
            };
            CmdWrapper rec;
            memset(&rec, 0, sizeof(rec));
            if (!decode_one(61, payload, &rec)) {
                ++decode_wire_errors;
                continue;
            }
            if (rec.type != 61 ||
                rec.cmd.type61.unk0 != 0x1234 ||
                rec.cmd.type61.unk2 != 0x2345 ||
                rec.cmd.type61.unk4 != 0x3456 ||
                rec.cmd.type61.unk6 != 36) {
                ++decode_wire_errors;
            }
            if (((u8 *)&rec)[9] != (u8)i) {
                ++byte_mismatches;
            }
            if (rec.cmd.type61.unk7.unk0 != (u8)(i >> 4) ||
                rec.cmd.type61.unk7.unk4 != (u8)(i & 0x0Fu)) {
                ++field_mismatches;
            }
        }
        printf("wire_errors=%u raw_byte_mismatches=%u field_mismatches=%u/256\n",
               decode_wire_errors, byte_mismatches, field_mismatches);
        CHECK(decode_wire_errors == 0, "all 256 CmdType61 wire records decode");
        CHECK(byte_mismatches == 0, "raw operation byte preserved");
        CHECK(field_mismatches == 0, "operation nibbles decoded correctly");
    }

    /* Actual command semantics extracted from overlay2_725D10.c. */
    {
        s32 op60 = sample_progress(0x60, (s16)0x7FA3, 0x0080, 0x0002);
        s32 op13 = sample_progress(0x13, 7, 5, 2);
        s32 op01 = sample_progress(0x01, 7, 5, 2);
        s32 op24 = sample_progress(0x24, 7, 5, 2);
        s32 op00 = sample_progress(0x00, 7, 5, 2);
        printf("op60=%d op13=%d op01=%d op24=%d op00=%d\n",
               op60, op13, op01, op24, op00);
        CHECK(op60 == 136, "0x60: progress 8 OR 128 = 136");
        CHECK(op13 == 24, "0x13: (7 + 5) * 2 = 24");
        CHECK(op01 == 7, "0x01: high op 0 copies 7 (not 12)");
        CHECK(op24 == 1, "0x24: (7 - 5) / 2 = 1");
        CHECK(op00 == 7, "0x00: high op 0 copies 7");
    }

    /* PR #169 AVOID_UB slot guards: both endpoints work, invalid reads are
       zero and invalid writes leave storage unchanged. */
    {
        Entity e;
        int i;
        int unchanged = 1;
        memset(&e, 0, sizeof(e));
        for (i = 0; i < 32; ++i) D_803E4CA8[i] = 0x11110000 + i;
        set_game_state(&e, (s16)0x7FBF, 0x12345678);
        set_game_state(&e, (s16)0x7FDE, 0x0BADF00D);
        CHECK(D_803E4CA8[0] == 0x12345678, "slot lower endpoint write");
        CHECK(D_803E4CA8[31] == 0x0BADF00D, "slot upper endpoint write");
        CHECK(get_game_state(&e, 0x7FBF) == 0x12345678, "slot lower endpoint read");
        CHECK(get_game_state(&e, 0x7FDE) == 0x0BADF00D, "slot upper endpoint read");
        set_game_state(&e, (s16)0x7FBE, 0x22222222);
        set_game_state(&e, (s16)0x7FDF, 0x33333333);
        for (i = 0; i < 32; ++i) {
            if (i != 0 && i != 31 && D_803E4CA8[i] != 0x11110000 + i) unchanged = 0;
        }
        CHECK(unchanged, "invalid slot writes leave storage unchanged");
        CHECK(D_803E4CA8[0] == 0x12345678 && D_803E4CA8[31] == 0x0BADF00D,
              "invalid slot writes do not alias endpoints");
        CHECK(get_game_state(&e, 0x7FBE) == 0, "invalid slot read below range is zero");
        CHECK(get_game_state(&e, 0x7FDF) == 0, "invalid slot read above range is zero");
        /* Valid non-slot dispatch is preserved. */
        gLevelProgress = 7;
        set_game_state(&e, ST_SET_LEVEL_PROGRESS, 42);
        CHECK(gLevelProgress == 42, "non-slot progress write dispatch preserved");
        CHECK(get_game_state(&e, ST_GET_LEVEL_PROGRESS) == 42,
              "non-slot progress read dispatch preserved");
    }

    /* The synthetic looping script from the independent CmdType61 probe. */
    {
        static const u8 script[42] = {
            0, 42,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 61, 0x7F, 0x7F, 0, 1, 0, 0, 0, 0x10,
            0, 1, 17, 0, 0x7F, 0x7F, 0, 3, 0, 0,
            0, 9, 0, 0, 0, 0, 0, 0, 0, 0
        };
        CmdWrapper list[4];
        Entity e;
        int stopped;
        memset(list, 0, sizeof(list));
        memset(&e, 0, sizeof(e));
        if (!decode_wire(script, sizeof(script), list, 4)) {
            printf("FAIL: loop script decode\n");
            ++failures;
            ++checks;
        }
        load_commands_into_object(&e, list, 0);
        run_bounded(&e);
        stopped = e.commands.unk1A8 == NULL ? 1 : 0;
        printf("loop steps=%d tmp=%d stopped=%d\n", g_steps, e.unk200[0], stopped);
        CHECK(stopped == 1, "loop script reaches stop_script");
        CHECK(g_steps == 8, "loop script terminates in 8 steps");
        CHECK(e.unk200[0] == 3, "loop increments animal tmp to 3");
    }

    if (failures == 0) {
        printf("RESULT: PASS checks=%d failures=0\n", checks);
        return 0;
    }
    printf("RESULT: FAIL checks=%d failures=%d\n", checks, failures);
    return 1;
}
