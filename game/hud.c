/* The race HUD: upstream's native HUD (include/hud.h: what the arcade's HUD
 * shows each tick, from the race) and its layout (include/render/ui/hud_draw.h:
 * the list of sprites placed in the arcade's 496x384), drawn with rdpq from
 * the HUD art upstream's tools/prepare_hud.py extracts from your ROM set.
 *
 * The sheets are the Dreamcast's twiddled 4-bit textures; they are untwiddled
 * into linear CI4 at load with upstream's own texel function. Each sprite is
 * a texture rectangle drawn from a copy reduced to its size on screen
 * (small_sprite), 1:1 on whole pixels, in the title-safe area (hud_place); turned ones (the map
 * markers, the needle) two triangles from the sheet, point sampled, with the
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

extern uint8_t nm_race_solo;   /* game/race.c: the time trial */
static const surface_t *small_sprite(unsigned sprite);

void hud_race_start(const nm_race_scene_t *race, const nm_drive_params_t *math, unsigned course, unsigned manual) {
    /* Every reduced sprite now (115 KiB in all), not the first time each shows: building one mid-race cost
     * a frame up to 10 ms (a digit or a message appearing). */
    if (loaded) for (unsigned i = 0; i < NM_HUD_SPRITE_COUNT; ++i) small_sprite(i);
    memset(&hud_cars, 0, sizeof hud_cars);
    hud_cars.math = math;
    hud_cars.manual = (uint8_t)manual;
    nm_hud_observe(race, &hud_race, &hud_cars);
    nm_hud_reset(&hud, &hud_race, &hud_cars);
    if (nm_race_solo) memset(hud.count, NM_HUD_BLANK, sizeof hud.count);   /* time trial: no "/40" field */
    hud.course = course;
}

void hud_race_tick(const nm_race_scene_t *race, uint32_t views_held) {
    nm_hud_observe(race, &hud_race, &hud_cars);
    hud_race.held = views_held;
    nm_hud_tick(&hud, &hud_race, &hud_cars);
#if GAME_COUNTRY == 0
    /* b1e4, USA (53e59a == 0): mph, the car's speed (+34) x 230.4 (28b5740) / 1.6, rounded; its unit is the
     * SPEED_UNIT art (tools/native/prepare_hud_region.py). Upstream's hud.h has km/h only. */
    if (hud.speed_drawn)
        nm_hud_number((uint32_t)lrintf(race->cars[0].car.boundary.speed * 230.4f / 1.6f), hud.speed, 3);
#endif
}

static void hud_sincos(uint16_t angle, float *sine, float *cosine) {
    const float a = angle * (6.28318530717958647692f / 65536.0f);
    *sine = sinf(a); *cosine = cosf(a);
}

/* Where the HUD goes: the arcade's whole 496x384 layout scaled by one factor and moved so that everything it ever
 * draws (arcade x 24..487: the lap times' rows to the count's last digit; y 8..294: the timer to the map's foot)
 * lies in the title-safe area: nothing in a CRT's overscan, and the elements keep their sizes and spacing. */
enum { SAFE_X0 = 16, SAFE_X1 = 304, SAFE_Y0 = 12, SAFE_Y1 = 228, HUD_X0 = 24, HUD_X1 = 487, HUD_Y0 = 8 };
#define HUD_K ((float)(SAFE_X1 - SAFE_X0) / (HUD_X1 - HUD_X0))

static void hud_place(const nm_hud_quad_t *q, float out[4][2]) {
    for (int c = 0; c < 4; ++c) {
        out[c][0] = SAFE_X0 + (q->xy[c][0] - HUD_X0) * HUD_K;
        out[c][1] = SAFE_Y0 + (q->xy[c][1] - HUD_Y0) * HUD_K;
    }
}

/* Each sprite reduced once to the size it is drawn at, by averaging (4x4
 * samples a pixel; opaque where at least half the samples are), as RGBA16:
 * point sampling the arcade's art at 0.645 dropped whole rows and columns of
 * its thin strokes, which a CRT then blurs away. */
static surface_t small[NM_HUD_SPRITE_COUNT];

static const surface_t *small_sprite(unsigned sprite) {
    surface_t *out = &small[sprite];
    if (out->buffer) return out;
    const nm_hud_sprite_t *p = nm_hud_sprites + sprite;
    const float r = HUD_K / (float)p->scale;
    const int W = (int)ceilf(p->width * r), H = (int)ceilf(p->height * r);
    if (W <= 0 || H <= 0) return NULL;
    *out = surface_alloc(FMT_RGBA16, W, H);
    const surface_t *sheet = &sheets[p->sheet];
    const uint8_t *texels = sheet->buffer;
    const uint16_t *pal = tlut + NM_HUD_SHEET_BANK(p->sheet) * 16;
    uint16_t *dst = out->buffer;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            unsigned rs = 0, gs = 0, bs = 0, n = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    int tx = (int)((x + (sx + 0.5f) / 4) / r), ty = (int)((y + (sy + 0.5f) / 4) / r);
                    if (tx >= p->width) tx = p->width - 1;
                    if (ty >= p->height) ty = p->height - 1;
                    const unsigned ux = p->u + tx, uy = p->v + ty;
                    const uint8_t byte = texels[(uy * sheet->width + ux) / 2];
                    const uint16_t c = pal[(ux & 1) ? byte & 15 : byte >> 4];
                    if (!(c & 1)) continue;
                    rs += c >> 11 & 31; gs += c >> 6 & 31; bs += c >> 1 & 31; ++n;
                }
            dst[y * (out->stride / 2) + x] = n >= 8 ? (uint16_t)((rs / n) << 11 | (gs / n) << 6 | (bs / n) << 1 | 1) : 0;
        }
    }
    data_cache_hit_writeback(out->buffer, out->stride * H);
    return out;
}

