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
            out[i * 2 + j / 2] =
                (s32)(((s32)((v0 >> 16) & 0xFFFF) << 16) |
                      ((s32)((v1 >> 16) & 0xFFFF) & 0xFFFF));
            out[8 + i * 2 + j / 2] =
                (s32)(((s32)(v0 & 0xFFFF) << 16) | ((s32)(v1 & 0xFFFF) & 0xFFFF));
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
    const float t = 1.0f - c;
    mf[0][0] = t * x * x + c;
    mf[0][1] = t * x * y - s * z;
    mf[0][2] = t * x * z + s * y;
    mf[0][3] = 0.0f;
    mf[1][0] = t * x * y + s * z;
    mf[1][1] = t * y * y + c;
    mf[1][2] = t * y * z - s * x;
    mf[1][3] = 0.0f;
    mf[2][0] = t * x * z - s * y;
    mf[2][1] = t * y * z + s * x;
    mf[2][2] = t * z * z + c;
    mf[2][3] = 0.0f;
    mf[3][0] = 0.0f;
    mf[3][1] = 0.0f;
    mf[3][2] = 0.0f;
    mf[3][3] = 1.0f;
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

void guLookAtReflectF(float mf[4][4], LookAt* l, float xEye, float yEye, float zEye,
                      float xAt, float yAt, float zAt, float xUp, float yUp,
                      float zUp) {
    guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    if (l != NULL) {
        memset(l, 0, sizeof(*l));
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
    (void)xl1; (void)yl1; (void)zl1;
    (void)xl2; (void)yl2; (void)zl2;
    (void)twidth; (void)theight;
    guLookAtF(mf, xEye, yEye, zEye, xAt, yAt, zAt, xUp, yUp, zUp);
    if (l != NULL) {
        memset(l, 0, sizeof(*l));
    }
    if (h != NULL) {
        memset(h, 0, sizeof(*h));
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
    const float cot = 1.0f / tanf(fovy * 3.14159265358979323846f / 180.0f * 0.5f);
    zero_mtx(mf);
    mf[0][0] = cot / aspect;
    mf[1][1] = cot;
    mf[2][2] = (far + near) / (near - far);
    mf[2][3] = (2.0f * far * near) / (near - far);
    mf[3][2] = -1.0f;
    if (perspNorm != NULL) {
        const float value = (far - near) / scale;
        *perspNorm = (u16)(value > 0.0f ? value : 1.0f);
    }
}

void guPerspective(Mtx* m, u16* perspNorm, float fovy, float aspect, float near,
                   float far, float scale) {
    float mf[4][4];
    guPerspectiveF(mf, perspNorm, fovy, aspect, near, far, scale);
    guMtxF2L(mf, m);
}

int guRandom(void) {
    static u32 seed = 0x12345678u;
    seed = seed * 1103515245u + 12345u;
    return (int)((seed >> 16) & 0x7FFF);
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
