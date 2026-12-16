/*
 * Additional Session-31 GU host checks beyond the supplied 62-check probe:
 *   - overlay-2 live perspective parameters and all-16 scale/null norm
 *   - raw signed s15.16 packing words via independent unsigned decode
 *   - guLookAtHiliteF near-opposite fallback, normalised finite lights and an
 *     independent double-precision reference projection for both lights
 *   - guLookAtReflectF both axes on two cameras
 *   - guRotateF all axes / orthonormality / zero axis and guRotateRPYF guard
 */

#include <ultra64.h>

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
        printf("FAIL %-36s actual=%.10g expected=%.10g tolerance=%.2g\n",
               test, got, want, tol);
    }
}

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

static void check_perspective(void) {
    float base[4][4], half[4][4], live[4][4];
    Mtx packed;
    u16 norm = 0;
    const float aspect = 4.0f / 3.0f;
    const double cot = 1.0 / tan(33.0 * acos(-1.0) / 360.0);
    guPerspectiveF(base, &norm, 33, aspect, 100, 15000, 1);
    expect("persp base norm", norm, 8, 0);
    expect("persp base horizontal", base[0][0], cot / aspect, 2e-6);
    expect("persp base vertical", base[1][1], cot, 2e-6);
    expect("persp base m23", base[2][3], -1, 0);
    expect("persp base m32", base[3][2], 2.0 * 100 * 15000 / (100.0 - 15000.0), 3e-5);
    expect("persp base m33", base[3][3], 0, 0);
    norm = 0;
    guPerspective(&packed, &norm, 33, aspect, 100, 15000, 1);
    expect("packed norm", norm, 8, 0);
    for (int i = 0; i < 2; ++i) {
        const double z = i ? -15000.0 : -100.0;
        const double target = i ? 1.0 : -1.0;
        const double fw = z * base[2][3] + base[3][3];
        const double fz = z * base[2][2] + base[3][2];
        const double pw = z * component(&packed, 2, 3) + component(&packed, 3, 3);
        const double pz = z * component(&packed, 2, 2) + component(&packed, 3, 2);
        expect(i ? "persp far depth" : "persp near depth",
               fw ? fz / fw : NAN, target, 2e-6);
        expect(i ? "packed far depth" : "packed near depth",
               pw ? pz / pw : NAN, target, 2e-5);
    }
    norm = 0;
    guPerspectiveF(half, &norm, 33, aspect, 100, 15000, 0.5f);
    expect("persp half norm", norm, 8, 0);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            char label[40];
            snprintf(label, sizeof(label), "persp half [%d][%d]", r, c);
            expect(label, half[r][c], 0.5 * base[r][c], 1e-6);
        }
    }
    guPerspectiveF(half, NULL, 33, aspect, 100, 15000, 0.5f);
    expect("persp null norm m23", half[2][3], -0.5, 0);
    expect("persp null norm m32",
           half[3][2], 0.5 * (2.0 * 100 * 15000 / (100.0 - 15000.0)), 1e-5);
    guPerspectiveF(half, &norm, 60, 1, 0.5f, 1.5f, 1);
    expect("persp norm sum two", norm, 65535, 0);
    guPerspectiveF(half, &norm, 60, 1, 1, 200000, 4);
    expect("persp min norm", norm, 1, 0);

    /* Live overlay-2 level 36 parameters: fovY must come from the .dat. */
    norm = 0;
    guPerspective(&packed, &norm, 75, 1.0f, 5, 7000, 1);
    expect("overlay2 intro fov norm", norm, floor(131072.0 / 7005.0), 0);
    expect("overlay2 intro near depth",
           (-5.0 * component(&packed, 2, 2) + component(&packed, 3, 2)) /
               (-5.0 * component(&packed, 2, 3) + component(&packed, 3, 3)),
           -1, 2e-5);
    expect("overlay2 intro far depth",
           (-7000.0 * component(&packed, 2, 2) + component(&packed, 3, 2)) /
               (-7000.0 * component(&packed, 2, 3) + component(&packed, 3, 3)),
           1, 2e-5);
    guPerspectiveF(live, &norm, 45, 0.92f, 2, 6000, 1);
    expect("overlay2 pause norm", norm, floor(131072.0 / 6002.0), 0);
    expect("overlay2 pause m23", live[2][3], -1, 0);
}

