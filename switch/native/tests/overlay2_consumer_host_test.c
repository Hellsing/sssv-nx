/*
 * Host consumer test for the generated Overlay-2 pose and particle data.
 *
 * The test compiles the production generator output together with the real
 * staged overlay2_6DCA10.c and pinned ssv/pose_interpolation.c. It proves that
 * the generated arrays drive the actual interpolation and particle creation
 * consumers across all 13 pose triples and the particle lookup tables.
 */

#include <ultra64.h>
#include "common.h"

#include "overlay2_generated_externs.h"

extern int printf(const char *format, ...);
extern float sqrtf(float value);

extern s16 gSineTable[1170];
extern LimbConfig D_80203FE0[34];
extern LimbConfig D_802040F0[34];
extern u16 D_803F2ECC;
extern struct084 D_803D6120;
extern s16 D_803A2D90_7B4440[1530];

s16 gSineTable[1170];
LimbConfig D_80203FE0[34];
LimbConfig D_802040F0[34];
u16 D_803F2ECC;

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

/* Deterministic host doubles for the three visibility helpers and angle table
 * lookup. The interpolation double stays inside the real weight table. */
s16 is_world_cell_loaded(s32 x, s32 z, s32 y) {
    (void)x; (void)z; (void)y;
    return 1; /* not VISIBILITY_VISIBLE (0), so particle creation proceeds */
}

s32 func_80310F58_722608(s16 x, s16 z) {
    (void)x; (void)z;
    return 0x40000000;
}

s16 classify_particle_visibility(s32 x, s32 z, s32 y, s8 size) {
    (void)x; (void)z; (void)y; (void)size;
    return 0;
}

u16 advance_random_seed(void) {
    return (u16)0x1234;
}

int guRandom(void) {
    return 0x1234;
}

s16 acos_deg_q8(s16 arg0) {
    s32 magnitude = arg0 < 0 ? -(s32)arg0 : (s32)arg0;
    return (s16)(magnitude % 181); /* spans 0..180, exercises clamp/index max */
}

static void fill_positions(LimbConfig positions[34]) {
    s32 i;
    for (i = 0; i < 34; ++i) {
        positions[i].unk0 = (s16)(i * 11 - 180);
        positions[i].unk2 = (s16)(90 - i * 7);
        positions[i].unk4 = (s16)(i * 5 + 30);
        positions[i].unk6 = 0;
    }
}

static void fill_previous(LimbConfig positions[34]) {
    s32 i;
    for (i = 0; i < 34; ++i) {
        positions[i].unk0 = (s16)(i * 3 - 50);
        positions[i].unk2 = (s16)(20 - i * 2);
        positions[i].unk4 = (s16)(i * 9 + 1);
        positions[i].unk6 = 0;
    }
}

static void ref_b494(u16 src, u16 dst, s16 yawIndex, s16 pitchIndex,
                     u16 boneLength, LimbConfig *out) {
    s16 tmp1 = (s16)((SINB(yawIndex) * boneLength) / 256);
    s16 tmp3 = (s16)((COSB(yawIndex) * boneLength) / 256);
    s16 tmp2 = (s16)((SINB(pitchIndex) * tmp1) / 256);
    tmp1 = (s16)((COSB(pitchIndex) * tmp1) / 256);
    out[dst].unk0 = (s16)(out[src].unk0 + tmp2);
    out[dst].unk2 = (s16)(out[src].unk2 + tmp1);
    out[dst].unk4 = (s16)(out[src].unk4 + tmp3);
}

