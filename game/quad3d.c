/* Flying letters: game/quad3d.h. */
#include <math.h>
#include "quad3d.h"
#include "game_settings.h"

#define K (320.0f / 496.0f)
#define CROP ((384.0f * K - 240.0f) / 2.0f)

void quad3d_mode(void) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (0, 0, 0, TEX0)));
    rdpq_mode_alphacompare(1);
    rdpq_mode_persp(true);
    rdpq_mode_filter(settings.unfiltered ? FILTER_POINT : FILTER_BILINEAR);
}

void quad3d_draw(const surface_t *tex, const float m[12], float centre_x, float centre_y, uint8_t shade, unsigned half) {
    static const float corner[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    static const float st[4][2] = { { 0, 0 }, { 32, 0 }, { 32, 32 }, { 0, 32 } };
    float v[4][5];
    for (unsigned c = 0; c < 4; ++c) {
        const float lx = corner[c][0] * 0.04f, ly = corner[c][1] * 0.04f;
        const float X = m[0] * lx + m[3] * ly + m[9], Y = m[1] * lx + m[4] * ly + m[10],
                    Z = m[2] * lx + m[5] * ly + m[11];
        if (Z < 0.05f) return;   /* at or behind the eye: not drawn (the arcade clips it at its near plane) */
        v[c][0] = (centre_x + 280.0f * X / Z) * K;
        v[c][1] = (centre_y - 280.0f * Y / Z) * K - CROP;
        if (half) { v[c][0] = 160 + (v[c][0] - 160) * 0.8f; v[c][1] = 120.0f * half - 60 + (v[c][1] - 120) * 0.8f; }
        if (fabsf(v[c][0]) > 2000.0f || fabsf(v[c][1]) > 2000.0f) return;
        v[c][0] *= display_get_width() / 320.0f; v[c][1] *= display_get_height() / 240.0f;   /* the picture's size */
        v[c][2] = st[c][0]; v[c][3] = st[c][1];
        v[c][4] = 0.05f / Z;
    }
    rdpq_set_prim_color(RGBA32(shade, shade, shade, 255));
    rdpq_tex_upload(TILE0, tex, NULL);
    rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[2]);
    rdpq_triangle(&TRIFMT_TEX, v[0], v[2], v[3]);
}
