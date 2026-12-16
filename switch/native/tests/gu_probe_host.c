/*
 * sssv-nx GU regression probe | C17 | host only
 *
 * Link the actual switch/native/src/gu_compat.c, using the project's staged
 * SDK 2.0I headers. No game assets, renderer or target device are required.
 * A nonzero exit is expected on 52a0add. Do not copy the GU implementation
 * into this test. The expected depths follow from the two clip planes.
 *
 * Bash, from switch/native, with STAGE pointing to the generated stage root,
 * PROBE pointing to this file and OUT pointing to a fresh scratch directory.
 *
 *   gcc -std=c17 -O1 -g -fsanitize=undefined,float-cast-overflow -fno-omit-frame-pointer \
 *     -I"$STAGE/include/2.0I" -I"$STAGE/include/2.0I/PR" -Icompat -Isrc \
 *     -include compat/PR/ultratypes.h -D__SWITCH__ -D_LANGUAGE_C -D_FINALROM \
 *     -DF3DEX_GBI -DSSSV -DVERSION_US -DNON_MATCHING -DAVOID_UB \
 *     -Wno-pointer-to-int-cast -Wno-builtin-declaration-mismatch \
 *     src/gu_compat.c "$PROBE" -lm -o "$OUT/gu_probe"
 *   "$OUT/gu_probe"
 *
 * For MSVC, use the staged producer's C flags, includes and host shim from
 * tests/build_lookat_pointer_host_test.py. Compile both sources as C17.
 * Check stderr separately. Recoverable UBSan errors may leave exit code 0.
 *
 * Oracles to check independently
 *   mkst/sssv 1ed404c  src.us/overlay1_6384F0.c and src.us/sssv/hilites.c
 *   MintCarasique/libultraship-nx 90af8e5  src/fast/interpreter.cpp
 *   MintCarasique/Shipwright-NX ac8b23a  soh/src/libultra/gu/
 *   n64decomp/libreultra 1aca5c1  src/gu/lookatref.c and src/gu/rotate.c
 *   The camera and the second lighting case are synthetic.
 */
#include <ultra64.h>
#include "sssvnx_abi_contract.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int checks;
static int failures;

static void expect(const char *test, double got, double want, double tol) {
    ++checks;
    if (!isfinite(got) || fabs(got - want) > tol) {
        ++failures;
        printf("FAIL %-28s actual=%.10g expected=%.10g tolerance=%.2g\n",
               test, got, want, tol);
    }
}

/* Decode the integer and fraction planes separately, without guMtxL2F.
 * Each native-order word stores the left member of a pair in its top half.
 * Converting the signed integer half numerically avoids signed shifts. */
static double component(const Mtx *packed, unsigned row, unsigned col) {
    uint32_t words[16];
    memcpy(words, packed, sizeof(words));
    const unsigned pair = row * 2u + col / 2u;
    const unsigned shift = (col % 2u) ? 0u : 16u;
    int whole = (int)((words[pair] >> shift) & 65535u);
    const unsigned fraction = (words[8 + pair] >> shift) & 65535u;
    if (whole >= 32768) whole -= 65536;
    return whole + fraction / 65536.0;
}

static void projection(void) {
    float base[4][4], half[4][4];
    Mtx packed;
    u16 norm = 0;
    const float aspect = 4.0f / 3.0f;
    const double cot = 1.0 / tan(33.0 * acos(-1.0) / 360.0);
    guPerspectiveF(base, &norm, 33, aspect, 100, 15000, 1);
    expect("perspNorm", norm, 8, 0);
    expect("horizontal scale", base[0][0], cot / aspect, 2e-6);
    expect("vertical scale", base[1][1], cot, 2e-6);
    expect("clip-W coefficient", base[2][3], -1, 0);
    expect("clip-Z constant", base[3][2], -3000000.0 / 14900.0, 3e-5);
    expect("clip-W constant", base[3][3], 0, 0);

    norm = 0;
    guPerspective(&packed, &norm, 33, aspect, 100, 15000, 1);
    expect("packed perspNorm", norm, 8, 0);
    for (int i = 0; i < 2; ++i) {
        const double z = i ? -15000.0 : -100.0;
        const double target = i ? 1.0 : -1.0;
        const double fw = z * base[2][3] + base[3][3];
        const double fz = z * base[2][2] + base[3][2];
        const double pw = z * component(&packed, 2, 3) + component(&packed, 3, 3);
        const double pz = z * component(&packed, 2, 2) + component(&packed, 3, 2);
        expect(i ? "float far W" : "float near W", fw, -z, 1e-5);
        expect(i ? "packed far W" : "packed near W", pw, -z, 1e-5);
        expect(i ? "float far depth" : "float near depth",
               fw ? fz / fw : NAN, target, 2e-6);
        expect(i ? "packed far depth" : "packed near depth",
               pw ? pz / pw : NAN, target, 2e-5);
    }
    norm = 0;
    guPerspectiveF(half, &norm, 33, aspect, 100, 15000, 0.5f);
    expect("norm at half scale", norm, 8, 0);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            char label[32];
            snprintf(label, sizeof(label), "half scale [%d][%d]", r, c);
            expect(label, half[r][c], 0.5 * base[r][c], 1e-6);
        }
    }
    guPerspectiveF(half, NULL, 33, aspect, 100, 15000, 0.5f);
    expect("null norm matrix", half[2][3], -0.5, 0);
    guPerspectiveF(half, &norm, 60, 1, 0.5f, 1.5f, 1);
    expect("norm sum equals two", norm, 65535, 0);
    guPerspectiveF(half, &norm, 60, 1, 1, 200000, 4);
    expect("minimum norm", norm, 1, 0);
}

