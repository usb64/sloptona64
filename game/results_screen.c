/* The podium's 2D screen and the results: game/results_screen.h.
 *
 * Podium (upstream include/podium.h, code/render/ui/podium_render.c): the timer runs 1600 down to below 0;
 * at k = 1598 - timer the staff photo zooms in from k 1213 (scale 0.29 + 0.05 min(n, 26), n from 40 down),
 * the background shows once the timer is at most 383, the SEGA and AM2 logos from k 1408, PRESENTED BY from
 * 1409, the banner all along; layer A (banner, logos, text) is wiped (row scroll) while the timer runs 40..0
 * and erased from k 1570. The cinematic before the photo (the field on the course) is main.c's run_victory, the
 * banner over it (its own small file, podium.t2d: the rest of the art does not fit beside the course).
 *
 * Results (upstream code/gameplay/results.c): the labels slide in (scroll 512 down by 16 a tick), the rank's
 * announcements play at their countdowns, at countdown 576 the GAME OVER music starts and the eight letters
 * fly (nm_result_playback_step); over at countdown 128. Letters: 32x32 quads at T(x, -0.01, y) S(1.2)
 * Ry(-other) Rz(-angle), projected with focus 280 about (248, 240) (the arcade's frames). Not drawn: the
 * penalty layouts (a race's penalty never comes here yet). */
#include <libdragon.h>
#include <math.h>
#include "results_screen.h"
#include "screen2d.h"
#include "quad3d.h"
#include "sound.h"
#include "game_settings.h"
#include "result_actor_data.h"

#define K (320.0f / 496.0f)
#define CROP ((384.0f * K - 240.0f) / 2.0f)

enum {
    ROLE_BACKGROUND = 1, ROLE_PHOTO, ROLE_SEGA, ROLE_AM2, ROLE_TEXT, ROLE_BANNER,
    ROLE_FIXED = 8, ROLE_RANK = 16, ROLE_GLYPH = 144, ROLE_LETTER = 176
};
enum {
    PODIUM_TIMER = 1600, PODIUM_SPAWN_TIMER = 1598, PHOTO_FROM = 1213, PHOTO_STEPS = 40, LOGOS_FROM = 1408,
    TEXT_FROM = 1409, BANNER_ROWS = 49, LAYER_A_UNTIL = 1570, BACKGROUND_TIMER = 383, WIPE_FROM = 40
};

static screen2d_t art;

/* Upstream include/race.h's results timer (its name clashes with game/race.h): 800 ticks (608 with a penalty),
 * phase 29 once below 128. */
static uint32_t timeout_ticks(uint32_t penalty) { return penalty ? 608u : 800u; }
static unsigned timeout_timer(uint32_t *timer, uint32_t *penalty) {
    --*timer;
    if ((*timer & UINT32_C(0x80000000)) || *timer < 128) { *penalty = 0; return 29; }
    return 26;
}

int results_art_load(void) {
    if (art.file) return 1;
    if (!screen2d_load(&art, "rom:/results.t2d")) return 0;
    if (art.data_count < 16) { screen2d_free(&art); return 0; }
    return 1;
}

void results_art_free(void) { screen2d_free(&art); }

static int n64x(float arcade) { return (int)lrintf(arcade * K); }
static int n64y(float arcade) { return (int)lrintf(arcade * K - CROP); }

/* ---- the podium ---- */

void podium_screen_start(podium_screen_t *p) { p->timer = PODIUM_SPAWN_TIMER - PHOTO_FROM; }

static screen2d_t banner;
int podium_banner_load(void) { return screen2d_load(&banner, "rom:/podium.t2d"); }
void podium_banner_free(void) { screen2d_free(&banner); }
void podium_banner_draw(int32_t k) {
    if (!banner.file) return;
    screen2d_mode(1);
    screen2d_draw(&banner, ROLE_BANNER, 0, n64x(k < BANNER_ROWS - 1 ? 8.0f * (float)(BANNER_ROWS - 1 - k) : 0));
}

