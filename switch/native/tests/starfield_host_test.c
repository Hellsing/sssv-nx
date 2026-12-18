/*
 * SSSV-NX starfield / guRandom projection regression (host only).
 *
 * Links the production switch/native/src/gu_compat.c and extracts the real
 * pinned function bodies:
 *   src.us/sssv/starfield.c   func_802B3FAC_6C565C, draw_star_billboard_texrect,
 *                             func_802B4148_6C57F8 (producer incl. flag-4 branch)
 *   src.us/sssv/billboards.c  MTX_INTPART_PACK/FRACPART_PACK,
 *                             update_billboard_projection_cache
 * No ROM bytes, textures or target device are used. The expected guRandom
 * sequence and star coordinate bounds come from the original mkst/sssv
 * libultra_rom.a random.o object (xseed=0x0A6B99CD, x=(xseed<<2)+2,
 * x*=x+1, x>>=2) and an independent reference calculation.
 */

#include <ultra64.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* --- host globals required by the extracted pinned functions --- */
static s16 D_803D5590[360];
static s16 D_803D5860[360];
static s16 D_803D5B30[360];
static s16 D_803D5E00[360];

static s32 gScreenWidth = 304;
static s32 gScreenHeight = 240;
static struct { f32 fovY; } D_803F2D50 = { 100.0f };
static s16 D_803A05C8_7B1C78 = 10000;
static s32 D_803E4D30 = 0;
static u32 gLevelProgress = 0;
static struct { u32 unk0; } gOverlayMenuState = { 1u };
static s16 gSineTable[720];
static u8 img_D_01029E10_636E0_i8__png[0x800];
#ifndef LEVEL_PROGRESS_FLAG_4
#define LEVEL_PROGRESS_FLAG_4 4u
#endif
#ifndef RAND
#define RAND(x) (guRandom() % (x))
#endif
#ifndef SINB
#define SINB(x) gSineTable[((s16)(x)) + 360]
#define COSB(x) gSineTable[((s16)(x)) + 360 + 90]
#endif

/* Producer-only GBI commands are irrelevant to billboard math; discard them
   so the extracted pinned producer can drive the real flag-4 loop on host. */
#undef gDPSetPrimDepth
#define gDPSetPrimDepth(...) do { } while (0)
#undef gDPPipeSync
#define gDPPipeSync(...) do { } while (0)
#undef gSPClearGeometryMode
#define gSPClearGeometryMode(...) do { } while (0)
#undef gDPSetCombineLERP
#define gDPSetCombineLERP(...) do { } while (0)
#undef gDPSetRenderMode
#define gDPSetRenderMode(...) do { } while (0)
#undef gDPSetCycleType
#define gDPSetCycleType(...) do { } while (0)
#undef gDPSetAlphaCompare
#define gDPSetAlphaCompare(...) do { } while (0)
#undef gSPTexture
#define gSPTexture(...) do { } while (0)
#undef gDPSetBlendColor
#define gDPSetBlendColor(...) do { } while (0)
#undef gDPSetDepthSource
#define gDPSetDepthSource(...) do { } while (0)
#undef gDPSetTexturePersp
#define gDPSetTexturePersp(...) do { } while (0)
#undef gDPSetPrimColor
#define gDPSetPrimColor(...) do { } while (0)
#undef gDPSetTextureImage
#define gDPSetTextureImage(...) do { } while (0)
#undef gDPSetTile
#define gDPSetTile(...) do { } while (0)
#undef gDPLoadSync
#define gDPLoadSync(...) do { } while (0)
#undef gDPLoadBlock
#define gDPLoadBlock(...) do { } while (0)
#undef gDPSetTileSize
#define gDPSetTileSize(...) do { } while (0)

static s32 create_particle_effect(s32 x, s32 z, s32 y, s16 id, s32 a5,
                                  s32 a6, s32 a7, s16 size, u16 color1,
                                  u16 color2, u16 a11) {
    (void)x; (void)z; (void)y; (void)id; (void)a5; (void)a6; (void)a7;
    (void)size; (void)color1; (void)color2; (void)a11;
    return 0;
}

typedef struct {
    f32 unk0, unk4, unk8, unkC;
    f32 unk10, unk14, unk18, unk1C;
    f32 unk20, unk24, unk28, unk2C;
    f32 unk30, unk34, unk38, unk3C;
} HostFlatMatrix;

typedef union {
    f32 m[4][4];
    HostFlatMatrix flat;
} HostMatrixCache;

typedef struct {
    Mtx unk37410;
    Mtx unk37450;
    Mtx unk37490;
    HostMatrixCache unk38A10;
} HostDisplayListContext;

static HostDisplayListContext g_host_dlc;
static HostDisplayListContext* gDisplayListContext = &g_host_dlc;

/* Capture the emitted quarter-pixel TEXRECT instead of expanding GBI. */
typedef struct {
    s16 xl, yl, xh, yh;
    s16 s, t, dsdx, dtdy;
    int tile;
} HostRect;
static HostRect g_rects[1024];
static int g_rect_count;

