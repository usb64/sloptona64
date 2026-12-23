/* The Sega Saturn adverts: game/advert.h. The arcade's script (228860; tools/scene/convert_adverts.py turned it and its
 * pages into rom:/advertN.t2d): each step puts a page beside the one in sight, and the layer slides left to it by 8
 * pixels a tick; the last page comes together from both sides, line by line. */
#include <libdragon.h>
#include <string.h>
#include "advert.h"
#include "screen2d.h"
#include "sound.h"

enum { PAGE = 512, SLIDE = 8, WIPE = 32, MAX_STEPS = 12 };   /* arcade pixels */
#define SCALE (320.0f / 496.0f)                              /* its 496 across our 320 */

typedef struct { int16_t wait, wipe; uint32_t sound; const int16_t *panels; unsigned panel_count; } step_t;

static screen2d_t art;
static step_t steps[MAX_STEPS];
static unsigned step_count;
static unsigned step;     /* the step whose page is in sight or arriving, from 1; 0 before the first */
static int left, wait;    /* arcade pixels until that page is in place; ticks until the next step */

int advert_load(unsigned which) {
    advert_free();   /* a run left by the reboot */
    if (!screen2d_load(&art, which == 2 ? "rom:/advert2.t2d" : "rom:/advert1.t2d")) return 0;
    const int16_t *d = art.data, *end = d + art.data_count;
    step_count = d < end ? (unsigned)*d++ : 0;
    if (!step_count || step_count > MAX_STEPS) { advert_free(); return 0; }
    for (unsigned i = 0; i < step_count; ++i) {
        if (end - d < 5 || d[4] < 0 || end - d < 5 + 4 * d[4]) { advert_free(); return 0; }
        steps[i] = (step_t){ d[0], d[1], (uint32_t)(uint16_t)d[2] << 16 | (uint16_t)d[3], d + 5, (unsigned)d[4] };
        d += 5 + 4 * d[4];
    }
    step = 0; left = wait = 0;
    return 1;
}

void advert_free(void) {
    screen2d_free(&art);
    step_count = 0;
}

void advert_tick(void) {
    if (!step_count) return;
    if (!left) {
        if (wait) { if (wait > 0) --wait; return; }   /* negative: held to the end */
        if (step == step_count) return;
        const step_t *s = &steps[step++];
        left = PAGE; wait = s->wait;
        if (s->sound) sound_command(s->sound);
    }
    left -= steps[step - 1].wipe ? WIPE : SLIDE;
}

static int px(int arcade) { return (int)(arcade * SCALE + (arcade < 0 ? -0.5f : 0.5f)); }

static void panel_piece(int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (x1 > 320) x1 = 320;
    if (x0 < x1) rdpq_fill_rectangle(screen2d_x(x0), screen2d_y(y0), screen2d_x(x1), screen2d_y(y1));
}

/* Step n's page at x; wiped: its even lines there, its odd ones as far to the other side. */
static void draw_page(unsigned n, int x, int wiped) {
    const step_t *s = &steps[n - 1];
    if (s->panel_count) {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_set_prim_color(RGBA32(255, 255, 255, 128));   /* the arcade's: every other pixel white */
        for (unsigned i = 0; i < s->panel_count; ++i) {
            const int16_t *r = s->panels + 4 * i;
            if (!wiped) { panel_piece(r[0] + x, r[1], r[2] + x, r[3]); continue; }
            for (int y = r[1]; y < r[3]; ++y) { const int dx = y & 1 ? -x : x; panel_piece(r[0] + dx, y, r[2] + dx, y + 1); }
        }
    }
    screen2d_mode(1);
    if (wiped) screen2d_draw_wiped(&art, n, 0, 0, x); else screen2d_draw(&art, n, x, 0);
}

void advert_draw(void) {
    if (!step) return;
    const int wiped = steps[step - 1].wipe && left;
    if (step > 1 && left) draw_page(step - 1, px(left) - px(PAGE), wiped);   /* a page is px(PAGE) wide: no gap */
    draw_page(step, px(left), wiped);
}
