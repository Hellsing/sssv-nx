/*
 * Minimal source-backed libultra graphics utility math.
 *
 * The pinned decomp links these from a MIPS libultra_rom.a. That archive cannot
 * be used for AArch64, so the functions the game actually references are
 * implemented here. Fixed-point Mtx is s15.16 (64 bytes after the staged
 * gbi.h Mtx_t fix).
 */

#include <ultra64.h>

#include <math.h>
#include <string.h>

#include "sssvnx_abi_contract.h"

static void zero_mtx(float mf[4][4]) {
    memset(mf, 0, sizeof(float) * 16);
}

void guMtxIdentF(float mf[4][4]) {
    zero_mtx(mf);
    mf[0][0] = 1.0f;
    mf[1][1] = 1.0f;
    mf[2][2] = 1.0f;
    mf[3][3] = 1.0f;
}

void guMtxIdent(Mtx* m) {
    float mf[4][4];
    guMtxIdentF(mf);
    guMtxF2L(mf, m);
}

void guMtxF2L(float mf[4][4], Mtx* m) {
    s32* out = (s32*)m;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; j += 2) {
            const s32 v0 = (s32)(mf[i][j] * 65536.0f);
            const s32 v1 = (s32)(mf[i][j + 1] * 65536.0f);
            /* Pack through unsigned words: shifting a signed value with bit
               31 set left is undefined behavior on the target and host. */
            out[i * 2 + j / 2] =
                (s32)(((uint32_t)v0 & 0xFFFF0000u) |
                      (((uint32_t)v1 >> 16) & 0xFFFFu));
            out[8 + i * 2 + j / 2] =
                (s32)(((uint32_t)v0 << 16) | ((uint32_t)v1 & 0xFFFFu));
        }
    }
}

void guMtxL2F(float mf[4][4], Mtx* m) {
    const s32* in = (const s32*)m;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; j += 2) {
            const s32 int_word = in[i * 2 + j / 2];
            const s32 frac_word = in[8 + i * 2 + j / 2];
            const s32 v0 = (s32)((int_word & 0xFFFF0000u) | ((uint32_t)frac_word >> 16));
            const s32 v1 = (s32)(((uint32_t)int_word << 16) | (frac_word & 0xFFFFu));
            mf[i][j] = (float)v0 / 65536.0f;
            mf[i][j + 1] = (float)v1 / 65536.0f;
        }
    }
}

void guMtxCatF(float m[4][4], float n[4][4], float r[4][4]) {
    float tmp[4][4];
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            tmp[i][j] = m[i][0] * n[0][j] + m[i][1] * n[1][j] +
                        m[i][2] * n[2][j] + m[i][3] * n[3][j];
        }
    }
    memcpy(r, tmp, sizeof(tmp));
}

void guMtxCatL(Mtx* m, Mtx* n, Mtx* res) {
    float a[4][4];
    float b[4][4];
    float c[4][4];
    guMtxL2F(a, m);
    guMtxL2F(b, n);
    guMtxCatF(a, b, c);
    guMtxF2L(c, res);
}

void guNormalize(float* x, float* y, float* z) {
    const float length = sqrtf((*x) * (*x) + (*y) * (*y) + (*z) * (*z));
    if (length > 1e-20f) {
        *x /= length;
        *y /= length;
        *z /= length;
    }
}

void guTranslateF(float mf[4][4], float x, float y, float z) {
    guMtxIdentF(mf);
    mf[3][0] = x;
    mf[3][1] = y;
    mf[3][2] = z;
}

void guTranslate(Mtx* m, float x, float y, float z) {
    float mf[4][4];
    guTranslateF(mf, x, y, z);
    guMtxF2L(mf, m);
}

void guScaleF(float mf[4][4], float x, float y, float z) {
    guMtxIdentF(mf);
    mf[0][0] = x;
    mf[1][1] = y;
    mf[2][2] = z;
}

void guScale(Mtx* m, float x, float y, float z) {
    float mf[4][4];
    guScaleF(mf, x, y, z);
    guMtxF2L(mf, m);
}

