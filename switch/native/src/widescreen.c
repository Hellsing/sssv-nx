#include "sssvnx_widescreen.h"

#include <stddef.h>
#include <string.h>

#if defined(_MSC_VER)
static uint32_t ws_load_seq(const uint32_t* p) {
    return *(const volatile uint32_t*)p;
}
static void ws_store_seq(uint32_t* p, uint32_t v) {
    *(volatile uint32_t*)p = v;
}
#else
static uint32_t ws_load_seq(const uint32_t* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
#endif

static uint32_t g_surface_seq;
#if defined(_MSC_VER)
/* Host tests are single-threaded. */
static SssvWidescreenSurface g_surface;
#else
/* Every shared field access is atomic so the stable-phase copy is free of
   C11 data races / TSan reports, matching scene_observe.c. */
static uint32_t g_surface_words[8];
#endif

static uint32_t float_bits(float value) {
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float bits_float(uint32_t bits) {
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

#if defined(_MSC_VER)
static void copy_surface(SssvWidescreenSurface* out) {
    for (;;) {
        const uint32_t seq = ws_load_seq(&g_surface_seq);
        if ((seq & 1u) != 0u) {
            continue;
        }
        *out = g_surface;
        if (ws_load_seq(&g_surface_seq) == seq) {
            return;
        }
    }
}

static void write_surface(const SssvWidescreenSurface* surface) {
    const uint32_t seq = ws_load_seq(&g_surface_seq);
    ws_store_seq(&g_surface_seq, seq + 1u);
    g_surface = *surface;
    ws_store_seq(&g_surface_seq, seq + 2u);
}
#else
static void pack_surface(const SssvWidescreenSurface* surface, uint32_t words[8]) {
    words[0] = (uint32_t)surface->valid;
    words[1] = float_bits(surface->viewport_center_x);
    words[2] = float_bits(surface->viewport_width);
    words[3] = float_bits(surface->scissor_left_x);
    words[4] = float_bits(surface->scissor_right_x);
    words[5] = float_bits(surface->output_width);
    words[6] = float_bits(surface->output_height);
    words[7] = float_bits(surface->adj_x);
}

static void unpack_surface(const uint32_t words[8], SssvWidescreenSurface* surface) {
    surface->valid = (int32_t)words[0];
    surface->viewport_center_x = bits_float(words[1]);
    surface->viewport_width = bits_float(words[2]);
    surface->scissor_left_x = bits_float(words[3]);
    surface->scissor_right_x = bits_float(words[4]);
    surface->output_width = bits_float(words[5]);
    surface->output_height = bits_float(words[6]);
    surface->adj_x = bits_float(words[7]);
}

static void copy_surface(SssvWidescreenSurface* out) {
    for (;;) {
        const uint32_t seq = ws_load_seq(&g_surface_seq);
        if ((seq & 1u) != 0u) {
            continue;
        }
        uint32_t words[8];
        size_t i;
        for (i = 0; i < 8; ++i) {
            words[i] = __atomic_load_n(&g_surface_words[i], __ATOMIC_RELAXED);
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (ws_load_seq(&g_surface_seq) == seq) {
            unpack_surface(words, out);
            return;
        }
    }
}

static void write_surface(const SssvWidescreenSurface* surface) {
    uint32_t words[8];
    size_t i;
    pack_surface(surface, words);
    const uint32_t seq = ws_load_seq(&g_surface_seq);
    __atomic_store_n(&g_surface_seq, seq + 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    for (i = 0; i < 8; ++i) {
        __atomic_store_n(&g_surface_words[i], words[i], __ATOMIC_RELAXED);
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&g_surface_seq, seq + 2u, __ATOMIC_RELEASE);
}
#endif

void sssv_native_widescreen_publish_surface(const SssvWidescreenSurface* surface) {
    if (surface != NULL) {
        write_surface(surface);
    } else {
        SssvWidescreenSurface empty;
        empty.valid = 0;
        empty.viewport_center_x = 0.0f;
        empty.viewport_width = 0.0f;
        empty.scissor_left_x = 0.0f;
        empty.scissor_right_x = 0.0f;
        empty.output_width = 0.0f;
        empty.output_height = 0.0f;
        empty.adj_x = 1.0f;
        write_surface(&empty);
    }
}

void sssv_native_widescreen_reset(void) {
    sssv_native_widescreen_publish_surface(NULL);
}

static int valid_positive(float v) {
    return (v > 0.0f && v < 100000.0f) ? 1 : 0;
}

void sssv_widescreen_compute_bounds(const SssvWidescreenSurface* surface,
                                    int32_t screen_width,
                                    float* out_3d_min, float* out_3d_max,
                                    float* out_2d_min, float* out_2d_max) {
    const float sw = screen_width > 0 ? (float)screen_width : 320.0f;
    float min3d = 0.0f;
    float max3d = 4.0f * sw;
    float min2d = 0.0f;
    float max2d = 4.0f * sw;

    if (surface != NULL && surface->valid != 0) {
        float adj = surface->adj_x;
        if (!valid_positive(adj) || adj > 1000.0f) {
            adj = 1.0f;
        }
        const float out_w = surface->output_width;
        const float vp_w = surface->viewport_width;
        const float vp_c = surface->viewport_center_x;
        const float sc_l = surface->scissor_left_x;
        const float sc_r = surface->scissor_right_x;
        if (valid_positive(out_w) && valid_positive(vp_w) && sc_r > sc_l) {
            /* The renderer viewport width for a screen_width-wide N64 canvas
               is screen_width * (output_width / 320) after SDK RATIO_X. If
               the snapshot belongs to another width (e.g. an overlay/level
               transition frame), keep the conservative original bounds. */
            const float expected_vp_w = sw * (out_w / 320.0f);
            const float delta_vp = vp_w - expected_vp_w;
            if (delta_vp <= 1.5f && delta_vp >= -1.5f) {
                /* U10.2 coordinate mapping through the actual GPU viewport. */
                const float factor3 = (4.0f * sw) / (adj * vp_w);
                const float d3a = sc_l - vp_c;
                const float d3b = sc_r - vp_c;
                const float a3 = 2.0f * sw + d3a * factor3;
                const float b3 = 2.0f * sw + d3b * factor3;
                if (a3 < min3d) {
                    min3d = a3;
                }
                if (b3 > max3d) {
                    max3d = b3;
                }
                /* 2D TEXRECT/fill coordinates always map the 320-wide native
                   canvas across the output width with the same aspect factor. */
                const float factor2 = 1280.0f / (adj * out_w);
                const float half_out = out_w * 0.5f;
                const float a2 = 640.0f + (sc_l - half_out) * factor2;
                const float b2 = 640.0f + (sc_r - half_out) * factor2;
                if (a2 < min2d) {
                    min2d = a2;
                }
                if (b2 > max2d) {
                    max2d = b2;
                }
            }
        }
    }

    if (out_3d_min != NULL) {
        *out_3d_min = min3d;
    }
    if (out_3d_max != NULL) {
        *out_3d_max = max3d;
    }
    if (out_2d_min != NULL) {
        *out_2d_min = min2d;
    }
    if (out_2d_max != NULL) {
        *out_2d_max = max2d;
    }
}

void sssv_native_widescreen_visible_x(int game_screen_width,
                                      float* out_min, float* out_max) {
    SssvWidescreenSurface surface;
    copy_surface(&surface);
    sssv_widescreen_compute_bounds(&surface, game_screen_width, out_min, out_max,
                                   NULL, NULL);
}

void sssv_native_widescreen_visible_2d_x(int game_screen_width,
                                         float* out_min, float* out_max) {
    SssvWidescreenSurface surface;
    copy_surface(&surface);
    sssv_widescreen_compute_bounds(&surface, game_screen_width, NULL, NULL,
                                   out_min, out_max);
}