static void lighting(void) {
    LookAt axes;
    Hilite offsets;
    Mtx view;
    float f[4][4];
    memset(&axes, 0x55, sizeof(axes));
    memset(&offsets, 0x55, sizeof(offsets));
    guLookAtHilite(&view, &axes, &offsets,
                   0, 0, 10, 0, 0, 0, 0, 1, 0,
                   -60, 0, 60, -60, 0, 60, 32, 32);
    expect("view Z translation", component(&view, 3, 2), -10, 0);
    for (int i = 0; i < 2; ++i) {
        const s8 *v = axes.l[i].l.dir;
        for (int d = 0; d < 3; ++d) {
            char label[32];
            snprintf(label, sizeof(label), "axis %d component %d", i, d);
            expect(label, v[d], i == d ? 127 : 0, 0);
        }
        expect(i ? "up norm squared" : "right norm squared",
               v[0]*v[0] + v[1]*v[1] + v[2]*v[2], 127*127, 0);
    }
    expect("light 1 x", offsets.h.x1, 103, 0);
    expect("light 1 y", offsets.h.y1, 128, 0);
    expect("light 2 x", offsets.h.x2, 103, 0);
    expect("light 2 y", offsets.h.y2, 128, 0);

    /* Rotate the camera, split the lights and use a non-square texture.
     * Light 1 is on the view axis. Light 2 is 45 degrees above it. */
    memset(&axes, 0x55, sizeof(axes));
    memset(&offsets, 0x55, sizeof(offsets));
    guLookAtHiliteF(f, &axes, &offsets,
                    10, 0, 0, 0, 0, 0, 0, 1, 0,
                    1, 0, 0, 1, 1, 0, 16, 8);
    expect("rotated right Z", axes.l[0].l.dir[2], -128, 0);
    expect("rotated up Y", axes.l[1].l.dir[1], 127, 0);
    expect("rotated light 1 x", offsets.h.x1, 64, 0);
    expect("rotated light 1 y", offsets.h.y1, 32, 0);
    expect("rotated light 2 x", offsets.h.x2, 64, 0);
    expect("rotated light 2 y", offsets.h.y2, 38, 0);
}

/* A positive quarter turn cyclically maps X to Y about +Z, Y to Z
 * about +X, and Z to X about +Y. Use the row-vector convention. */
static void orientation(void) {
    Mtx packed;
    float m[4][4];
    LookAt axes;
    for (unsigned i = 0; i < 3; ++i) {
        char label[32];
        const unsigned r = (i + 1) % 3, c = (i + 2) % 3;
        guRotateF(m, 90, i == 0, i == 1, i == 2);
        guRotate(&packed, 90, i == 0, i == 1, i == 2);
        snprintf(label, sizeof(label), "rotate +90 around %c", "XYZ"[i]);
        expect(label, m[r][c], 1, 2e-6);
        snprintf(label, sizeof(label), "packed +90 around %c", "XYZ"[i]);
        expect(label, component(&packed, r, c), 1, 2e-5);
    }
    memset(&axes, 0x55, sizeof(axes));
    guLookAtReflect(&packed, &axes, 0, 0, 10, 0, 0, 0, 0, 1, 0);
    expect("reflect right X", axes.l[0].l.dir[0], 127, 0);
    expect("reflect up Y", axes.l[1].l.dir[1], 127, 0);
}

int main(void) {
    if (sizeof(Mtx) != 64 || sizeof(Light) != 16 || sizeof(LookAt) != 32) {
        fprintf(stderr, "Unexpected host ABI. Check the staged includes.\n");
        return 2;
    }
    projection();
    lighting();
    printf("PROJECTION_AND_HILITE checks=%d failures=%d\n", checks, failures);
    orientation();
    printf("GU_PROBE checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