void guRotateF(float mf[4][4], float a, float x, float y, float z) {
    float length = sqrtf(x * x + y * y + z * z);
    if (length < 1e-20f) {
        guMtxIdentF(mf);
        return;
    }
    x /= length;
    y /= length;
    z /= length;
    const float rad = a * 3.14159265358979323846f / 180.0f;
    const float c = cosf(rad);
    const float s = sinf(rad);
    const float ab = x * y * (1.0f - c);
    const float bc = y * z * (1.0f - c);
    const float ca = z * x * (1.0f - c);
    const float xs = x * s;
    const float ys = y * s;
    const float zs = z * s;
    const float tx = x * x;
    const float ty = y * y;
    const float tz = z * z;
    guMtxIdentF(mf);
    mf[0][0] = (1.0f - tx) * c + tx;
    mf[1][1] = (1.0f - ty) * c + ty;
    mf[2][2] = (1.0f - tz) * c + tz;
    mf[0][1] = ab + zs;
    mf[1][0] = ab - zs;
    mf[0][2] = ca - ys;
    mf[2][0] = ca + ys;
    mf[1][2] = bc + xs;
    mf[2][1] = bc - xs;
}

void guRotate(Mtx* m, float a, float x, float y, float z) {
    float mf[4][4];
    guRotateF(mf, a, x, y, z);
    guMtxF2L(mf, m);
}

void guRotateRPYF(float mf[4][4], float r, float p, float h) {
    float rr[4][4];
    float pp[4][4];
    float hh[4][4];
    float tmp[4][4];
    guRotateF(rr, r, 1.0f, 0.0f, 0.0f);
    guRotateF(pp, p, 0.0f, 1.0f, 0.0f);
    guRotateF(hh, h, 0.0f, 0.0f, 1.0f);
    guMtxCatF(rr, pp, tmp);
    guMtxCatF(tmp, hh, mf);
}

void guRotateRPY(Mtx* m, float r, float p, float h) {
    float mf[4][4];
    guRotateRPYF(mf, r, p, h);
    guMtxF2L(mf, m);
}

void guLookAtF(float mf[4][4], float xEye, float yEye, float zEye,
               float xAt, float yAt, float zAt, float xUp, float yUp, float zUp) {
    float x = xEye - xAt;
    float y = yEye - yAt;
    float z = zEye - zAt;
    guNormalize(&x, &y, &z);

    float ux = yUp * z - zUp * y;
    float uy = zUp * x - xUp * z;
    float uz = xUp * y - yUp * x;
    guNormalize(&ux, &uy, &uz);

    const float vx = y * uz - z * uy;
    const float vy = z * ux - x * uz;
    const float vz = x * uy - y * ux;

    mf[0][0] = ux; mf[0][1] = vx; mf[0][2] = x; mf[0][3] = 0.0f;
    mf[1][0] = uy; mf[1][1] = vy; mf[1][2] = y; mf[1][3] = 0.0f;
    mf[2][0] = uz; mf[2][1] = vz; mf[2][2] = z; mf[2][3] = 0.0f;
    mf[3][0] = -(ux * xEye + uy * yEye + uz * zEye);
    mf[3][1] = -(vx * xEye + vy * yEye + vz * zEye);
    mf[3][2] = -(x * xEye + y * yEye + z * zEye);
    mf[3][3] = 1.0f;
}

void guLookAt(Mtx* m, float xEye, float yEye, float zEye, float xAt, float yAt,
              float zAt, float xUp, float yUp, float zUp) {
    float mf[4][4];
    guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    guMtxF2L(mf, m);
}

static s32 ftofrac8(float value) {
    float scaled = value * 128.0f;
    if (scaled > 127.0f || scaled != scaled) {
        scaled = 127.0f;
    }
    return (s32)scaled & 0xFF;
}