static void host_record_rect(s16 xl, s16 yl, s16 xh, s16 yh, int tile,
                             s16 s, s16 t, s16 dsdx, s16 dtdy) {
    if (g_rect_count >= (int)(sizeof(g_rects) / sizeof(g_rects[0]))) {
        printf("FAIL rect capture overflow\n");
        return;
    }
    g_rects[g_rect_count].xl = xl;
    g_rects[g_rect_count].yl = yl;
    g_rects[g_rect_count].xh = xh;
    g_rects[g_rect_count].yh = yh;
    g_rects[g_rect_count].tile = tile;
    g_rects[g_rect_count].s = s;
    g_rects[g_rect_count].t = t;
    g_rects[g_rect_count].dsdx = dsdx;
    g_rects[g_rect_count].dtdy = dtdy;
    g_rect_count++;
}

#undef gSPScisTextureRectangle
#define gSPScisTextureRectangle(pkt, xl, yl, xh, yh, tile, s, t, dx, dy) \
    do { (void)(pkt); host_record_rect((s16)(xl), (s16)(yl), (s16)(xh), \
        (s16)(yh), (int)(tile), (s16)(s), (s16)(t), (s16)(dx), (s16)(dy)); } while (0)

#include "starfield_producers.inc"

static int g_checks;
static int g_failures;

static void check(int cond, const char* label) {
    g_checks++;
    if (!cond) {
        g_failures++;
        printf("FAIL %s\n", label);
    }
}

static void set_opening_like_camera(void) {
    /* Explicit deterministic camera: game coords (x,z,y) in guLookAt order. */
    const float eye_x = -2000.0f, eye_z = 0.0f, eye_y = 0.0f;
    const float at_x = 0.0f, at_z = 0.0f, at_y = 0.0f;
    u16 norm = 0;
    memset(&g_host_dlc, 0, sizeof(g_host_dlc));
    guPerspective(&g_host_dlc.unk37410, &norm, 65.0f, 1.0f, 5.0f, 2832.0f, 1.0f);
    guLookAt(&g_host_dlc.unk37490, eye_x, eye_z, eye_y,
             at_x, at_z, at_y, 0.0f, 0.0f, 1.0f);
    update_billboard_projection_cache();
}

static void emit_all_stars(int flag4) {
    Gfx dummy[8];
    Gfx* dl = dummy;
    g_rect_count = 0;
    gLevelProgress = flag4 ? LEVEL_PROGRESS_FLAG_4 : 0u;
    D_803A05C8_7B1C78 = 10000;
    D_803E4D30 = 0;
    gOverlayMenuState.unk0 = 1u; /* suppress meteor RAND consumption */
    func_802B4148_6C57F8(&dl);
}

static void test_gu_random_and_generation(void) {
    /* Original libultra random.o first eight outputs with xseed=0x0A6B99CD. */
    static const u32 expected[8] = {
        992786854u, 379911887u, 479635344u, 950405585u,
        149922714u, 890508435u, 601987204u, 519834325u,
    };
    int i;
    for (i = 0; i < 8; i++) {
        u32 got = (u32)guRandom();
        if (got != expected[i]) {
            printf("FAIL guRandom[%d] got=%u expected=%u\n", i,
                   (unsigned)got, (unsigned)expected[i]);
            g_failures++;
        }
        g_checks++;
    }
    func_802B3FAC_6C565C();
    /* Exact deterministic values after the eight guRandom checks (offset 8). */
    check(D_803D5590[0] == -22558 && D_803D5590[1] == 7496 &&
              D_803D5590[2] == -20490 && D_803D5590[3] == -29036,
          "generator x first values match original RAND stream");
    check(D_803D5860[0] == 21925 && D_803D5860[1] == 7781 &&
              D_803D5860[2] == -31105 && D_803D5860[3] == -18263,
          "generator z-stored values match original RAND stream");
    check(D_803D5B30[0] == 3256 && D_803D5B30[1] == 1548 &&
              D_803D5B30[2] == 2416 && D_803D5B30[3] == -252,
          "generator height values match original RAND stream");
    check(D_803D5E00[0] == 151 && D_803D5E00[1] == 243 &&
              D_803D5E00[2] == 183 && D_803D5E00[3] == 211,
          "generator size values match original RAND stream");
    check(D_803D5590[358] == 5028 && D_803D5590[359] == 22156 &&
              D_803D5860[358] == -3751 && D_803D5860[359] == -13345 &&
              D_803D5B30[358] == -488 && D_803D5B30[359] == 596 &&
              D_803D5E00[358] == 171 && D_803D5E00[359] == 227,
          "generator final entries match original RAND stream");
    {
        int imin = 0, imax = 0, i;
        for (i = 1; i < 360; i++) {
            if (D_803D5590[i] < D_803D5590[imin]) imin = i;
            if (D_803D5590[i] > D_803D5590[imax]) imax = i;
        }
        check(D_803D5590[imin] < -30000 && D_803D5590[imax] > 30000,
              "star X spans both sides of the camera (original distribution)");
    }
    set_opening_like_camera();
    emit_all_stars(0);
    check(g_rect_count == 66, "opening-like camera emits sixty-six star rects");
    if (g_rect_count > 0) {
        check(g_rects[0].xl == 276 && g_rects[0].yl == 290 &&
                  g_rects[0].xh == 284 && g_rects[0].yh == 295 &&
                  g_rects[0].tile == G_TX_RENDERTILE,
              "first emitted star rect matches reference coordinates");
        check(g_rects[0].s == 0 && g_rects[0].t == -353 &&
                  g_rects[0].dsdx == 17476 && g_rects[0].dtdy == 22542,
              "first emitted star rect texture deltas match reference");
    }
    /* SMASHING_START base 69 cmd 71 sets level_progress=4|8|16, so the
       original starfield draws four copies per star (1440 candidates). */
    emit_all_stars(1);
    check(g_rect_count == 119,
          "level_progress flag 4 emits four-copy star rects");
    {
        int found_xp = 0;
        int k;
        for (k = 0; k < g_rect_count; k++) {
            if (g_rects[k].xl == 854 && g_rects[k].yl == 166 &&
                g_rects[k].xh == 861 && g_rects[k].yh == 172) {
                found_xp = 1;
                break;
            }
        }
        check(found_xp == 1, "four-copy +10000 X star emits reference rect");
    }
}