static void check_mtx_packing(void) {
    float mf[4][4] = {
        { -1.0f, 0.5f, -0.25f, 0.125f },
        { -123.456f, 123.456f, -0.000015258789f, 0.000015258789f },
        { 0.0f, -0.0f, 32767.0f, -32768.0f },
        { 1.0f, -1.0f, 0.333333343f, -0.666666687f },
    };
    Mtx m;
    uint32_t words[16];
    memset(&m, 0xA5, sizeof(m));
    guMtxF2L(mf, &m);
    memcpy(words, &m, sizeof(words));
    /* Pair (-1.0, 0.5) keeps sign-extended whole bits and positive fraction. */
    expect("raw int word -1,0.5", (double)words[0], 0xFFFF0000u, 0);
    expect("raw frac word -1,0.5", (double)words[8], 0x00008000u, 0);
    /* Pair (-0.25, 0.125): 0.75 -> 0xC000, 0.875 -> 0xE000. */
    expect("raw int word -0.25", (double)words[1], 0xFFFF0000u, 0);
    expect("raw frac word -0.25", (double)words[9], 0xC0002000u, 0);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            char label[40];
            const double expected = (double)(int)(mf[r][c] * 65536.0f) / 65536.0;
            snprintf(label, sizeof(label), "packed decode [%d][%d]", r, c);
            expect(label, component(&m, r, c), expected, 2.0 / 65536.0);
        }
    }
}