static void ref_interp_bone(u16 src, u16 dst, s16 yawIndex, s16 pitchIndex,
                            u16 boneLength, u16 interpStep,
                            LimbConfig *out, const LimbConfig *previous) {
    s16 targetX;
    s16 targetZ;
    s16 targetY;
    s16 prevX;
    s16 prevZ;
    s16 prevY;
    s16 targetWeight;
    s16 previousWeight;
    u16 prevLength;
    u16 targetLength;
    s32 idx;
    s16 angleBetween;
    f32 tmp;

    targetZ = (s16)((SINB(yawIndex) * boneLength) / 256);
    targetY = (s16)((COSB(yawIndex) * boneLength) / 256);
    targetX = (s16)((SINB(pitchIndex) * targetZ) / 256);
    targetZ = (s16)((COSB(pitchIndex) * targetZ) / 256);

    prevX = (s16)(previous[dst].unk0 - previous[src].unk0);
    prevZ = (s16)(previous[dst].unk2 - previous[src].unk2);
    prevY = (s16)(previous[dst].unk4 - previous[src].unk4);

    tmp = SQ((f32)targetX) + SQ((f32)targetZ) + SQ((f32)targetY);
    targetLength = (s32)sqrtf(tmp);
    tmp = SQ((f32)prevX) + SQ((f32)prevZ) + SQ((f32)prevY);
    prevLength = (s32)sqrtf(tmp);

    idx = targetLength * prevLength;
    if (idx == 0) {
        idx = 1;
    }
    {
        s32 dot = (s32)targetX * prevX + (s32)targetZ * prevZ +
                  (s32)targetY * prevY;
        s32 scaled = (s32)((u32)dot * 256u); /* target -fwrapv semantics */
        angleBetween = acos_deg_q8((s16)(scaled / idx));
    }
    if (angleBetween == 180) {
        angleBetween = 179;
    }
    angleBetween = angleBetween >> 2;

    if (interpStep < 17) {
        idx = interpStep + (angleBetween * 17);
        targetWeight = D_803A2D90_7B4440[idx * 2 + 0];
        previousWeight = D_803A2D90_7B4440[idx * 2 + 1];
    } else {
        interpStep = (u16)(32 - interpStep);
        idx = interpStep + (angleBetween * 17);
        previousWeight = D_803A2D90_7B4440[idx * 2 + 0];
        targetWeight = D_803A2D90_7B4440[idx * 2 + 1];
    }

    out[dst].unk0 = (s16)(out[src].unk0 +
        (((targetWeight * targetX) + (previousWeight * prevX)) / 256));
    out[dst].unk2 = (s16)(out[src].unk2 +
        (((targetWeight * targetZ) + (previousWeight * prevZ)) / 256));
    out[dst].unk4 = (s16)(out[src].unk4 +
        (((targetWeight * targetY) + (previousWeight * prevY)) / 256));
    if ((out[dst].unk0 == out[src].unk0) &&
        (out[dst].unk2 == out[src].unk2) &&
        (out[dst].unk4 == out[src].unk4)) {
        out[dst].unk0++;
    }
}

static void ref_670(const u8 *arg0, const u8 *arg1, const s16 *arg2,
                    const s16 *arg3, u16 step, LimbConfig *out,
                    const LimbConfig *previous) {
    if (step < 31) {
        out[0].unk0 = (s16)(((out[0].unk0 * (32 - step)) +
                             (step * arg3[0])) >> 5);
        out[0].unk2 = (s16)(((out[0].unk2 * (32 - step)) +
                             (step * arg3[1])) >> 5);
        out[0].unk4 = (s16)(((out[0].unk4 * (32 - step)) +
                             (step * arg3[2])) >> 5);
        arg3 += 3;
        while (*arg0 != *arg1) {
            ref_interp_bone(*arg0++, *arg1++, arg3[0], arg3[1],
                            (u16)*arg2++, step, out, previous);
            arg3 += 2;
        }
    } else {
        out[0].unk0 = arg3[0];
        out[0].unk2 = arg3[1];
        out[0].unk4 = arg3[2];
        arg3 += 3;
        while (*arg0 != *arg1) {
            ref_b494(*arg0++, *arg1++, arg3[0], arg3[1], (u16)*arg2++, out);
            arg3 += 2;
        }
    }
}

static void ref_7c4(const u8 *arg0, const u8 *arg1, const s16 *arg2,
                    const s16 *arg3, u16 step, LimbConfig *out,
                    const LimbConfig *previous) {
    if (step < 31) {
        while (*arg0 != *arg1) {
            ref_interp_bone(*arg0++, *arg1++, arg3[0], arg3[1],
                            (u16)*arg2++, step, out, previous);
            arg3 += 2;
        }
    } else {
        while (*arg0 != *arg1) {
            ref_b494(*arg0++, *arg1++, arg3[0], arg3[1], (u16)*arg2++, out);
            arg3 += 2;
        }
    }
}

typedef struct {
    const char *name;
    const u8 *src;
    const u8 *dst;
    const s16 *lengths;
    const s16 *pose;
    s32 expected_pairs;
    s32 has_root;
} PoseCase;

