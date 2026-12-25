/* The select screens: game/select_screen.h.
 *
 * The logic is upstream's (include/select.h: nm_select_tick, the arcade's phase 18 and its select object, one
 * call per 57.5 Hz tick); what is drawn in each state follows upstream's code/render/ui/select_render.c:
 *   0-5   course select: layer 2, the maps (the cursor's lit), the highlight ring (blinking in state 3), the
 *         three panels (the cursor's blinking while choosing), layer 0, the timer (states 0-4);
 *   6-13  transmission select: layer 2, the chosen course's small map, the ring (states 8-11), the two panels,
 *         layer 0, the CAR SELECT arrow, the timer (state 9);
 *   14-16 GENTLEMEN START YOUR ENGINES, the course photo from state 16.
 * The arcade's wipes and palette fades between the screens (states 5-7, 12-13) are drawn as fades to black,
 * with the same ticks. The transmission screen's two turning cars are the arcade's models where it draws them
 * (traced: tools/scene/convert_select_cars.py), turned by the select's spin, drawn by the renderer between the
 * screen's back and front art.
 *
 * Pad (upstream's select_mode.c proposal): left and right (stick or D-pad) move the choice, A or START
 * confirms. The select is fed the wheel position of the choice: 0, 64, 127 for the courses' slots (the
 * arcade's ranges <= 0, 1..108, > 108), 0 and 127 for automatic and manual (<= 30, > 30). */
#include <libdragon.h>
#include <math.h>
#include <string.h>
#include "select_screen.h"
#include "game_settings.h"
#include "rumble.h"
#include "screen2d.h"
#include "render.h"
#include "sound.h"
#include "attract_layer.h"
#include "select.h"
#include "audio/music_select.h"

#define TICK_HZ 57.5242
/* The transmission screen's centre row as the renderer takes it (render_frame_t.centre_y: 384 + 128 - the
 * screen row of the view's axis), from the arcade's picture. */
#ifndef SELECT_CARS_CENTRE
#define SELECT_CARS_CENTRE 310.0f
#endif

enum {
    ROLE_COURSE_BG = 1, ROLE_COURSE_FG, ROLE_TRANS_BG, ROLE_TRANS_FG, ROLE_GENT_TEXT, ROLE_GENT_PHOTO,
    ROLE_COURSE_RING = 8, ROLE_TRANS_RING = 9, ROLE_COURSE_PANEL = 16, ROLE_TRANS_PANEL = 24, ROLE_DIGIT = 32,
    ROLE_DIGIT_BLANK = 42, ROLE_ARROW = 48, ROLE_SMALL_MAP = 52, ROLE_MAP = 56
};

enum { PLAYER_ROW = 8 };   /* the character row of whose choice it is */

int select_autopilot;
int select_spin_override = -1;

/* Arcade pixels to the N64's screen as the art is scaled (tools/scene/convert_select.py SX, SY: the arcade's
 * 496x384 filling the 4:3 picture, as its monitor shows it), across and down. */
static int n64x(float arcade) { return (int)lrintf(arcade * (320.0f / 496.0f)); }
static int n64y(float arcade) { return (int)lrintf(arcade * (240.0f / 384.0f)); }

/* ---- the transmission screen's cars (tools/scene/convert_select_cars.py) ---- */

static struct {
    uint8_t *file;
    unsigned count;
    float focus, lights[2][3], angle0, per_unit, spin0, pos[2][3];
    const uint8_t *parts;
} cars;

static float bef(const uint8_t *p) {
    const uint32_t u = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    float f; memcpy(&f, &u, 4); return f;
}

static int cars_load(void) {
    int size;
    cars.file = asset_load("rom:/selcars.scr", &size);
    if (!cars.file || memcmp(cars.file, "SCR1", 4)) { free(cars.file); cars.file = NULL; return 0; }
    const uint8_t *p = cars.file + 8;
    cars.count = (unsigned)(cars.file[4] << 8 | cars.file[5]);
    cars.focus = bef(p); p += 4;
    for (int c = 0; c < 2; ++c) for (int a = 0; a < 3; ++a, p += 4) cars.lights[c][a] = bef(p);
    cars.angle0 = bef(p); cars.per_unit = bef(p + 4); cars.spin0 = bef(p + 8); p += 12;
    for (int c = 0; c < 2; ++c) for (int a = 0; a < 3; ++a, p += 4) cars.pos[c][a] = bef(p);
    cars.parts = p;
    if ((unsigned)size < (unsigned)(p - cars.file) + cars.count * 52u) { free(cars.file); cars.file = NULL; return 0; }
    render_set_weather(RENDER_CLEAR);   /* the cars on show, whatever the races' weather */
    render_set_mirror(0);
    render_actors("rom:/selcars.act");
    return 1;
}

