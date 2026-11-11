/* The select screens: game/select_screen.h.
 *
 * The logic is upstream's (include/select.h: nm_select_tick, the arcade's phase 18 and its select object, one
 * call per 57.5 Hz tick); what is drawn in each state follows upstream's code/render/ui/select_render.c:
 *   0-5   course select: layer 2, the maps (the cursor's lit), the highlight ring (blinking in state 3), the
 *         three panels (the cursor's blinking while choosing), layer 0, the timer (states 0-4);
 *   6-13  transmission select: layer 2, the chosen course's small map, the ring (states 8-11), the two panels,
 *         layer 0, the CAR SELECT arrow, the timer (state 9);
 *   14-16 GENTLEMEN START YOUR ENGINES, the course photo from state 16.
 * As upstream's, the arcade's wipes and fades (states 4-7, 12-13) are cut, the screens hold for the same ticks;
 * the transmission screen's two turning cars (3D in the arcade) are not drawn yet.
 *
 * Pad (upstream's select_mode.c proposal): left and right (stick or D-pad) move the choice, A or START
 * confirms. The select is fed the wheel position of the choice: 0, 64, 127 for the courses' slots (the
 * arcade's ranges <= 0, 1..108, > 108), 0 and 127 for automatic and manual (<= 30, > 30). */
#include <libdragon.h>
#include <math.h>
#include "select_screen.h"
#include "screen2d.h"
#include "render.h"
#include "sound.h"
#include "select.h"
#include "audio/music_select.h"

#define TICK_HZ 57.5242
#define K (320.0f / 496.0f)

enum {
    ROLE_COURSE_BG = 1, ROLE_COURSE_FG, ROLE_TRANS_BG, ROLE_TRANS_FG, ROLE_GENT_TEXT, ROLE_GENT_PHOTO,
    ROLE_COURSE_RING = 8, ROLE_TRANS_RING = 9, ROLE_COURSE_PANEL = 16, ROLE_TRANS_PANEL = 24, ROLE_DIGIT = 32,
    ROLE_DIGIT_BLANK = 42, ROLE_ARROW = 48, ROLE_SMALL_MAP = 52, ROLE_MAP = 56
};

int select_autopilot;

static int n64(float arcade) { return (int)lrintf(arcade * K); }

static void draw(const screen2d_t *art, const nm_select_t *s, uint32_t counter) {
    const unsigned st = s->state, blink = (counter & 7u) > 4u, odd = counter & 1u;
    const int16_t *anchor = art->data;
    int digits = 0;
    render_begin_2d();
    rdpq_set_mode_copy(false);
    if (st <= 5) {
        screen2d_draw(art, ROLE_COURSE_BG, 0, 0);
        rdpq_set_mode_copy(true);
        for (unsigned slot = 0; slot < 3; ++slot) screen2d_draw(art, ROLE_MAP + 2 * slot + (slot == s->slot), 0, 0);
        if (st <= 2 || (st == 3 && odd))
            screen2d_draw(art, ROLE_COURSE_RING, n64(s->frame[0] - anchor[0]), n64(s->frame[1] - anchor[1]));
        for (unsigned slot = 0; slot < 3; ++slot)
            screen2d_draw(art, ROLE_COURSE_PANEL + 2 * slot + (slot == s->slot && blink && st <= 3), 0, 0);
        screen2d_draw(art, ROLE_COURSE_FG, 0, 0);
        digits = st <= 4;
    } else if (st <= 13) {
        screen2d_draw(art, ROLE_TRANS_BG, 0, 0);
        rdpq_set_mode_copy(true);
        const unsigned cursor = st >= 8 ? s->slot : 0;
        screen2d_draw(art, ROLE_SMALL_MAP + (s->chosen < 3 ? s->chosen : 0u), 0, 0);
        if ((st >= 8 && st <= 10) || (st == 11 && odd))
            screen2d_draw(art, ROLE_TRANS_RING, n64(s->frame[0] - anchor[2]), n64(s->frame[1] - anchor[3]));
        for (unsigned slot = 0; slot < 2; ++slot)
            screen2d_draw(art, ROLE_TRANS_PANEL + 2 * slot + (st >= 8 && slot == cursor && blink && st <= 11), 0, 0);
        screen2d_draw(art, ROLE_TRANS_FG, 0, 0);
        screen2d_draw(art, ROLE_ARROW + (cursor & 1u), 0, 0);
        digits = st == 9;
    } else {
        screen2d_draw(art, ROLE_GENT_TEXT, 0, 0);
        rdpq_set_mode_copy(true);
        if (st == 16) screen2d_draw(art, ROLE_GENT_PHOTO, 0, 0);
    }
    if (digits) {
        /* The timer, +56 >> 6, right-aligned at the arcade's (432, 24) and (456, 24); the tens blank under 10. */
        const unsigned value = s->timer >> 6;
        const unsigned glyph[2] = { value >= 10u ? (value / 10u) % 10u : 10u, value % 10u };
        const int y = (int)lrintf(24 * K - (384 * K - 240) / 2);
        for (unsigned place = 0; place < 2; ++place)
            screen2d_draw(art, ROLE_DIGIT + glyph[place], n64(432.0f + 24.0f * place), y);
    }
    render_end();
}

int select_run(unsigned *course, unsigned *transmission) {
    screen2d_t art;
    if (!screen2d_load(&art, "rom:/select.t2d")) return 0;
    if (art.data_count < 4) { screen2d_free(&art); return 0; }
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
        joypad_poll();
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        const joypad_inputs_t pad = joypad_get_inputs(JOYPAD_PORT_1);
        int step = pressed.d_left ? -1 : pressed.d_right ? 1 : 0;
        if (stick_armed && pad.stick_x <= -40) { step = -1; stick_armed = 0; }
        if (stick_armed && pad.stick_x >= 40) { step = 1; stick_armed = 0; }
        if (pad.stick_x > -20 && pad.stick_x < 20) stick_armed = 1;
        const unsigned choices = s.state <= 1 ? 3u : 2u;
        if (step < 0 && wanted) --wanted;
        if (step > 0 && wanted + 1 < choices) ++wanted;
        if (pressed.a || pressed.start) confirm = 1;
        if (select_autopilot) {   /* the flow test (no pad): Advanced, then manual */
            if (counter == 30 || counter == 600) wanted = 1;
            if (counter == 60 || counter == 660) confirm = 1;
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
                screen2d_free(&art);
                return 0;
            }
            for (unsigned i = 0; i < out.sounds; ++i) sound_command(out.sound[i]);
            if (s.phase == 19) {
                *course = s.course;
                *transmission = s.transmission;
                debugf("GAME select: course %u, %s, after %lu ticks\n", s.course,
                       s.transmission ? "manual" : "automatic", (unsigned long)counter);
                screen2d_free(&art);
                return 1;
            }
        }
        draw(&art, &s, counter);
        sound_update();
    }
}