static const PoseCase kPoseCases[] = {
    {"gorilla670", D_803B5330_7C69E0, D_803B5344_7C69F4,
     D_803B5358_7C6A08, D_803B5378_7C6A28, 16, 1},
    {"gorilla7C4", D_803B5498_7C6B48, D_803B54A0_7C6B50,
     D_803B54A8_7C6B58, D_803B54B4_7C6B64, 6, 0},
    {"rabbitA", D_803A5340_7B69F0, D_803A534C_7B69FC,
     D_803A5358_7B6A08, D_803A536C_7B6A1C, 9, 1},
    {"rabbitB", D_803A53C4_7B6A74, D_803A53CC_7B6A7C,
     D_803A53D4_7B6A84, D_803A53E0_7B6A90, 5, 1},
    {"kangarooA", D_803B4C30_7C62E0, D_803B4C40_7C62F0,
     D_803B4C50_7C6300, D_803B4C70_7C6320, 15, 1},
    {"kangarooB", D_803B4CF8_7C63A8, D_803B4D04_7C63B4,
     D_803B4D10_7C63C0, D_803B4D24_7C63D4, 10, 1},
    {"desertFox", D_803B4E78_7C6528, D_803B4E84_7C6534,
     D_803B4E90_7C6540, D_803B4EA4_7C6554, 9, 1},
    {"polarA", D_803B43A0_7C5A50, D_803B43B0_7C5A60,
     D_803B43C0_7C5A70, D_803B43D8_7C5A88, 12, 1},
    {"polarB", D_803B4448_7C5AF8, D_803B4458_7C5B08,
     D_803B4468_7C5B18, D_803B4480_7C5B30, 12, 1},
    {"vulture", D_803B4930_7C5FE0, D_803B4944_7C5FF4,
     D_803B4958_7C6008, D_803B497C_7C602C, 18, 1},
    {"walrus", D_803B5028_7C66D8, D_803B5034_7C66E4,
     D_803B5040_7C66F0, D_803B5054_7C6704, 9, 1},
    {"scorpion", D_803B51D4_7C6884, D_803B51EC_7C689C,
     D_803B5204_7C68B4, D_803B5234_7C68E4, 23, 1},
    {"evo", D_803B5F18_7C75C8, D_803B5F2C_7C75DC,
     D_803B5F40_7C75F0, D_803B5F64_7C7614, 17, 1},
};

static const u16 kSteps[] = {0, 1, 16, 17, 30, 31, 32};

static void test_pose_case(const PoseCase *pc) {
    LimbConfig initial[34];
    LimbConfig previous[34];
    LimbConfig expected[34];
    s32 pair;
    int si;

    fill_positions(initial);
    fill_previous(previous);

    /* Generated joint arrays must terminate exactly at the verified N. */
    for (pair = 0; pair < pc->expected_pairs; ++pair) {
        check(pc->src[pair] != pc->dst[pair], "pose source/destination pair unequal");
        check(pc->src[pair] < 34 && pc->dst[pair] < 34, "pose joint index < 34");
    }
    check(pc->src[pc->expected_pairs] == pc->dst[pc->expected_pairs],
          "pose terminator bytes equal");
    check(pc->src[pc->expected_pairs] == 0 && pc->dst[pc->expected_pairs] == 0,
          "pose terminator is zero/zero");

    for (si = 0; si < (int)(sizeof(kSteps) / sizeof(kSteps[0])); ++si) {
        u16 step = kSteps[si];
        s32 i;

        for (i = 0; i < 34; ++i) {
            D_80203FE0[i] = initial[i];
            D_802040F0[i] = previous[i];
            expected[i] = initial[i];
        }
        D_803F2ECC = step;
        if (pc->has_root) {
            func_802DB670_6ECD20((u8 *)pc->src, (u8 *)pc->dst,
                                 (s16 *)pc->lengths, (s16 *)pc->pose);
            ref_670(pc->src, pc->dst, pc->lengths, pc->pose, step,
                    expected, previous);
        } else {
            func_802DB7C4_6ECE74((u8 *)pc->src, (u8 *)pc->dst,
                                 (s16 *)pc->lengths, (s16 *)pc->pose);
            ref_7c4(pc->src, pc->dst, pc->lengths, pc->pose, step,
                    expected, previous);
        }
        for (i = 0; i < 34; ++i) {
            if ((D_80203FE0[i].unk0 != expected[i].unk0) ||
                (D_80203FE0[i].unk2 != expected[i].unk2) ||
                (D_80203FE0[i].unk4 != expected[i].unk4)) {
                check(0, pc->name);
                break;
            }
        }
        check(1, "pose joints match reference");
    }
}