static void cars_free(void) { free(cars.file); cars.file = NULL; }

/* The parts at spin `spin`, the cursor's car lit and the other in the dark (the lights as recorded with the cursor on 0): each car's frame turned about its vertical axis, times the part's pose in it. */
static unsigned cars_objects(uint16_t spin, unsigned cursor, render_object_t *out) {
    float d = (float)(int16_t)(uint16_t)(spin - (uint16_t)cars.spin0);
    const float a = cars.angle0 + cars.per_unit * d, c = cosf(a), sn = sinf(a);
    unsigned n = 0;
    for (unsigned i = 0; i < cars.count && n < RENDER_MAX_OBJECTS; ++i) {
        const uint8_t *p = cars.parts + 52 * i;
        const unsigned car = p[2] & 1;
        float L[12];
        for (int k = 0; k < 12; ++k) L[k] = bef(p + 4 + 4 * k);
        /* C = [Ry(a) | pos]: col0 (c, 0, -s), col1 (0, 1, 0), col2 (s, 0, c). */
        const float C[12] = { c, 0, -sn, 0, 1, 0, sn, 0, c, cars.pos[car][0], cars.pos[car][1], cars.pos[car][2] };
        render_object_t *o = &out[n++];
        o->mesh = (uint16_t)(p[0] << 8 | p[1]);
        o->light = car == cursor ? 1 : 2;
        for (int col = 0; col < 4; ++col)
            for (int r = 0; r < 3; ++r) {
                float v = col == 3 ? C[9 + r] : 0.0f;
                for (int k = 0; k < 3; ++k) v += C[3 * k + r] * L[3 * col + k];
                o->matrix[3 * col + r] = v;
            }
    }
    return n;
}

/* ---- drawing ---- */

typedef struct { const screen2d_t *art; const nm_select_t *s; uint32_t counter; } view_t;
static unsigned driver;   /* multiplayer: whose transmission it is, 0 or 1 */