static int emit_one(s32 x, s32 y, s32 z, s16 w, s16 h, s32 size) {
    Gfx dummy[8];
    Gfx* dl = dummy;
    g_rect_count = 0;
    draw_star_billboard_texrect(&dl, x, y, z, w, h, size);
    return g_rect_count;
}

static void test_projection_gates_and_quadrants(void) {
    u16 norm = 0;
    s32 q = 65536;
    memset(&g_host_dlc, 0, sizeof(g_host_dlc));
    /* Camera at +Z 10 looking down -Z in gu space. */
    guPerspective(&g_host_dlc.unk37410, &norm, 65.0f, 1.0f, 5.0f, 2832.0f, 1.0f);
    guLookAt(&g_host_dlc.unk37490, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f,
             0.0f, 1.0f, 0.0f);
    update_billboard_projection_cache();

    /* Center, four quadrants around center, edge overlaps, behind/near/far. */
    check(emit_one(0, 0, -100 * q, 31, 31, 200 << 8) == 1,
          "center star emits");
    {
        HostRect center = g_rects[0];
        check(center.xl == 604 && center.yl == 476 && center.xh == 611 &&
                  center.yh == 482 && center.s == 0 && center.t == 0 &&
                  center.dsdx == 17476 && center.dtdy == 22542,
              "center star exact rect and texture coords");
        check(emit_one(-30 * q, 30 * q, -100 * q, 31, 31, 200 << 8) == 1,
              "upper-left star emits");
        check(g_rects[0].xh < center.xl && g_rects[0].yl < center.yl,
              "upper-left star lies up/left of center");
        check(emit_one(30 * q, 30 * q, -100 * q, 31, 31, 200 << 8) == 1,
              "upper-right star emits");
        check(g_rects[0].xl > center.xh && g_rects[0].yl < center.yl,
              "upper-right star lies up/right of center");
        check(emit_one(-30 * q, -30 * q, -100 * q, 31, 31, 200 << 8) == 1,
              "lower-left star emits");
        check(g_rects[0].xh < center.xl && g_rects[0].yl > center.yl,
              "lower-left star lies down/left of center");
        check(emit_one(30 * q, -30 * q, -100 * q, 31, 31, 200 << 8) == 1,
              "lower-right star emits");
        check(g_rects[0].xl > center.xh && g_rects[0].yl > center.yl,
              "lower-right star lies down/right of center");
    }
    /* Depth gate: temp_f0 must be <= -3.0 (camera Z distance >= 3). */
    check(emit_one(0, 0, 8 * q, 31, 31, 200 << 8) == 0,
          "star closer than depth threshold is rejected");
    check(emit_one(0, 0, 50 * q, 31, 31, 200 << 8) == 0,
          "star behind camera is rejected");
    /* Passes depth (-4.0 <= -3.0) but fails projection ndc_z > 0 (near=5). */
    check(emit_one(0, 0, 6 * q, 31, 31, 200 << 8) == 0,
          "star inside near plane is rejected by ndc gate");
    check(emit_one(0, 0, -5000 * q, 31, 31, 200 << 8) == 1,
          "far star still projects (no far clip in starfield gate)");
    /* Screen-bounds rejection: far off to the side. */
    check(emit_one(200 * q, 0, -100 * q, 31, 31, 200 << 8) == 0,
          "star outside screen bounds is rejected");
    /* Degenerate zero footprint is rejected by the xl < xh / yl < yh gate. */
    check(emit_one(0, 0, -100 * q, 0, 0, 200 << 8) == 0,
          "zero-size star is rejected");
}

int main(void) {
    test_gu_random_and_generation();
    test_projection_gates_and_quadrants();
    printf("RESULT: %s checks=%d failures=%d\n",
           g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    printf("STARFIELD_HOST_TEST: %s\n", g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
