/* RESIZE SCREEN: game/resize.h. Seen at once: the picture itself moves (render_fit). */
#include <libdragon.h>
#include <string.h>
#include "resize.h"
#include "attract_layer.h"
#include "game_settings.h"
#include "render.h"
#include "save.h"
#include "sound.h"
#include "testopt.h"

/* In 640ths and 480ths of the screen: how far the picture may move, and each side come in or go out. Out by more, the
 * video signal has no room left at the top and the right. */
enum { MOVE = 32, IN = 60, OUT = 12 };
static render_fit_t fit;

void resize_load(void) {
    int8_t b[4];
    if (save_read(SAVE_SCREEN, b, sizeof b) && b[0] >= -MOVE && b[0] <= MOVE && b[1] >= -MOVE && b[1] <= MOVE &&
        b[2] >= -IN && b[2] <= OUT && b[3] >= -IN && b[3] <= OUT) fit = (render_fit_t){ b[0], b[1], b[2], b[3] };
    if (testopt("fit_w", 0)) fit.w = fit.h = (int8_t)testopt("fit_w", 0);
    render_fit(&fit);
}
static void resize_save(void) {
    const int8_t b[4] = { fit.x, fit.y, fit.w, fit.h };
    save_put(SAVE_SCREEN, b, sizeof b);
}
void resize_reset(void) {
    fit = (render_fit_t){ 0 };
    render_fit(&fit);
    resize_save();
}

static void step(int8_t *v, int by, int least, int most) {
    const int to = *v + by;
    *v = (int8_t)(to < least ? least : to > most ? most : to);
}

/* A frame `in` pixels in from the picture's edge, `wide` pixels thick. */
static void frame_line(int in, int wide, color_t colour) {
    const int side = in ? wide : wide + 4;   /* the video hardware blanks a line's first and last pixels */
    rdpq_set_fill_color(colour);
    const int x1 = 320 - in, y1 = 240 - in * 3 / 4, y0 = in * 3 / 4;
    rdpq_fill_rectangle(in, y0, x1, y0 + wide);
    rdpq_fill_rectangle(in, y1 - wide, x1, y1);
    rdpq_fill_rectangle(in, y0, in + side, y1);
    rdpq_fill_rectangle(x1 - side, y0, x1, y1);
}

void resize_run(const screen2d_t *back) {
    const render_fit_t before = fit;
    uint64_t held_since = get_ticks();
    debugf("GAME resize\n");
    for (;;) {
        const menu_input_t in = menu_input(MENU_REPEAT);
        const joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1), pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        if (in.leave) break;
        if (in.a) fit = (render_fit_t){ 0 };
        step(&fit.x, 2 * in.across, -MOVE, MOVE);
        step(&fit.y, 2 * in.down, -MOVE, MOVE);
        /* C: wider, narrower, taller, shorter; held, after 0.4 s as fast as the menus' repeat */
        const uint64_t now = get_ticks();
        int c = pressed.c_left || pressed.c_right || pressed.c_up || pressed.c_down;
        if (c || !(held.c_left || held.c_right || held.c_up || held.c_down)) held_since = now;
        else if (TIMER_MICROS(now - held_since) > 400000) { c = 1; held_since += TICKS_FROM_US(100000); }
        if (c) {
            step(&fit.w, held.c_right - held.c_left, -IN, OUT);
            step(&fit.h, held.c_up - held.c_down, -IN, OUT);
        }
        render_fit(&fit);

        render_begin_2d();
        menu_back(back);
        rdpq_set_mode_fill(RGBA32(255, 40, 40, 255));
        frame_line(0, 2, RGBA32(255, 40, 40, 255));      /* the picture's own edge */
        frame_line(16, 1, RGBA32(238, 180, 49, 255));    /* a twentieth in: what most televisions show */
        frame_line(32, 1, RGBA32(80, 200, 90, 255));     /* a tenth in: what every one shows */
        char size[40], place[40];
        snprintf(size, sizeof size, "WIDTH %d  HEIGHT %d", 640 + 2 * fit.w, 480 + 2 * fit.h);
        snprintf(place, sizeof place, "ACROSS %d  DOWN %d", fit.x, fit.y);
        const char *const line[] = { "RESIZE SCREEN", "RED: THE PICTURES EDGE", "YELLOW: MOST SCREENS SHOW", "GREEN: ALL SCREENS SHOW",
                                     size, place, "D PAD: MOVE", "C BUTTONS: STRETCH", "A: RESTORE DEFAULTS", "PUSH START" };
        static const uint8_t rows[] = { 6, 11, 14, 17, 21, 24, 28, 31, 34, 39 };
        attract_layer_lines(line, rows, sizeof rows);
        render_end();
        sound_update();
    }
    if (memcmp(&before, &fit, sizeof fit)) resize_save();
}
