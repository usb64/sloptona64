/* The race's controls, a driver each: game/controls.h. A map from button to action, the options menu's CHANGE CONTROLS
 * its screen: a picture of the controller (tools/menu_art.py), the chosen button lit on it. */
#include <libdragon.h>
#include <string.h>
#include "controls.h"
#include "attract_layer.h"
#include "game_settings.h"
#include "render.h"
#include "save.h"
#include "sound.h"
#include "testopt.h"

enum { BTN_A, BTN_B, BTN_Z, BTN_START, BTN_L, BTN_R, BTN_D_UP, BTN_D_DOWN, BTN_D_LEFT, BTN_D_RIGHT,
       BTN_C_UP, BTN_C_DOWN, BTN_C_LEFT, BTN_C_RIGHT, BUTTONS };
typedef struct { uint8_t action[BUTTONS], dpad; } controls_t;   /* dpad: it steers, and the stick's left and right do what its do */

static const controls_t DEFAULTS = { .action = {
    [BTN_A] = ACT_ACCEL, [BTN_B] = ACT_BRAKE, [BTN_Z] = ACT_BRAKE, [BTN_START] = ACT_PAUSE, [BTN_L] = ACT_DEBUG, [BTN_R] = ACT_FREECAM,
    [BTN_D_UP] = ACT_GEAR_UP, [BTN_D_DOWN] = ACT_GEAR_DOWN, [BTN_D_LEFT] = ACT_START, [BTN_D_RIGHT] = ACT_START,
    [BTN_C_LEFT] = ACT_VIEW1, [BTN_C_UP] = ACT_VIEW2, [BTN_C_RIGHT] = ACT_VIEW3, [BTN_C_DOWN] = ACT_VIEW4 } };
static controls_t controls[2];

/* Saved: a nibble a button, then what steers. */
enum { DRIVER_BYTES = 8 };
static void controls_save(void) {
    uint8_t b[2 * DRIVER_BYTES] = { 0 };
    for (unsigned d = 0; d < 2; ++d) {
        for (unsigned i = 0; i < BUTTONS; ++i) b[d * DRIVER_BYTES + i / 2] |= (uint8_t)(controls[d].action[i] << (i & 1 ? 0 : 4));
        b[d * DRIVER_BYTES + DRIVER_BYTES - 1] = controls[d].dpad;
    }
    save_put(SAVE_CONTROLS, b, sizeof b);
}
void controls_load(void) {
    uint8_t b[2 * DRIVER_BYTES];
    controls[0] = controls[1] = DEFAULTS;
    if (!save_read(SAVE_CONTROLS, b, sizeof b)) return;
    for (unsigned d = 0; d < 2; ++d) {
        for (unsigned i = 0; i < BUTTONS; ++i) {
            const unsigned a = b[d * DRIVER_BYTES + i / 2] >> (i & 1 ? 0 : 4) & 15;
            if (a < ACTIONS) controls[d].action[i] = (uint8_t)a;
        }
        controls[d].dpad = b[d * DRIVER_BYTES + DRIVER_BYTES - 1] & 1;
    }
}
void controls_reset(void) {
    controls[0] = controls[1] = DEFAULTS;
    controls_save();
}

static uint32_t buttons_of(joypad_buttons_t b) {
    return (uint32_t)b.a << BTN_A | (uint32_t)b.b << BTN_B | (uint32_t)b.z << BTN_Z | (uint32_t)b.start << BTN_START |
           (uint32_t)b.l << BTN_L | (uint32_t)b.r << BTN_R | (uint32_t)b.d_up << BTN_D_UP | (uint32_t)b.d_down << BTN_D_DOWN |
           (uint32_t)b.d_left << BTN_D_LEFT | (uint32_t)b.d_right << BTN_D_RIGHT | (uint32_t)b.c_up << BTN_C_UP |
           (uint32_t)b.c_down << BTN_C_DOWN | (uint32_t)b.c_left << BTN_C_LEFT | (uint32_t)b.c_right << BTN_C_RIGHT;
}