static void lookat_fill(LookAt* l, const float right[3], const float up[3]) {
    memset(l, 0, sizeof(*l));
    l->l[0].l.dir[0] = (signed char)ftofrac8(right[0]);
    l->l[0].l.dir[1] = (signed char)ftofrac8(right[1]);
    l->l[0].l.dir[2] = (signed char)ftofrac8(right[2]);
    l->l[1].l.dir[0] = (signed char)ftofrac8(up[0]);
    l->l[1].l.dir[1] = (signed char)ftofrac8(up[1]);
    l->l[1].l.dir[2] = (signed char)ftofrac8(up[2]);
    l->l[1].l.col[1] = 0x80;
    l->l[1].l.colc[1] = 0x80;
}

static void lookat_basis(const float mf[4][4], float right[3], float up[3],
                         float look[3]) {
    right[0] = mf[0][0]; right[1] = mf[1][0]; right[2] = mf[2][0];
    up[0] = mf[0][1]; up[1] = mf[1][1]; up[2] = mf[2][1];
    look[0] = mf[0][2]; look[1] = mf[1][2]; look[2] = mf[2][2];
}

static void hilite_offset(float out[2], float width, float height,
                          float lx, float ly, float lz,
                          const float look[3], const float right[3],
                          const float up[3]) {
    const float light_len_sq = lx * lx + ly * ly + lz * lz;
    if (light_len_sq > 1e-20f) {
        const float inv = 1.0f / sqrtf(light_len_sq);
        lx *= inv;
        ly *= inv;
        lz *= inv;
    }
    const float hx = lx + look[0];
    const float hy = ly + look[1];
    const float hz = lz + look[2];
    float len = sqrtf(hx * hx + hy * hy + hz * hz);
    if (len > 0.1f) {
        len = 1.0f / len;
        const float nx = hx * len;
        const float ny = hy * len;
        const float nz = hz * len;
        out[0] = width * 4.0f +
                 (nx * right[0] + ny * right[1] + nz * right[2]) * width * 2.0f;
        out[1] = height * 4.0f +
                 (nx * up[0] + ny * up[1] + nz * up[2]) * height * 2.0f;
    } else {
        out[0] = width * 2.0f;
        out[1] = height * 2.0f;
    }
}

void guLookAtReflectF(float mf[4][4], LookAt* l, float xEye, float yEye, float zEye,
                      float xAt, float yAt, float zAt, float xUp, float yUp,
                      float zUp) {
    guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    if (l != NULL) {
        float right[3], up[3], look[3];
        lookat_basis(mf, right, up, look);
        lookat_fill(l, right, up);
    }
}

void guLookAtReflect(Mtx* m, LookAt* l, float xEye, float yEye, float zEye,
                     float xAt, float yAt, float zAt, float xUp, float yUp,
                     float zUp) {
    float mf[4][4];
    guLookAtReflectF(mf, l, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    guMtxF2L(mf, m);
}

void guLookAtHiliteF(float mf[4][4], LookAt* l, Hilite* h, float xEye, float yEye,
                     float zEye, float xAt, float yAt, float zAt, float xUp,
                     float yUp, float zUp, float xl1, float yl1, float zl1,
                     float xl2, float yl2, float zl2, int twidth, int theight) {
    float right[3], up[3], look[3];
    guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    lookat_basis(mf, right, up, look);
    if (l != NULL) {
        lookat_fill(l, right, up);
    }
    if (h != NULL) {
        float o1[2], o2[2];
        hilite_offset(o1, (float)twidth, (float)theight, xl1, yl1, zl1,
                      look, right, up);
        hilite_offset(o2, (float)twidth, (float)theight, xl2, yl2, zl2,
                      look, right, up);
        h->h.x1 = (int)o1[0];
        h->h.y1 = (int)o1[1];
        h->h.x2 = (int)o2[0];
        h->h.y2 = (int)o2[1];
    }
}

void guLookAtHilite(Mtx* m, LookAt* l, Hilite* h, float xEye, float yEye,
                    float zEye, float xAt, float yAt, float zAt, float xUp,
                    float yUp, float zUp, float xl1, float yl1, float zl1,
                    float xl2, float yl2, float zl2, int twidth, int theight) {
    float mf[4][4];
    guLookAtHiliteF(mf, l, h, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp,
                    xl1, yl1, zl1, xl2, yl2, zl2, twidth, theight);
    guMtxF2L(mf, m);
}

void guPerspectiveF(float mf[4][4], u16* perspNorm, float fovy, float aspect,
                    float near, float far, float scale) {
    const float rad = fovy * 3.14159265358979323846f / 180.0f;
    const float yscale = cosf(rad * 0.5f) / sinf(rad * 0.5f);
    guMtxIdentF(mf);
    mf[0][0] = yscale / aspect;
    mf[1][1] = yscale;
    mf[2][2] = (near + far) / (near - far);
    mf[2][3] = -1.0f;
    mf[3][2] = (2.0f * near * far) / (near - far);
    mf[3][3] = 0.0f;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            mf[row][col] *= scale;
        }
    }
    if (perspNorm != NULL) {
        if (near + far <= 2.0f) {
            *perspNorm = 65535;
        } else {
            const double value = 131072.0 / ((double)near + (double)far);
            if (value > 65535.0) {
                *perspNorm = 65535;
            } else if (value <= 0.0) {
                *perspNorm = 1;
            } else {
                *perspNorm = (u16)value;
                if (*perspNorm == 0) {
                    *perspNorm = 1;
                }
            }
        }
    }
}

