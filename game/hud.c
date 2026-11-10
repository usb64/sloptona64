/* The race HUD: upstream's native HUD (include/hud.h: what the arcade's HUD
 * shows each tick, from the race) and its layout (include/render/ui/hud_draw.h:
 * the list of sprites placed in the arcade's 496x384), drawn with rdpq from
 * the HUD art upstream's tools/prepare_hud.py extracts from your ROM set.
 *
 * The sheets are the Dreamcast's twiddled 4-bit textures; they are untwiddled
 * into linear CI4 at load with upstream's own texel function. Each sprite is
 * a texture rectangle (turned ones, the map markers and the needle, two
 * triangles), its part of the sheet loaded into TMEM, point sampled, with the
 * palette bank of its sheet. Not yet: the CONDITION panel's translucent
 * background. */
#include <libdragon.h>
#include <math.h>
#include <string.h>
#include "hud_game.h"
#include "hud_scene.h"
#include "render/ui/hud_draw.h"

static nm_hud_t hud;
static nm_hud_race_t hud_race;
static nm_hud_cars_t hud_cars;
static surface_t sheets[NM_HUD_SHEET_COUNT];
static uint16_t *tlut;          /* NM_HUD bank count x 16 colours, RGBA5551 */
static unsigned banks;
static int loaded;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int hud_load(const char *root) {
    char path[128];
    /* Palettes: "DPAL", the count, ARGB8888 little-endian, 16 a bank. */
    snprintf(path, sizeof path, "%shud/hud.dp", root);
    int size;
    uint8_t *pal = asset_load(path, &size);
    if (!pal || le32(pal) != 0x4c415044) { debugf("HUD no palette\n"); return 0; }
    const unsigned colours = le32(pal + 4);
    banks = colours / 16;
    tlut = malloc_uncached_aligned(16, colours * 2 + 16);
    for (unsigned i = 0; i < colours; ++i) {
        const uint32_t c = le32(pal + 8 + 4 * i);
        const unsigned a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
        tlut[i] = (uint16_t)((r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (a >= 128));
    }
    free(pal);
    for (unsigned i = 0; i < NM_HUD_SHEET_COUNT; ++i) {
        const unsigned w = nm_hud_sheets[i][0], h = nm_hud_sheets[i][1];
        snprintf(path, sizeof path, "%shud/sheet-%u.dt", root, i);
        uint8_t *data = asset_load(path, &size);
        if (!data || (unsigned)size < 32 + w * h / 2) { debugf("HUD no sheet %u\n", i); return 0; }
        uint8_t *texels = malloc_uncached_aligned(8, w * h / 2);
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; x += 2)
                texels[(y * w + x) / 2] = (uint8_t)(nm_hud_sheet_texel(data + 32, w, h, x, y) << 4 |
                                                    nm_hud_sheet_texel(data + 32, w, h, x + 1, y));
        free(data);
        sheets[i] = surface_make_linear(texels, FMT_CI4, w, h);
    }
    loaded = 1;
    return 1;
}

void hud_race_start(const nm_race_scene_t *race, const nm_drive_params_t *math, unsigned course, unsigned manual) {
    memset(&hud_cars, 0, sizeof hud_cars);
    hud_cars.math = math;
    hud_cars.manual = (uint8_t)manual;
    nm_hud_observe(race, &hud_race, &hud_cars);
    nm_hud_reset(&hud, &hud_race, &hud_cars);
    hud.course = course;
}

void hud_race_tick(const nm_race_scene_t *race, uint32_t views_held) {
    nm_hud_observe(race, &hud_race, &hud_cars);
    hud_race.held = views_held;
    nm_hud_tick(&hud, &hud_race, &hud_cars);
}

static void hud_sincos(uint16_t angle, float *sine, float *cosine) {
    const float a = angle * (6.28318530717958647692f / 65536.0f);
    *sine = sinf(a); *cosine = cosf(a);
}

void hud_draw(void) {
    if (!loaded) return;
    static nm_hud_quad_t quads[NM_HUD_MAX_QUADS];
    const unsigned count = nm_hud_quads(&hud, quads, hud_sincos);
    /* The arcade's 496x384 onto 320x240: scaled by 320/496, the middle rows. */
    const float k = 320.0f / 496.0f, crop = (384.0f * k - 240.0f) * 0.5f;
    rdpq_set_mode_standard();
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_mode_alphacompare(1);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_tex_upload_tlut(tlut, 0, banks * 16 > 256 ? 256 : banks * 16);
    for (unsigned i = 0; i < count; ++i) {
        const nm_hud_quad_t *q = &quads[i];
        const nm_hud_sprite_t *p = nm_hud_sprites + q->sprite;
        const float sw = (float)nm_hud_sheets[q->sheet][0], sh = (float)nm_hud_sheets[q->sheet][1];
        rdpq_texparms_t parms = { .palette = (int)NM_HUD_SHEET_BANK(q->sheet) };
        if (q->turn[0] == 1.0f && q->turn[1] == 0.0f) {
            /* Corners 0 and 3 are opposite (bit 1: width, bit 0: height). A sprite larger than TMEM holds
             * (2 KiB of 4-bit texels beside the palettes) is drawn in bands of rows. */
            const float x0 = q->xy[0][0] * k, y0 = q->xy[0][1] * k - crop;
            const float x1 = q->xy[3][0] * k, y1 = q->xy[3][1] * k - crop;
            const float s0 = q->uv[0][0] * sw, t0 = q->uv[0][1] * sh, s1 = q->uv[3][0] * sw, t1 = q->uv[3][1] * sh;
            const unsigned pitch = ((p->width + 1) / 2 + 7) & ~7u, rows = 2048 / pitch;
            for (unsigned r = 0; r < p->height; r += rows) {
                const unsigned n = p->height - r < rows ? p->height - r : rows;
                rdpq_tex_upload_sub(TILE0, &sheets[q->sheet], &parms, p->u, p->v + r, p->u + p->width, p->v + r + n);
                const float ta = t0 + (t1 - t0) * r / p->height, tb = t0 + (t1 - t0) * (r + n) / p->height;
                rdpq_texture_rectangle_scaled(TILE0, x0, y0 + (y1 - y0) * r / p->height, x1,
                    y0 + (y1 - y0) * (r + n) / p->height, s0, ta, s1, tb);
            }
        } else {
            rdpq_tex_upload_sub(TILE0, &sheets[q->sheet], &parms, p->u, p->v, p->u + p->width, p->v + p->height);
            float v[4][5];
            for (int c = 0; c < 4; ++c) {
                v[c][0] = q->xy[c][0] * k; v[c][1] = q->xy[c][1] * k - crop;
                v[c][2] = q->uv[c][0] * sw; v[c][3] = q->uv[c][1] * sh; v[c][4] = 1.0f;
            }
            rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[3]);
            rdpq_triangle(&TRIFMT_TEX, v[0], v[3], v[2]);
        }
    }
}