controls_read_t controls_read(unsigned driver, int no_dpad) {
    enum { D_SIDES = 1 << BTN_D_LEFT | 1 << BTN_D_RIGHT, D_ALL = D_SIDES | 1 << BTN_D_UP | 1 << BTN_D_DOWN };
    static struct { float wheel; uint64_t at; uint8_t pushed; } state[2];
    typeof(state[0]) *const s = &state[driver];
    const controls_t *const c = settings.stock ? &DEFAULTS : &controls[driver];
    const joypad_port_t port = driver ? JOYPAD_PORT_2 : JOYPAD_PORT_1;
    const joypad_inputs_t in = joypad_get_inputs(port);
    uint32_t held = buttons_of(in.btn), pressed = buttons_of(joypad_get_buttons_pressed(port));
    controls_read_t r = { 0 };
    const uint64_t now = get_ticks();
    const float dt = TIMER_MICROS_LL(now - s->at) / 1e6f;   /* since the last race, maybe: TIMER_MICROS turns negative after 35 minutes */
    s->at = now;
    if (!c->dpad || no_dpad) {
        const int x = in.stick_x * 127 / 80;   /* the N64 stick reaches about +-80: full lock there */
        r.steer = (int8_t)(x > 127 ? 127 : x < -127 ? -127 : x);
        s->wheel = r.steer; s->pushed = 0;
    } else {
        /* The wheel turns to the lock in a quarter of a second while the D-pad is held, and back twice as fast. */
        const int to = (held >> BTN_D_RIGHT & 1) - (held >> BTN_D_LEFT & 1);
        const float step = (dt < 0.1f ? dt : 0.1f) * 127.0f * (!to ? 8.0f : to * s->wheel < 0 ? 12.0f : 4.0f), goal = 127.0f * to;
        s->wheel = s->wheel < goal ? (s->wheel + step > goal ? goal : s->wheel + step) : (s->wheel - step < goal ? goal : s->wheel - step);
        r.steer = (int8_t)s->wheel;
        /* The stick's left and right in place of the D-pad's (its middle: a third of the way). */
        const uint8_t was = s->pushed;
        if (in.stick_x > 45) s->pushed = 2; else if (in.stick_x < -45) s->pushed = 1; else if (in.stick_x > -25 && in.stick_x < 25) s->pushed = 0;
        held &= ~(uint32_t)D_SIDES; pressed &= ~(uint32_t)D_SIDES;
        held |= (uint32_t)s->pushed << BTN_D_LEFT; pressed |= (uint32_t)(s->pushed & ~was) << BTN_D_LEFT;
    }
    if (no_dpad) { held &= ~(uint32_t)D_ALL; pressed &= ~(uint32_t)D_ALL; }
    for (unsigned i = 0; i < BUTTONS; ++i) {
        if (held >> i & 1) r.held |= ACT(c->action[i]);
        if (pressed >> i & 1) r.pressed |= ACT(c->action[i]);
    }
    return r;
}

/* ---- The screen ------------------------------------------------------------- */
static const char *const BUTTON_NAMES[BUTTONS] = { "A BUTTON", "B BUTTON", "Z TRIGGER", "START", "L TRIGGER", "R TRIGGER",
    "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT", "D-PAD RIGHT", "C UP", "C DOWN", "C LEFT", "C RIGHT" };
static const char *const ACTION_NAMES[ACTIONS] = { "NOTHING", "ACCELERATE", "BRAKE", "GEAR UP", "GEAR DOWN", "VIEW 1", "VIEW 2",
    "VIEW 3", "VIEW 4", "PAUSE", "START/RECOVER", "FREE CAMERA", "DEBUG/CAMERA ZOOM" };
/* The labels beside the picture: the short names, down each side in the order of the controller's. */
static const char *const SHORT_BUTTONS[BUTTONS] = { "A", "B", "Z", "START", "L", "R", "UP", "DOWN", "LEFT", "RIGHT", "C UP", "C DN", "C LT", "C RT" };
static const char *const SHORT_ACTIONS[ACTIONS] = { "-", "GAS", "BRAKE", "GEAR+", "GEAR-", "VIEW1", "VIEW2", "VIEW3", "VIEW4", "PAUSE", "RECOVER", "CAMERA", "DEBUG" };
static const uint8_t LEFT_SIDE[] = { BTN_L, BTN_D_UP, BTN_D_LEFT, BTN_D_RIGHT, BTN_D_DOWN, BTN_START, BTN_Z };
static const uint8_t RIGHT_SIDE[] = { BTN_R, BTN_C_UP, BTN_C_LEFT, BTN_C_RIGHT, BTN_C_DOWN, BTN_B, BTN_A };
/* The rows, from the top: whose, what steers, a row a button in the controller's order, the defaults. */
static const uint8_t ORDER[BUTTONS] = { BTN_A, BTN_B, BTN_C_UP, BTN_C_LEFT, BTN_C_RIGHT, BTN_C_DOWN, BTN_START, BTN_Z, BTN_L, BTN_R,
                                        BTN_D_UP, BTN_D_LEFT, BTN_D_RIGHT, BTN_D_DOWN };
enum { ROW_DRIVER, ROW_STEER, ROW_BUTTONS, ROW_DEFAULTS = ROW_BUTTONS + BUTTONS, ROWS };
enum { LABEL_FONT = 1, STYLE_BUTTON = 2, STYLE_ACTION, STYLE_CHOSEN };

