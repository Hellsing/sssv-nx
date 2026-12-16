/*
 * Host regression for the CmdType77 camera/effect command wire contract.
 *
 * Original N64 IDO MIPS assembly (verified ROM):
 *   byte6 bits 7..3 = signed 5-bit unk6.unk0
 *   byte6 bit 2     = unk6.unk5
 *   byte6 bit 1     = unk6.unk6
 *   byte6 bit 0     = unk6.pad7
 *   byte7 bits 7..3 = unsigned 5-bit unk7.unk0
 *   byte7 bits 2..0 = unk7.unk5
 *
 * This test includes the actual staged include/structs.h, links the production
 * switch/native/src/level_compat.c decoder, and compiles the real staged
 * overlay2_725D10.c execute_entity_command. Only the two external camera
 * consumers are intercepted, and only to record the exact arguments passed by
 * the real command consumer. No ROM bytes are committed; the local INTRO
 * command section is supplied at build time by the builder script.
 */

#include <ultra64.h>
#include "common.h"
#include "states.h"
#include "variables.us.h"

extern int printf(const char *format, ...);

extern const unsigned char sssvnx_test_intro_commands[];
extern const unsigned long sssvnx_test_intro_commands_len;

extern int sssv_native_decode_level_commands(
    const unsigned char *src, unsigned long src_len, unsigned char *dst,
    unsigned long dst_capacity, unsigned int *out_count, char *reason,
    unsigned long reason_size);

extern s32 execute_entity_command(Entity *arg0);

/* Test containers for unrelated game globals reached by case 0x4D. */
struct050 gAnimalState;
s16 gCurrentAnimalIndex;
s16 gNumAnimalsInLevel;

_Static_assert(sizeof(CmdType77) == 8, "CmdType77 size");
_Static_assert(_Alignof(CmdType77) == 1, "CmdType77 alignment");
_Static_assert(__builtin_offsetof(CmdType77, unk0) == 0, "CmdType77.unk0");
_Static_assert(__builtin_offsetof(CmdType77, unk5) == 5, "CmdType77.unk5");
_Static_assert(__builtin_offsetof(CmdType77, unk6) == 6, "CmdType77.unk6");
_Static_assert(__builtin_offsetof(CmdType77, unk7) == 7, "CmdType77.unk7");
_Static_assert(sizeof(Cmd) == 8, "Cmd size");
_Static_assert(sizeof(CmdWrapper) == 10, "CmdWrapper size");
_Static_assert(__builtin_offsetof(CmdWrapper, cmd) == 2, "CmdWrapper.cmd offset");
_Static_assert(sizeof(CmdsWrapper) == 12, "CmdsWrapper size");
_Static_assert(__builtin_offsetof(CmdsWrapper, payload) == 2,
               "CmdsWrapper.payload offset");

typedef struct {
    int calls;
    unsigned char arg0;
    short arg1;
    short arg2;
    Entity *arg3;
    short arg4;
    short arg5;
    short arg6;
    unsigned char arg7;
    unsigned char arg8;
    unsigned char arg9;
    short argA;
    unsigned char argB;
    signed char argC;
    signed char argD;
    unsigned char argE;
} Ae0Call;

typedef struct {
    int calls;
    short arg0;
    signed char arg1;
    signed char arg2;
    signed char arg3;
    unsigned char arg4;
} C74Call;

static Ae0Call g_ae0;
static C74Call g_c74;

void func_80343AE0_755190(u8 arg0, s16 arg1, s16 arg2, Entity *arg3,
                          s16 arg4, s16 arg5, s16 arg6, u8 arg7, u8 arg8,
                          u8 arg9, s16 argA, u8 argB, s8 argC, s8 argD,
                          u8 argE) {
    ++g_ae0.calls;
    g_ae0.arg0 = arg0;
    g_ae0.arg1 = arg1;
    g_ae0.arg2 = arg2;
    g_ae0.arg3 = arg3;
    g_ae0.arg4 = arg4;
    g_ae0.arg5 = arg5;
    g_ae0.arg6 = arg6;
    g_ae0.arg7 = arg7;
    g_ae0.arg8 = arg8;
    g_ae0.arg9 = arg9;
    g_ae0.argA = argA;
    g_ae0.argB = argB;
    g_ae0.argC = argC;
    g_ae0.argD = argD;
    g_ae0.argE = argE;
}

void func_80343C74_755324(s16 arg0, s8 arg1, s8 arg2, s8 arg3, u8 arg4) {
    ++g_c74.calls;
    g_c74.arg0 = arg0;
    g_c74.arg1 = arg1;
    g_c74.arg2 = arg2;
    g_c74.arg3 = arg3;
    g_c74.arg4 = arg4;
}