static void clear_particles(void) {
    u8 *bytes = (u8 *)&D_803D6120;
    u32 i;
    for (i = 0; i < (u32)sizeof(D_803D6120); ++i) {
        bytes[i] = 0;
    }
}

static void test_particles(void) {
    s32 result;
    Particle *particle;

    /* Generated table values at known boundaries. */
    check(D_803A1BB0_7B3260[0].unk0 == 0.5f, "struct098[0] float 0.5");
    check(D_803A1BB0_7B3260[0].id == 110, "struct098[0] id 110");
    check(D_803A1BB0_7B3260[15].id == 3, "struct098[15] id 3");
    check(D_803A20B0_7B3760[0] == 0x6FFFU, "particle color table[0]");
    check(D_803A20C0_7B3770[25].unk4 == 38, "record 25 unk4 is 0x26");
    check(D_803A20C0_7B3770[124].unk0 == 0x0200U, "record 124 overlapped unk0");
    check(D_803A20C0_7B3770[124].unkE == 0xFE00U, "record 124 overlapped unkE");
    check(D_803A2C00_7B42B0[0][0] == 512, "vector view[0][0] is 512");
    check(D_803A2C00_7B42B0[0][1] == 0, "vector view[0][1] is 0");
    check(D_80151424 == 0, "D_80151424 initial zero");

    /* create_particle_effect, id 0x7B: the staged field access must yield 38. */
    clear_particles();
    result = create_particle_effect(10, 20, 30, 0x7B, 1, 2, 3, 4, 0, 0, 0);
    particle = &D_803D6120.particles[1];
    check(result == 1, "create_particle_effect 0x7B returns 1");
    check(D_803D6120.used == 1, "create_particle_effect used slot 1");
    check(particle->id == 0x19, "particle 0x7B remaps to id 0x19");
    check(particle->unk18 == 0x26, "particle unk18 uses record25 unk4");
    check(particle->size == 4, "particle explicit size");
    check(particle->unk2E == 16, "particle record25 default size");
    check(particle->primaryColor == GPACK_RGBA5551(176, 176, 176, 1),
          "particle 0x7B grey primary color");
    check(particle->envColor == GPACK_RGBA5551(120, 120, 120, 1),
          "particle 0x7B darker grey env color");
    check(particle->unk0 == (10 << 16), "particle x position fixed");
    check(particle->unk8 == (20 << 16), "particle z position fixed");
    check(particle->unk10 == (30 << 16), "particle y position fixed");

    /* create_particle_effect, id 0x7C (124): overlapped tail record fields. */
    clear_particles();
    result = create_particle_effect(5, 6, 7, 124, 1, 2, 3, 4, 0, 0, 0);
    particle = &D_803D6120.particles[1];
    check(result == 1, "create_particle_effect 0x7C returns 1");
    check(particle->id == 25, "particle 0x7C remaps to 25");
    check(particle->unk18 == 38, "particle 0x7C unk18 from remapped record");
    check(particle->size == 16, "particle 0x7C default size from remapped record");
    check(particle->unk2E == 16, "particle 0x7C unk2E from remapped record");

    /* create_particle_effect_2, id 1: direct table lookup path. */
    clear_particles();
    result = create_particle_effect_2(-4, 8, 12, 1, 0, 0, 0, 0);
    particle = &D_803D6120.particles[1];
    check(result == 1, "create_particle_effect_2 id 1 returns 1");
    check(particle->id == 1, "particle_2 id");
    check(particle->unk18 == 36, "particle_2 record1 unk4");
    check(particle->size == 40, "particle_2 record1 default size");
    check(particle->unk2E == 40, "particle_2 record1 unk2E");
    check(particle->primaryColor == 0xFE40U, "particle_2 record1 primary");
    check(particle->envColor == 0xF800U, "particle_2 record1 env");
    check(particle->unk0 == -262144, "particle_2 negative x fixed");
}

int main(void) {
    s32 i;
    s32 count = (s32)(sizeof(kPoseCases) / sizeof(kPoseCases[0]));

    for (i = 0; i < 1170; ++i) {
        gSineTable[i] = (s16)(((i * 7) % 511) - 255);
    }
    for (i = 0; i < count; ++i) {
        test_pose_case(&kPoseCases[i]);
    }
    test_particles();

    printf("RESULT %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