int podium_screen_tick(podium_screen_t *p) {
    --p->timer;
    if (p->timer == 10) sound_command(0x9e2d);    /* bc00 row 4: 9e2d4f (recorded at velocity 127) */
    return p->timer >= 0;
}

static void draw_photo(int32_t k) {
    const screen2d_part_t *photo = screen2d_part(&art, ROLE_PHOTO);
    if (!photo || k < PHOTO_FROM) return;
    const int32_t n = PHOTO_STEPS - (k - PHOTO_FROM) > 0 ? PHOTO_STEPS - (k - PHOTO_FROM) : 0;
    const float s = 0.29f + 0.05f * (float)(n < 26 ? n : 26);
    if (n == 0) {
        screen2d_mode(0);
        screen2d_draw(&art, ROLE_PHOTO, 0, 0);
        return;
    }
    rdpq_set_mode_standard();
    rdpq_mode_filter(settings.unfiltered ? FILTER_POINT : FILTER_BILINEAR);
    screen2d_draw_scaled(&art, ROLE_PHOTO, 248.0f * K, 196.0f * K - CROP, s / 0.29f);
}

static void draw_background(void) {
    screen2d_mode(0);
    screen2d_draw(&art, ROLE_BACKGROUND, 0, 0);
}

void podium_screen_draw(const podium_screen_t *p) {
    const int32_t t = p->timer, k = PODIUM_SPAWN_TIMER - t;
    if (t <= BACKGROUND_TIMER) draw_background();
    else rdpq_clear(RGBA32(0, 0, 0, 0));
    draw_photo(k);
    if (k >= LAYER_A_UNTIL) return;
    screen2d_mode(1);
    const int shift = t <= WIPE_FROM ? n64x(25.0f * (WIPE_FROM - t)) : 0;
    screen2d_draw_wiped(&art, ROLE_BANNER, 0, 0, shift);
    if (k >= LOGOS_FROM) { screen2d_draw_wiped(&art, ROLE_SEGA, 0, 0, shift); screen2d_draw_wiped(&art, ROLE_AM2, 0, 0, shift); }
    if (k >= TEXT_FROM) screen2d_draw_wiped(&art, ROLE_TEXT, 0, 0, shift);
}

/* ---- the results ---- */

void results_start(results_t *r, unsigned rank, uint32_t clock, int16_t best, int after_podium) {
    memset(r, 0, sizeof *r);
    r->rank = rank < 42 ? rank : 41;
    r->clock = clock;
    r->best = best;
    r->after_podium = (unsigned)after_podium;
    r->mode = (unsigned)nm_result_playback_init(&r->playback, nm_result_initial,
        (int8_t)(rank < 128 ? (int)rank : (int)rank - 256), r->penalty, 0);
    r->scroll = r->mode == 1 ? 512 : 0;
    r->show_labels = r->mode == 1;
    r->timer = timeout_ticks(r->penalty);
    r->phase = 26;
    debugf("GAME results: rank %u, time %lu ticks, best lap %d\n", r->rank + 1, (unsigned long)clock, best);
}

void results_game_over(results_t *r) {
    memset(r, 0, sizeof *r);
    nm_result_playback_init(&r->playback, nm_result_initial, 0, 0, 0);
    r->mode = 2;      /* no labels: the letters from the next tick */
    r->quiet = 1;     /* no place announced */
    r->timer = 577;
    r->phase = 26;
    debugf("GAME over: no place\n");
}

int results_hold;