static void check_hilite_and_reflect(void) {
    LookAt axes;
    Hilite offsets;
    Mtx view;
    float mf[4][4], lookmf[4][4];
    const float kEye[3] = { 0, 0, 10 };
    const float kAt[3] = { 0, 0, 0 };
    const float kUp[3] = { 0, 1, 0 };
    memset(&axes, 0x55, sizeof(axes));
    memset(&offsets, 0x55, sizeof(offsets));
    guLookAtHilite(&view, &axes, &offsets,
                   kEye[0], kEye[1], kEye[2], kAt[0], kAt[1], kAt[2],
                   kUp[0], kUp[1], kUp[2],
                   -60, 0, 60, -60, 0, 60, 32, 32);
    expect("hilite axis0 x", axes.l[0].l.dir[0], 127, 0);
    expect("hilite axis0 y", axes.l[0].l.dir[1], 0, 0);
    expect("hilite axis0 z", axes.l[0].l.dir[2], 0, 0);
    expect("hilite axis1 x", axes.l[1].l.dir[0], 0, 0);
    expect("hilite axis1 y", axes.l[1].l.dir[1], 127, 0);
    expect("hilite axis1 z", axes.l[1].l.dir[2], 0, 0);
    expect("hilite x1", offsets.h.x1, 103, 0);
    expect("hilite y1", offsets.h.y1, 128, 0);
    expect("hilite x2", offsets.h.x2, 103, 0);
    expect("hilite y2", offsets.h.y2, 128, 0);
    expect("hilite col0 g1", axes.l[0].l.col[1], 0, 0);
    expect("hilite col1 g1", axes.l[1].l.col[1], 0x80, 0);
    expect("hilite colc1 g1", axes.l[1].l.colc[1], 0x80, 0);
    guLookAtF(lookmf, kEye[0], kEye[1], kEye[2], kAt[0], kAt[1], kAt[2],
              kUp[0], kUp[1], kUp[2]);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            expect("hilite view equals guLookAtF",
                   component(&view, (unsigned)r, (unsigned)c),
                   lookmf[r][c], 2e-5);
        }
    }

    /* Rotated camera, unequal non-unit lights with independent reference. */
    const float eye2[3] = { 3.0f, 4.0f, 5.0f };
    const float at2[3] = { 0.0f, 1.0f, -2.0f };
    const float up2[3] = { 0.0f, 1.0f, 0.0f };
    const float l1[3] = { 3.0f, 4.0f, 0.0f };
    const float l2[3] = { -1.0f, 2.0f, 2.0f };
    memset(&axes, 0x55, sizeof(axes));
    memset(&offsets, 0x55, sizeof(offsets));
    guLookAtHiliteF(mf, &axes, &offsets,
                    eye2[0], eye2[1], eye2[2], at2[0], at2[1], at2[2],
                    up2[0], up2[1], up2[2],
                    l1[0], l1[1], l1[2], l2[0], l2[1], l2[2], 64, 32);
    double look[3] = { at2[0] - eye2[0], at2[1] - eye2[1], at2[2] - eye2[2] };
    double look_len = sqrt(look[0]*look[0] + look[1]*look[1] + look[2]*look[2]);
    for (int i = 0; i < 3; ++i) look[i] *= -1.0 / look_len;
    double right[3] = {
        up2[1]*look[2] - up2[2]*look[1],
        up2[2]*look[0] - up2[0]*look[2],
        up2[0]*look[1] - up2[1]*look[0],
    };
    double rlen = sqrt(right[0]*right[0] + right[1]*right[1] + right[2]*right[2]);
    for (int i = 0; i < 3; ++i) right[i] /= rlen;
    double upv[3] = {
        look[1]*right[2] - look[2]*right[1],
        look[2]*right[0] - look[0]*right[2],
        look[0]*right[1] - look[1]*right[0],
    };
    double ulen = sqrt(upv[0]*upv[0] + upv[1]*upv[1] + upv[2]*upv[2]);
    for (int i = 0; i < 3; ++i) upv[i] /= ulen;
    double exp_x[2], exp_y[2];
    const float *lights[2] = { l1, l2 };
    const int dims[2] = { 64, 32 };
    for (int li = 0; li < 2; ++li) {
        double l[3] = { lights[li][0], lights[li][1], lights[li][2] };
        double ll = sqrt(l[0]*l[0] + l[1]*l[1] + l[2]*l[2]);
        for (int i = 0; i < 3; ++i) l[i] /= ll;
        double h[3] = { l[0] + look[0], l[1] + look[1], l[2] + look[2] };
        double hl = sqrt(h[0]*h[0] + h[1]*h[1] + h[2]*h[2]);
        if (hl > 0.1) {
            for (int i = 0; i < 3; ++i) h[i] /= hl;
            double dr = h[0]*right[0] + h[1]*right[1] + h[2]*right[2];
            double du = h[0]*upv[0] + h[1]*upv[1] + h[2]*upv[2];
            exp_x[li] = dims[0] * 4 + dr * dims[0] * 2;
            exp_y[li] = dims[1] * 4 + du * dims[1] * 2;
        } else {
            exp_x[li] = dims[0] * 2;
            exp_y[li] = dims[1] * 2;
        }
    }
    expect("rotated ref x1", offsets.h.x1, exp_x[0], 1);
    expect("rotated ref y1", offsets.h.y1, exp_y[0], 1);
    expect("rotated ref x2", offsets.h.x2, exp_x[1], 1);
    expect("rotated ref y2", offsets.h.y2, exp_y[1], 1);
    expect("rotated dir right x", axes.l[0].l.dir[0], (int)(right[0] * 128.0), 1);
    expect("rotated dir right y", axes.l[0].l.dir[1], (int)(right[1] * 128.0), 1);
    expect("rotated dir right z", axes.l[0].l.dir[2], (int)(right[2] * 128.0), 1);
    expect("rotated dir up x", axes.l[1].l.dir[0], (int)(upv[0] * 128.0), 1);
    expect("rotated dir up y", axes.l[1].l.dir[1], (int)(upv[1] * 128.0), 1);
    expect("rotated dir up z", axes.l[1].l.dir[2], (int)(upv[2] * 128.0), 1);

    /* Near-opposite second light must take the width*2/height*2 fallback. */
    memset(&axes, 0x55, sizeof(axes));
    memset(&offsets, 0x55, sizeof(offsets));
    guLookAtHiliteF(mf, &axes, &offsets,
                    0, 0, 10, 0, 0, 0, 0, 1, 0,
                    0, 0, 1, 0.04f, 0, -0.9992f, 16, 8);
    expect("near-opposite fallback x2", offsets.h.x2, 32, 0);
    expect("near-opposite fallback y2", offsets.h.y2, 16, 0);
    expect("near-on-axis x1", offsets.h.x1, 64, 1);
    expect("near-on-axis y1", offsets.h.y1, 32, 1);

    memset(&axes, 0x55, sizeof(axes));
    guLookAtReflectF(mf, &axes, 0, 0, 10, 0, 0, 0, 0, 1, 0);
    expect("reflect axis0 x", axes.l[0].l.dir[0], 127, 0);
    expect("reflect axis0 y", axes.l[0].l.dir[1], 0, 0);
    expect("reflect axis0 z", axes.l[0].l.dir[2], 0, 0);
    expect("reflect axis1 x", axes.l[1].l.dir[0], 0, 0);
    expect("reflect axis1 y", axes.l[1].l.dir[1], 127, 0);
    expect("reflect axis1 z", axes.l[1].l.dir[2], 0, 0);
    expect("reflect col1 g1", axes.l[1].l.col[1], 0x80, 0);
    memset(&axes, 0x55, sizeof(axes));
    guLookAtReflectF(mf, &axes, 10, 0, 0, 0, 0, 0, 0, 1, 0);
    expect("reflect rotated right z", axes.l[0].l.dir[2], -128, 0);
    expect("reflect rotated up y", axes.l[1].l.dir[1], 127, 0);
}