static int g_checks;
static int g_failures;
static unsigned g_fail_prints;

static void check(int condition, const char *what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        if (g_fail_prints < 30) {
            ++g_fail_prints;
            printf("FAIL: %s\n", what);
        }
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

static int decode_one(u16 type, const u8 payload[8], CmdWrapper *out) {
    u8 wire[12];
    unsigned int count = 0;
    char reason[80];
    zero_bytes(reason, sizeof(reason));
    zero_bytes(wire, sizeof(wire));
    wire[0] = 0;
    wire[1] = 12;
    wire[2] = (u8)(type >> 8);
    wire[3] = (u8)(type & 0xFF);
    copy_bytes(wire + 4, payload, 8);
    if (sssv_native_decode_level_commands(
            wire, sizeof(wire), (unsigned char *)out, 10, &count,
            reason, sizeof(reason)) != 0) {
        return 0;
    }
    return count == 1 && out->type == type;
}

static Entity g_entity;
static Entity g_target;
static struct035 g_species;

static void reset_entity(void) {
    zero_bytes(&g_entity, sizeof(g_entity));
    zero_bytes(&g_target, sizeof(g_target));
    zero_bytes(&g_species, sizeof(g_species));
    g_species.objectType = 0x100u + 31u; /* >= OB_TYPE_ANIMAL_OFFSET */
    g_target.unk16C = &g_species;
    g_entity.unk248[0] = &g_target;
    zero_bytes(&gAnimalState, sizeof(gAnimalState));
    gCurrentAnimalIndex = 0;
}

static int expected_unk6_0(unsigned b6) {
    int v = (int)((b6 >> 3) & 0x1Fu);
    return (v >= 16) ? (v - 32) : v;
}

static int expected_unk7_0(unsigned b7) {
    return (int)((b7 >> 3) & 0x1Fu);
}

static int expected_offset_min(int u0) {
    return (u0 == 0xF) ? -3 : (u0 - 3);
}

static int expected_offset_max(int u0, int u7) {
    return (u0 == 0xF) ? 5 : (u7 - 3);
}

static void run_command(u16 type, const u8 payload[8], CmdWrapper *decoded_out) {
    CmdWrapper dec;
    zero_bytes(&dec, sizeof(dec));
    check(decode_one(type, payload, &dec), "wire record decodes");
    if (decoded_out != NULL) {
        *decoded_out = dec;
    }
    reset_entity();
    g_entity.commands.unk19C.payload = dec;
    g_entity.commands.unk19C.count = 0;
    zero_bytes(&g_ae0, sizeof(g_ae0));
    zero_bytes(&g_c74, sizeof(g_c74));
    s32 rc = execute_entity_command(&g_entity);
    check(rc == 69, "execute_entity_command returns 69");
}

static void check_payload_args_4e(const u8 payload[8]) {
    check(g_ae0.calls == 1 && g_c74.calls == 0, "0x4E calls AE0 once");
    check(g_ae0.arg0 == 4u, "0x4E arg0=4");
    check(g_ae0.arg1 == (s16)payload[0], "0x4E arg1=p0");
    check(g_ae0.arg2 == (s16)payload[1], "0x4E arg2=p1");
    check(g_ae0.arg3 == NULL, "0x4E arg3=NULL");
    check(g_ae0.arg4 == (s16)((int)payload[2] << 5), "0x4E arg4=p2<<5");
    check(g_ae0.arg5 == (s16)((int)payload[3] << 5), "0x4E arg5=p3<<5");
    check(g_ae0.arg6 == (s16)((int)payload[4] << 5), "0x4E arg6=p4<<5");
    check(g_ae0.arg7 == 0 && g_ae0.arg8 == 0 && g_ae0.arg9 == 0,
          "0x4E arg7..9=0");
    check(g_ae0.argA == (s16)payload[5], "0x4E argA=p5");
}

static void check_payload_args_4d(const u8 payload[8]) {
    check(g_ae0.calls == 1 && g_c74.calls == 0, "0x4D calls AE0 once");
    check(g_ae0.arg0 == 2u, "0x4D arg0=2 for animal objectType");
    check(g_ae0.arg1 == (s16)payload[0], "0x4D arg1=p0");
    check(g_ae0.arg2 == (s16)payload[1], "0x4D arg2=p1");
    check(g_ae0.arg3 == &g_target, "0x4D arg3=temp_s1");
    check(g_ae0.arg4 == 0 && g_ae0.arg5 == 0 && g_ae0.arg6 == 0,
          "0x4D arg4..6=0");
    check(g_ae0.arg7 == payload[2], "0x4D arg7=p2");
    check(g_ae0.arg8 == payload[3], "0x4D arg8=p3");
    check(g_ae0.arg9 == payload[4], "0x4D arg9=p4");
    check(g_ae0.argA == (s16)payload[5], "0x4D argA=p5");
}

static void check_contract_fields(u16 type, const u8 payload[8]) {
    unsigned b6 = payload[6];
    unsigned b7 = payload[7];
    int u0 = expected_unk6_0(b6);
    int u7 = expected_unk7_0(b7);
    int u5 = (int)((b6 >> 2) & 1u);
    int u6 = (int)((b6 >> 1) & 1u);
    int pad7 = (int)(b6 & 1u);
    int off_min = expected_offset_min(u0);
    int off_max = expected_offset_max(u0, u7);
    if (type == 0x4F) {
        check(g_c74.calls == 1 && g_ae0.calls == 0,
              "0x4F calls C74 once");
        check(g_c74.arg0 == (short)payload[5], "0x4F arg0=p5");
        check(g_c74.arg1 == (signed char)(!u5), "0x4F arg1=!unk6.unk5");
        check(g_c74.arg2 == (signed char)off_min, "0x4F arg2=offset_min");
        check(g_c74.arg3 == (signed char)off_max, "0x4F arg3=offset_max");
        check(g_c74.arg4 == (unsigned char)u6, "0x4F arg4=unk6.unk6");
        (void)pad7;
        return;
    }
    if (type == 0x4D) {
        check_payload_args_4d(payload);
    } else {
        check_payload_args_4e(payload);
    }
    check(g_ae0.argB == (unsigned char)(!u5), "AE0 argB=!unk6.unk5");
    check(g_ae0.argC == (signed char)off_min, "AE0 argC=offset_min");
    check(g_ae0.argD == (signed char)off_max, "AE0 argD=offset_max");
    check(g_ae0.argE == (unsigned char)u6, "AE0 argE=unk6.unk6");
    (void)pad7;
}

static void test_direct_struct(void) {
    unsigned mismatches_b6 = 0;
    unsigned mismatches_b7 = 0;
    unsigned raw_b6 = 0;
    unsigned raw_b7 = 0;
    unsigned i;
    for (i = 0; i < 256u; ++i) {
        CmdType77 c;
        unsigned char bytes[8];
        int u0 = expected_unk6_0(i);
        int u5 = (int)((i >> 2) & 1u);
        int u6 = (int)((i >> 1) & 1u);
        int pad7 = (int)(i & 1u);
        zero_bytes(&c, sizeof(c));
        zero_bytes(bytes, sizeof(bytes));
        bytes[6] = (unsigned char)i;
        bytes[7] = (unsigned char)i;
        copy_bytes(&c, bytes, sizeof(c));
        if ((int)c.unk6.unk0 != u0 || (int)c.unk6.unk5 != u5 ||
            (int)c.unk6.unk6 != u6 || (int)c.unk6.pad7 != pad7) {
            ++mismatches_b6;
        }
        if ((int)c.unk7.unk0 != (int)((i >> 3) & 0x1Fu) ||
            (int)c.unk7.unk5 != (int)(i & 7u)) {
            ++mismatches_b7;
        }
        zero_bytes(&c, sizeof(c));
        c.unk6.unk0 = (s8)u0;
        c.unk6.unk5 = (u8)u5;
        c.unk6.unk6 = (u8)u6;
        c.unk6.pad7 = (u8)pad7;
        copy_bytes(bytes, &c, sizeof(c));
        if (bytes[6] != (unsigned char)i || bytes[5] != 0) {
            ++raw_b6;
        }
        zero_bytes(&c, sizeof(c));
        c.unk7.unk0 = (u8)((i >> 3) & 0x1Fu);
        c.unk7.unk5 = (u8)(i & 7u);
        copy_bytes(bytes, &c, sizeof(c));
        if (bytes[7] != (unsigned char)i) {
            ++raw_b7;
        }
    }
    printf("direct_cmd77_b6_mismatches=%u/256 b7_mismatches=%u/256 "
           "raw_b6_mismatches=%u/256 raw_b7_mismatches=%u/256\n",
           mismatches_b6, mismatches_b7, raw_b6, raw_b7);
    check(mismatches_b6 == 0, "direct CmdType77 byte6 contract");
    check(mismatches_b7 == 0, "direct CmdType77 byte7 contract");
    check(raw_b6 == 0, "direct CmdType77 byte6 raw packing");
    check(raw_b7 == 0, "direct CmdType77 byte7 raw packing");
}

static void test_decoder_and_consumer(void) {
    static const u16 types[3] = {0x4D, 0x4E, 0x4F};
    static const u8 base_payload[8] = {
        0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0x00, 0x00
    };
    unsigned ti;
    unsigned i;
    unsigned special_true = 0;
    unsigned special_false16 = 0;
    for (ti = 0; ti < 3u; ++ti) {
        u16 type = types[ti];
        for (i = 0; i < 256u; ++i) {
            u8 payload[8];
            CmdWrapper dec;
            int u0 = expected_unk6_0(i);
            copy_bytes(payload, base_payload, 8);
            payload[6] = (u8)i;
            payload[7] = 0x00;
            zero_bytes(&dec, sizeof(dec));
            check(decode_one(type, payload, &dec),
                  "decoder preserves 0x4D/4E/4F wire bytes");
            if (dec.cmd.type77.unk6.unk0 == 0x0F) {
                if (u0 == 0x0F) {
                    ++special_true;
                } else {
                    ++special_false16;
                }
            }
            run_command(type, payload, NULL);
            check_contract_fields(type, payload);
            if (ti == 1 && u0 == 0xF) {
                check(g_ae0.argC == -3 && g_ae0.argD == 5,
                      "byte6 special 0xF selects -3/+5");
            }
        }
        for (i = 0; i < 256u; ++i) {
            u8 payload[8];
            copy_bytes(payload, base_payload, 8);
            payload[6] = 0x20; /* signed 5-bit value 4, not special */
            payload[7] = (u8)i;
            run_command(type, payload, NULL);
            check_contract_fields(type, payload);
        }
    }
    printf("special_true_count=%u special_false_low5_0f=%u\n",
           special_true, special_false16);
    check(special_true == 3u * 8u,
          "exactly b6 0x78..0x7F trigger special 0xF");
    check(special_false16 == 3u * 8u,
          "b6 0x0F/2F/4F/6F/8F/AF/CF/EF are not special on BE contract");
}

static void test_intro_commands(void) {
    static const unsigned targets[7] = {
        235u, 300u, 324u, 387u, 390u, 393u, 397u
    };
    static const u8 target_b6[7] = {
        0x08, 0x10, 0x10, 0x00, 0x00, 0x00, 0x40
    };
    static const u8 target_b7[7] = {
        0x08, 0x10, 0x10, 0x00, 0x00, 0x00, 0x40
    };
    static unsigned char command_wire[4252];
    static unsigned char decoded[425 * 10];
    unsigned int count = 0;
    char reason[96];
    unsigned i;
    unsigned found = 0;
    unsigned t;
    zero_bytes(reason, sizeof(reason));
    zero_bytes(decoded, sizeof(decoded));
    check(sssvnx_test_intro_commands_len == sizeof(command_wire),
          "INTRO command section is 4252 bytes");
    copy_bytes(command_wire, sssvnx_test_intro_commands,
               sizeof(command_wire));
    if (sssv_native_decode_level_commands(
            command_wire, sizeof(command_wire), decoded, sizeof(decoded),
            &count, reason, sizeof(reason)) != 0) {
        check(0, "INTRO production decoder call");
        return;
    }
    check(count == 425u, "INTRO production decoder returns 425 commands");
    for (i = 0; i < 425u; ++i) {
        u16 type = (u16)(decoded[i * 10u] | (decoded[i * 10u + 1u] << 8));
        if (type == 0x004E) {
            ++found;
        }
    }
    check(found == 7u, "INTRO contains exactly seven 0x4E commands");
    for (t = 0; t < 7u; ++t) {
        unsigned idx = targets[t];
        unsigned char *rec = decoded + idx * 10u;
        u16 type = (u16)(rec[0] | (rec[1] << 8));
        const u8 *payload = rec + 2;
        char label[64];
        check(idx < count, "target command index in range");
        check(type == 0x004E, "target command is type 0x4E");
        check(payload[6] == target_b6[t] && payload[7] == target_b7[t],
              "target byte6/byte7 match ROM-derived payload");
        run_command(0x4E, payload, NULL);
        check_contract_fields(0x4E, payload);
        if (payload[6] != 0x00) {
            /* Capture one failing comparison text for evidence. */
            if (g_ae0.argC != (signed char)expected_offset_min(
                    expected_unk6_0(payload[6]))) {
                label[0] = 0;
                (void)label;
            }
        }
    }
    printf("intro_4e_count=%u indices=235,300,324,387,390,393,397\n",
           found);
}

int main(void) {
    zero_bytes(&gAnimalState, sizeof(gAnimalState));
    reset_entity();
    test_direct_struct();
    test_decoder_and_consumer();
    test_intro_commands();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