int results_tick(results_t *r, int start_held) {
    if (r->phase != 26) return 0;
    if (results_hold && r->timer == 140) return 1;   /* screenshots: GAME OVER at rest */
    r->phase = timeout_timer(&r->timer, &r->penalty);
    if (r->mode == 3) {
        int32_t countdown = (int32_t)r->timer;
        nm_result_playback_step(&r->playback, nm_result_keys[0], 21, nm_result_targets, 37, &countdown, start_held);
        r->timer = (uint32_t)countdown;
    } else {
        const unsigned effects = nm_result_wait_step(&r->mode, (int32_t)r->timer, &r->scroll);
        if ((effects & 4) && r->quiet < 2) sound_command(0xae1002);   /* GAME OVER */
        if ((effects & 2) && !r->quiet) {
            uint32_t command = 0;
            nm_result_announcement_step(nm_result_announcements[r->rank], nm_result_announcement_counts[r->rank],
                r->penalty, (int32_t)r->timer, &r->announcement, &command);
            if (command) sound_command(command);
        }
    }
    return r->phase == 26;
}

static void draw_labels(const results_t *r, unsigned half) {
    /* 8 x (x, y), arcade pixels; in a half: its own pixels, the place on the left and the times on the right. */
    static const int16_t in_half[16] = { 16, 8, 205, 14, 205, 62, 28, 41, 80, 41, 131, 77, 205, 34, 205, 82 };
    const int16_t *place = half ? in_half : art.data;
    const float scroll = r->scroll;
#define PLACE(i, along) (half ? place[2 * (i)] + n64x((along) + scroll) : n64x(place[2 * (i)] + (along) + scroll)), \
                        (half ? place[2 * (i) + 1] + 120 * ((int)half - 1) : n64y(place[2 * (i) + 1]))
    screen2d_mode(1);
    for (unsigned i = 0; i < 3; ++i) screen2d_draw(&art, ROLE_FIXED + i, PLACE(i, 0));
    for (unsigned j = 0; j < 3; ++j) screen2d_draw(&art, ROLE_RANK + 3 * r->rank + j, PLACE(3 + j, 0));
    const uint32_t times[2] = { r->clock, (uint32_t)(int32_t)r->best };
    for (unsigned t = 0; t < 2; ++t) {
        uint16_t glyphs[8];
        nm_result_time_glyphs(times[t], glyphs);
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned code = glyphs[i] & 255;
            if (code < 0x20 || code > 0x39) continue;
            screen2d_draw(&art, ROLE_GLYPH + code - 0x20, PLACE(6 + t, 16.0f * i));
        }
    }
#undef PLACE
}

/* The eight letters: T(x, -0.01, y) S(1.2) Ry(-other) Rz(-angle) (include/result_actor.h), about the arcade's
 * (248, 240); lit by how much they face the eye. */
static void draw_letters(const nm_result_actor_t *a, unsigned half) {
    quad3d_mode();
    for (unsigned part = 0; part < 8; ++part) {
        const screen2d_part_t *letter = screen2d_part(&art, ROLE_LETTER + part);
        if (!letter) continue;
        const float az = -a->angle[part] * (float)M_PI / 32768.0f, ay = -a->other_angle[part] * (float)M_PI / 32768.0f;
        const float cz = cosf(az), sz = sinf(az), cy = cosf(ay), sy = sinf(ay);
        const float m[12] = { 1.2f * cy * cz, 1.2f * sz, -1.2f * sy * cz,
                              -1.2f * cy * sz, 1.2f * cz, 1.2f * sy * sz,
                              1.2f * sy, 0, 1.2f * cy,
                              a->position[part].x, -0.01f, a->position[part].y };
        quad3d_draw(&letter->image, m, 248.0f, 240.0f, (uint8_t)(96 + 159 * fabsf(cy)), half);
    }
}

void results_draw(const results_t *r, unsigned half) {
    if (!art.file) return;
    if (r->after_podium) {
        draw_background();
        draw_photo(PODIUM_SPAWN_TIMER);
    }
    if (r->show_labels && !(half && r->mode == 3)) draw_labels(r, half);   /* no room for both in a half */
    if (r->mode == 3) draw_letters(&r->playback.actor, half);
}