static double det3(const float m[4][4]) {
    return m[0][0] * (m[1][1]*m[2][2] - m[1][2]*m[2][1]) -
           m[0][1] * (m[1][0]*m[2][2] - m[1][2]*m[2][0]) +
           m[0][2] * (m[1][0]*m[2][1] - m[1][1]*m[2][0]);
}

static void check_rotation(void) {
    float m[4][4], inv[4][4], rpy[4][4];
    Mtx packed;
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned r = (i + 1) % 3, c = (i + 2) % 3;
        guRotateF(m, 90, i == 0, i == 1, i == 2);
        guRotate(&packed, 90, i == 0, i == 1, i == 2);
        char label[48];
        snprintf(label, sizeof(label), "rotate +90 around %c", "XYZ"[i]);
        expect(label, m[r][c], 1, 2e-6);
        snprintf(label, sizeof(label), "packed +90 around %c", "XYZ"[i]);
        expect(label, component(&packed, r, c), 1, 2e-5);
        expect("rotate determinant", det3(m), 1, 2e-5);
        guRotateF(inv, -90, i == 0, i == 1, i == 2);
        for (int rr = 0; rr < 3; ++rr) {
            for (int cc = 0; cc < 3; ++cc) {
                expect("rotate inverse transpose", inv[rr][cc], m[cc][rr], 2e-6);
            }
        }
    }
    guRotateF(m, 90, 0, 0, 0);
    expect("rotate zero axis identity", m[0][0], 1, 0);
    expect("rotate zero axis identity m12", m[1][2], 0, 0);
    guRotateF(m, 37, 1, 2, -3);
    expect("rotate arbitrary det", det3(m), 1, 1e-5);
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            double dot = 0;
            for (int k = 0; k < 3; ++k) dot += m[r][k] * m[c][k];
            expect("rotate orthonormal rows", dot, r == c ? 1 : 0, 1e-5);
        }
    }

    /* guRotateRPYF regression guard: must remain rotate(x)*rotate(y)*rotate(z). */
    float rr[4][4], pp[4][4], hh[4][4], tmp[4][4];
    guRotateF(rr, 37, 1, 0, 0);
    guRotateF(pp, -22, 0, 1, 0);
    guRotateF(hh, 91, 0, 0, 1);
    guMtxCatF(rr, pp, tmp);
    guMtxCatF(tmp, hh, inv);
    guRotateRPYF(rpy, 37, -22, 91);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            expect("rpy matches rotate composition", rpy[r][c], inv[r][c], 1e-6);
        }
    }
    guRotateRPYF(rpy, 0, 0, 0);
    expect("rpy zero identity", rpy[0][0], 1, 0);
    expect("rpy zero identity offdiag", rpy[0][1], 0, 0);
    guRotateRPYF(rpy, 90, 0, 0);
    expect("rpy roll +90 maps Y to Z", rpy[1][2], 1, 2e-6);
    guRotateRPYF(rpy, 0, 90, 0);
    expect("rpy pitch +90 maps Z to X", rpy[2][0], 1, 2e-6);
    guRotateRPYF(rpy, 0, 0, 90);
    expect("rpy heading +90 maps X to Y", rpy[0][1], 1, 2e-6);
}

int main(void) {
    if (sizeof(Mtx) != 64 || sizeof(Light) != 16 || sizeof(LookAt) != 32) {
        fprintf(stderr, "Unexpected host ABI. Check the staged includes.\n");
        return 2;
    }
    check_perspective();
    check_mtx_packing();
    check_hilite_and_reflect();
    check_rotation();
    printf("GU_EXTRA checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