/* The screen darkened by `a` (0..1): the arcade's fades between the screens, as a fade to black. */
static void darken(float a) {
    if (a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    screen2d_darken((uint8_t)(a * 255.0f));
}

static void timer_digits(const view_t *v) {
    /* The timer, +56 >> 6, right-aligned at the arcade's (432, 24) and (456, 24); the tens blank under 10. */
    const unsigned value = v->s->timer >> 6;
    const unsigned glyph[2] = { value >= 10u ? (value / 10u) % 10u : 10u, value % 10u };
    const int y = n64y(24);
    screen2d_mode(1);
    for (unsigned place = 0; place < 2; ++place)
        screen2d_draw(v->art, ROLE_DIGIT + glyph[place], n64x(432.0f + 24.0f * place), y);
}

static void course_screen(const view_t *v) {
    const nm_select_t *s = v->s;
    const unsigned st = s->state, blink = (v->counter & 7u) > 4u, odd = v->counter & 1u;
    const int16_t *anchor = v->art->data;
    screen2d_mode(0);
    screen2d_draw(v->art, ROLE_COURSE_BG, 0, 0);
    screen2d_mode(1);
    for (unsigned slot = 0; slot < 3; ++slot) screen2d_draw(v->art, ROLE_MAP + 2 * slot + (slot == s->slot), 0, 0);
    if (st <= 2 || (st == 3 && odd))
        screen2d_draw(v->art, ROLE_COURSE_RING, n64x(s->frame[0] - anchor[0]), n64y(s->frame[1] - anchor[1]));
    for (unsigned slot = 0; slot < 3; ++slot)
        screen2d_draw(v->art, ROLE_COURSE_PANEL + 2 * slot + (slot == s->slot && blink && st <= 3), 0, 0);
    screen2d_draw(v->art, ROLE_COURSE_FG, 0, 0);
    if (st <= 4) timer_digits(v);
    if (st == 5) darken(s->fade / 500.0f);   /* state 5: +54 from 0 to 500, 25 a tick */
}

/* The transmission screen under its cars: layer 2, the small map, the ring, the panels. */
static void trans_back(void *arg) {
    const view_t *v = arg;
    const nm_select_t *s = v->s;
    const unsigned st = s->state, blink = (v->counter & 7u) > 4u, odd = v->counter & 1u;
    const int16_t *anchor = v->art->data;
    const unsigned cursor = st >= 8 ? s->slot : 0;
    screen2d_mode(0);
    screen2d_draw(v->art, ROLE_TRANS_BG, 0, 0);
    screen2d_mode(1);
    screen2d_draw(v->art, ROLE_SMALL_MAP + (s->chosen < 3 ? s->chosen : 0u), 0, 0);
    if ((st >= 8 && st <= 10) || (st == 11 && odd))
        screen2d_draw(v->art, ROLE_TRANS_RING, n64x(s->frame[0] - anchor[2]), n64y(s->frame[1] - anchor[3]));
    for (unsigned slot = 0; slot < 2; ++slot)
        screen2d_draw(v->art, ROLE_TRANS_PANEL + 2 * slot + (st >= 8 && slot == cursor && blink && st <= 11), 0, 0);
}

/* Over them: layer 0, the CAR SELECT arrow, the timer, the fades (in: states 6-7, out: 12-13). */
static void trans_front(void *arg) {
    const view_t *v = arg;
    const nm_select_t *s = v->s;
    const unsigned st = s->state, cursor = st >= 8 ? s->slot : 0;
    screen2d_mode(1);
    screen2d_draw(v->art, ROLE_TRANS_FG, 0, 0);
    screen2d_draw(v->art, ROLE_ARROW + (cursor & 1u), 0, 0);
    if (st == 9) timer_digits(v);
    if (settings.multiplayer) attract_layer_text(driver ? "PLAYER 2" : "PLAYER 1", PLAYER_ROW);
    if (st == 6) darken(1.0f);
    else if (st == 7) darken(s->fade / 10.0f);       /* +54 from 10 down, a tick each */
    else if (st == 12) darken(0.0f);
    else if (st == 13) darken(s->fade / 500.0f);
}

static void draw(const screen2d_t *art, const nm_select_t *s, uint32_t counter) {
    view_t v = { art, s, counter };
    const unsigned st = s->state;
    if (st >= 6 && st <= 13 && cars.file) {
        static render_object_t objects[RENDER_MAX_OBJECTS];
        render_frame_t f = { 0 };
        f.view[0] = f.view[4] = f.view[8] = 1.0f;   /* the cars' matrices are object-to-view already */
        f.focus = cars.focus;
        f.centre_y = SELECT_CARS_CENTRE;
        f.fit = 2;   /* the arcade's screen filling the picture, as the art */
        f.objects = objects;
        f.object_count = cars_objects(select_spin_override >= 0 ? (uint16_t)select_spin_override : s->spin,
                                      st >= 8 ? s->slot : 0, objects);
        memcpy(f.lights, cars.lights, sizeof f.lights);
        f.background = trans_back; f.background_arg = &v;
        f.overlay = trans_front; f.overlay_arg = &v;
        render_begin(&f);
        render_end();
        return;
    }
    render_begin_2d();
    if (st <= 5) course_screen(&v);
    else if (st <= 13) { trans_back(&v); trans_front(&v); }
    else {
        screen2d_mode(0);
        screen2d_draw(art, ROLE_GENT_TEXT, 0, 0);
        screen2d_mode(1);
        if (st == 16) screen2d_draw(art, ROLE_GENT_PHOTO, 0, 0);
    }
    render_end();
}

/* MIRROR MODE: the course select's three maps, each in its place. */
static void maps_mirror(screen2d_t *art) {
    for (unsigned i = 0; i < art->count; ++i) {
        const screen2d_part_t *p = &art->parts[i];
        if (p->role < ROLE_MAP || p->role >= ROLE_MAP + 6) continue;
        const surface_t *m = &p->image;
        for (unsigned y = 0; y < m->height; ++y) {
            uint16_t *row = (uint16_t *)((uint8_t *)m->buffer + y * m->stride);
            for (unsigned x = 0, z = m->width - 1u; x < z; ++x, --z) { const uint16_t c = row[x]; row[x] = row[z]; row[z] = c; }
        }
        data_cache_hit_writeback(m->buffer, m->height * m->stride);
    }
}

int select_run(unsigned *course, unsigned transmission[2], int *pounding) {
    static screen2d_t art;
    if (!screen2d_load(&art, game_country() == 1 ? "rom:/jp/select.t2d" : "rom:/select.t2d")) return 0;
    if (art.data_count < 4) { screen2d_free(&art); return 0; }
    if (!cars_load()) debugf("GAME select: no cars for the transmission screen\n");
    if (settings.mirror) maps_mirror(&art);
    driver = 0;
    if (settings.multiplayer) attract_layer_load();
    nm_select_t s;
    nm_select_enter(&s);
    sound_command(NM_MUSIC_GAME_START);   /* 2850: phase 12, the credit */
    unsigned wanted = 0, confirm = 0, stick_armed = 1;
    int32_t previous_steer = 0;
    uint32_t counter = 0;
    const uint64_t start = get_ticks();
    uint64_t ticks_done = 0;
    debugf("GAME select\n");
    for (;;) {
        game_poll();
        const joypad_port_t port = driver ? JOYPAD_PORT_2 : JOYPAD_PORT_1;
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(port);
        const joypad_inputs_t pad = joypad_get_inputs(port);
        const joypad_buttons_t held = joypad_get_buttons_held(port);
        if (s.state >= 6 &&   /* from the transmission screen on */
            (held.c_left || held.c_up || held.c_right || held.c_down || select_autopilot)) *pounding = 1;
        int step = pressed.d_left ? -1 : pressed.d_right ? 1 : 0;
        if (stick_armed && pad.stick_x <= -40) { step = -1; stick_armed = 0; }
        if (stick_armed && pad.stick_x >= 40) { step = 1; stick_armed = 0; }
        if (pad.stick_x > -20 && pad.stick_x < 20) stick_armed = 1;
        const unsigned choices = s.state <= 1 ? 3u : 2u;
        const unsigned was = wanted;
        if (step < 0 && wanted) --wanted;
        if (step > 0 && wanted + 1 < choices) ++wanted;
        const int choosing = s.state == 1 || s.state == 9;
        if (choosing && wanted != was) game_rumble_jolt(driver, 6, 60);
        if (pressed.a || pressed.start) { confirm = 1; if (choosing) game_rumble_jolt(driver, 8, 180); }
        if (select_autopilot) {   /* the flow test (no pad): that course (from 1), then manual */
            wanted = s.state < 8 ? (unsigned)select_autopilot - 1 : 1;
            if (counter > (s.state < 8 ? 60u : 660u)) confirm = 1;
        }
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        for (unsigned k = 0; k < 4 && ticks_done < due; ++k, ++ticks_done) {
            if (s.state == 8) wanted = 0;   /* the arcade's slot restarts at automatic */
            static const int32_t course_steer[3] = { 0, 64, 127 };
            const int32_t steer = s.state <= 1 ? course_steer[wanted < 3 ? wanted : 0] : wanted ? 127 : 0;
            const int accepting = s.state == 1 || s.state == 9;
            nm_select_input_t in = { steer, previous_steer, (uint8_t)(accepting && confirm), 0 };
            confirm = 0;   /* a press outside the two choosing states is not kept for them */
            previous_steer = steer;
            nm_select_output_t out;
            ++counter;
            if (!nm_select_tick(&s, &in, counter, &out)) {
                debugf("GAME select rejected tick %lu\n", (unsigned long)counter);
                screen2d_free(&art); cars_free();
                return 0;
            }
            for (unsigned i = 0; i < out.sounds; ++i) {
                sound_command(out.sound[i]);
                if (out.sound[i] == 0x9e037f) for (unsigned pad = 0; pad <= driver; ++pad) game_rumble_rev(pad);   /* the engines */
            }
            if (s.state == 12 && settings.multiplayer && !driver) {   /* the choice again, for the second driver */
                transmission[0] = s.transmission;
                driver = 1;
                s.state = 8; s.timer = NM_SELECT_TIMER;
                s.phase_timer += NM_SELECT_TIMER + 160;   /* and as long again */
            }
            if (s.phase == 19) {
                *course = s.course;
                transmission[driver] = s.transmission;
                debugf("GAME select: course %u, %s, after %lu ticks\n", s.course,
                       s.transmission ? "manual" : "automatic", (unsigned long)counter);
                screen2d_free(&art); cars_free();
                return 1;
            }
        }
        draw(&art, &s, counter);
        sound_update();
    }
}