void hud_draw(void) {
    if (!loaded) return;
    static nm_hud_quad_t quads[NM_HUD_MAX_QUADS];
    const unsigned count = nm_hud_quads(&hud, quads, hud_sincos);
    rdpq_set_mode_standard();
    rdpq_mode_alphacompare(1);
    rdpq_mode_filter(FILTER_POINT);
    rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    int tlut_mode = -1;
    for (unsigned i = 0; i < count; ++i) {
        const nm_hud_quad_t *q = &quads[i];
        if (nm_race_solo && q->sprite == NM_HUD_BIG_SLASH) continue;
        const nm_hud_sprite_t *p = nm_hud_sprites + q->sprite;
        const float sw = (float)nm_hud_sheets[q->sheet][0], sh = (float)nm_hud_sheets[q->sheet][1];
        float xy[4][2];
        hud_place(q, xy);
        const surface_t *sm = (q->turn[0] == 1.0f && q->turn[1] == 0.0f) ? small_sprite(q->sprite) : NULL;
        if (sm) {
            /* Corners 0 and 3 are opposite (bit 1: width, bit 0: height). The reduced sprite, about 1:1,
             * in bands of rows that fit TMEM. */
            if (tlut_mode != 0) { rdpq_mode_tlut(TLUT_NONE); tlut_mode = 0; }
            float s0 = (q->uv[0][0] * sw - p->u) / p->width * sm->width, t0 = (q->uv[0][1] * sh - p->v) / p->height * sm->height;
            float s1 = (q->uv[3][0] * sw - p->u) / p->width * sm->width, t1 = (q->uv[3][1] * sh - p->v) / p->height * sm->height;
            if (fabsf(fabsf(xy[3][0] - xy[0][0]) - fabsf(s1 - s0)) < 1.0f && fabsf(fabsf(xy[3][1] - xy[0][1]) - fabsf(t1 - t0)) < 1.0f) {
                /* At its own size (all but the stretched panel): whole texels on whole pixels, 1:1. */
                s0 = roundf(s0); s1 = roundf(s1); t0 = roundf(t0); t1 = roundf(t1);
                xy[0][0] = roundf(xy[0][0]); xy[0][1] = roundf(xy[0][1]);
                xy[3][0] = xy[0][0] + copysignf(fabsf(s1 - s0), xy[3][0] - xy[0][0]);
                xy[3][1] = xy[0][1] + copysignf(fabsf(t1 - t0), xy[3][1] - xy[0][1]);
            }
            const unsigned pitch = (sm->width * 2 + 7) & ~7u, rows = 4096 / pitch;
            for (unsigned r = 0; r < sm->height; r += rows) {
                const unsigned n = sm->height - r < rows ? sm->height - r : rows;
                rdpq_tex_upload_sub(TILE0, sm, NULL, 0, r, sm->width, r + n);
                const float ya = xy[0][1] + (xy[3][1] - xy[0][1]) * r / sm->height;
                const float yb = xy[0][1] + (xy[3][1] - xy[0][1]) * (r + n) / sm->height;
                rdpq_texture_rectangle_scaled(TILE0, xy[0][0], ya, xy[3][0], yb,
                                              s0, t0 + (t1 - t0) * r / sm->height, s1, t0 + (t1 - t0) * (r + n) / sm->height);
            }
        } else {
            /* Turned sprites (the map's markers, the needle): two triangles from the sheet, point sampled. */
            if (tlut_mode != 1) {
                rdpq_mode_tlut(TLUT_RGBA16);
                rdpq_tex_upload_tlut(tlut, 0, banks * 16 > 256 ? 256 : banks * 16);
                tlut_mode = 1;
            }
            rdpq_texparms_t parms = { .palette = (int)NM_HUD_SHEET_BANK(q->sheet) };
            rdpq_tex_upload_sub(TILE0, &sheets[q->sheet], &parms, p->u, p->v, p->u + p->width, p->v + p->height);
            float v[4][5];
            for (int c = 0; c < 4; ++c) {
                v[c][0] = xy[c][0]; v[c][1] = xy[c][1];
                v[c][2] = q->uv[c][0] * sw; v[c][3] = q->uv[c][1] * sh; v[c][4] = 1.0f;
            }
            rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[3]);
            rdpq_triangle(&TRIFMT_TEX, v[0], v[3], v[2]);
        }
    }
}