static void label(unsigned button, int x, int y, const controls_t *c, int chosen, int blink) {
    const char *name = SHORT_BUTTONS[button];
    if (c->dpad && (button == BTN_D_LEFT || button == BTN_D_RIGHT)) name = button == BTN_D_LEFT ? "STK L" : "STK R";
    if (chosen && blink) return;
    rdpq_text_printf(&(rdpq_textparms_t){ .style_id = chosen ? STYLE_CHOSEN : STYLE_BUTTON }, LABEL_FONT, x, y, "%s", name);
    rdpq_text_printf(&(rdpq_textparms_t){ .style_id = chosen ? STYLE_CHOSEN : STYLE_ACTION }, LABEL_FONT, x, y + 9, "%s", SHORT_ACTIONS[c->action[button]]);
}

void controls_run(const screen2d_t *back) {
    static screen2d_t art;
    if (!screen2d_load(&art, "rom:/pad.t2d")) return;
    rdpq_font_t *font = (rdpq_font_t *)rdpq_text_get_font(LABEL_FONT);
    rdpq_font_style(font, STYLE_BUTTON, &(rdpq_fontstyle_t){ .color = RGBA32(200, 200, 210, 255) });
    rdpq_font_style(font, STYLE_ACTION, &(rdpq_fontstyle_t){ .color = RGBA32(238, 180, 49, 255) });
    rdpq_font_style(font, STYLE_CHOSEN, &(rdpq_fontstyle_t){ .color = RGBA32(255, 255, 255, 255) });
    unsigned at = (unsigned)testopt("controls_row", 0) % ROWS, driver = 0, restored = 0;
    int changed = 0;
    debugf("GAME controls\n");
    for (uint32_t frame = 0;; ++frame) {
        menu_input_t in = menu_input(MENU_REPEAT | MENU_C);
        if (in.a) in.across = 1;
        controls_t *const c = &controls[driver];
        if (in.leave) break;
        if (in.down) { at = (at + ROWS + (unsigned)in.down) % ROWS; restored = 0; frame = 0; }
        if (in.across) {
            if (at == ROW_DRIVER) driver ^= 1;
            else if (at == ROW_STEER) { c->dpad ^= 1; changed = 1; }
            else if (at == ROW_DEFAULTS) { *c = DEFAULTS; restored = changed = 1; }
            else { uint8_t *a = &c->action[ORDER[at - ROW_BUTTONS]]; *a = (uint8_t)((*a + ACTIONS + in.across) % ACTIONS); changed = 1; }
        }
        const controls_t *const shown = &controls[driver];
        const int button = at >= ROW_BUTTONS && at < ROW_DEFAULTS ? ORDER[at - ROW_BUTTONS] : -1, blink = frame & 16;

        render_begin_2d();
        menu_back(back);
        screen2d_mode(1);
        screen2d_draw(&art, 0, 0, 0);
        if (button >= 0 && !blink) screen2d_draw(&art, 1 + (unsigned)button, 0, 0);   /* the same, lit */
        if (at == ROW_STEER && !blink) {
            if (shown->dpad) { screen2d_draw(&art, 1 + BTN_D_LEFT, 0, 0); screen2d_draw(&art, 1 + BTN_D_RIGHT, 0, 0); }
            else screen2d_draw(&art, 1 + BUTTONS, 0, 0);
        }
        for (unsigned i = 0; i < sizeof LEFT_SIDE; ++i) label(LEFT_SIDE[i], 24, 50 + 19 * (int)i, shown, button == LEFT_SIDE[i], blink);
        for (unsigned i = 0; i < sizeof RIGHT_SIDE; ++i) label(RIGHT_SIDE[i], 256, 50 + 19 * (int)i, shown, button == RIGHT_SIDE[i], blink);
        char value[32];
        const char *name = "RESTORE DEFAULTS";
        if (at == ROW_DRIVER) { name = "CONTROLS OF"; snprintf(value, sizeof value, "< PLAYER %u >", driver + 1); }
        else if (at == ROW_STEER) { name = "STEERING"; snprintf(value, sizeof value, "< %s >", shown->dpad ? "D-PAD" : "ANALOG STICK"); }
        else if (at == ROW_DEFAULTS) snprintf(value, sizeof value, restored ? "PLAYER %u RESTORED" : "PLAYER %u    PUSH A", driver + 1);
        else {
            name = shown->dpad && button == BTN_D_LEFT ? "STICK LEFT" : shown->dpad && button == BTN_D_RIGHT ? "STICK RIGHT" : BUTTON_NAMES[button];
            snprintf(value, sizeof value, "< %s >", ACTION_NAMES[shown->action[button]]);
        }
        const char *const line[] = { "CHANGE CONTROLS", name, value, "PUSH START" };
        static const uint8_t place[] = { 0, 37, 40, 45 };
        attract_layer_lines(line, place, 4);
        render_end();
        sound_update();
    }
    if (changed) controls_save();
    screen2d_free(&art);
}