void guPerspective(Mtx* m, u16* perspNorm, float fovy, float aspect, float near,
                   float far, float scale) {
    float mf[4][4];
    guPerspectiveF(mf, perspNorm, fovy, aspect, near, far, scale);
    guMtxF2L(mf, m);
}

int guRandom(void) {
    /* Match the original libultra_rom.a random.o implementation used by the
       pinned mkst/sssv ROM: xseed starts at 0x0A6B99CD; x = (xseed << 2) + 2;
       x = (x * (x + 1)) >> 2; store x; return x (a 30-bit nonnegative value). */
    static u32 xseed = 0x0A6B99CDu;
    u32 x = (xseed << 2) + 2u;
    x *= x + 1u;
    x >>= 2;
    xseed = x;
    return (int)x;
}

void guSprite2DInit(uSprite* sprite, void* source, void* tlut, int stride,
                    int width, int height, int fmt, int siz, int offsetS,
                    int offsetT) {
    if (sprite == NULL) {
        return;
    }
    memset(sprite, 0, sizeof(*sprite));
    sprite->s.SourceImagePointer = source;
    sprite->s.TlutPointer = tlut;
    sprite->s.Stride = (short)stride;
    sprite->s.SubImageWidth = (short)width;
    sprite->s.SubImageHeight = (short)height;
    sprite->s.SourceImageType = (char)fmt;
    sprite->s.SourceImageBitSize = (char)siz;
    sprite->s.SourceImageOffsetS = (short)offsetS;
    sprite->s.SourceImageOffsetT = (short)offsetT;
}

/*
 * Stable Sprite2D descriptor snapshot (see sssvnx_gbi_compat.h).
 *
 * The game builds and resets gDisplayListContext->sprites[] every frame on the
 * graphics thread; the guest worker translates the previous frame's list
 * concurrently. Each gSPSprite2DBase stages a 32-byte copy here at send time.
 * The game emits a handful of sprites per frame, so a 512-slot ring is not
 * reused until well after that frame has been translated, executed and
 * presented. Only the game's single graphics-list thread calls this.
 */
#define SSSVNX_SPRITE_STAGE_SLOTS 512
static uSprite g_sprite_stage[SSSVNX_SPRITE_STAGE_SLOTS];
static unsigned int g_sprite_stage_next;

void* sssvnx_sprite_stage(const void* descriptor) {
    if (descriptor == NULL) {
        return NULL;
    }
    const unsigned int slot = g_sprite_stage_next++ % SSSVNX_SPRITE_STAGE_SLOTS;
    memcpy(&g_sprite_stage[slot], descriptor, sizeof(uSprite));
    return &g_sprite_stage[slot];
}
