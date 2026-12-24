/* The Rumble Paks: game/rumble.h.
 *
 * The arcade's force-feedback wheel is not modelled upstream, so the jolts come from the player's own sound
 * commands, sent when the arcade plays them (upstream include/race_sound.h and the intent rows): the player's
 * are at full velocity (7f); the nearby opponents' crash and spin cues are quieter (4f..0f) and do not rumble.
 *
 * The pak's motor is only on or off, and takes a few hundredths of a second to spin up or down. At each vertical blank
 * (60 a second whatever the game does, the loading screens too) it is on for a share of the blanks: a few apart are the
 * throb of an idling engine, nearly half of them the buzz of high revs, all of them the full shake of a crash. */
#include <libdragon.h>
#include "rumble.h"
#include "game_settings.h"

enum { FULL = 256 };                /* a share: of 256 */
static struct {
    unsigned jolt, jolt_left;       /* a jolt's share, and the blanks it still lasts */
    unsigned engine, engine_left;   /* the engine's, until so many blanks without news of it */
    unsigned rev;                   /* blanks since the start of the rev, and on idling; 0: none */
    unsigned gear, turn;            /* the gear last heard of; the shares' running sum */
    int motor, odd;                 /* as last set */
} pads[2];

/* The rev's share after so many blanks: up with the sound (1.4 s, twice as loud at its end), down, then idling. */
enum { IDLE = 40 };
static unsigned rev_share(unsigned at) {
    static const struct { uint16_t at, share; } curve[] = { { 0, 60 }, { 12, 90 }, { 50, 200 }, { 82, 240 }, { 130, IDLE } };
    for (unsigned i = 1; i < sizeof curve / sizeof *curve; ++i)
        if (at < curve[i].at)
            return curve[i - 1].share + ((int)curve[i].share - curve[i - 1].share) * (int)(at - curve[i - 1].at) / (curve[i].at - curve[i - 1].at);
    return IDLE;
}

static void blank(void *ctx) {
    static const uint16_t LEVEL[4] = { FULL, FULL * 3 / 2, 0, FULL / 2 };   /* game_settings_t's rumble */
    for (unsigned pad = 0; pad < 2; ++pad) {
        typeof(*pads) *p = &pads[pad];
        unsigned share = 0;
        if (p->engine_left) { --p->engine_left; share = p->engine; }
        else if (p->rev) share = rev_share(p->rev++);
        if (p->jolt_left) { --p->jolt_left; if (p->jolt > share) share = p->jolt; }
        share = share * LEVEL[settings.rumble & 3] / FULL;
        int on = p->motor;
        if (!share) on = 0, p->turn = 0;
        else if (share >= FULL || (p->odd ^= 1)) {   /* a turn on lasts two blanks: one alone is hardly felt */
            p->turn += share < FULL ? share : FULL;
            on = p->turn >= FULL;
            if (on) p->turn -= FULL;
        }
        if (!joypad_get_rumble_supported(JOYPAD_PORT_1 + pad)) { p->motor = 0; continue; }
        if (on != p->motor) joypad_set_rumble_active(JOYPAD_PORT_1 + pad, on);
        p->motor = on;
    }
}

static void start(void) {
    static int on;
    if (!on) vi_install_vblank_handler(blank, NULL);
    on = 1;
}

void game_rumble_jolt(unsigned pad, unsigned strength, unsigned ms) {
    start();
    typeof(*pads) *p = &pads[pad];
    const unsigned share = strength * FULL / 8, blanks = ms * 60 / 1000 + 1;
    disable_interrupts();
    if (!p->jolt_left || share > p->jolt) p->jolt = share;   /* the stronger of two, the later end */
    if (blanks > p->jolt_left) p->jolt_left = blanks;
    enable_interrupts();
}

void game_rumble_command(unsigned pad, uint32_t command) {
    switch (command) {
    case 0x9e0a7f: game_rumble_jolt(pad, 8, 550); break;   /* the player's crash starts (15d3c) */
    case 0x9e1b7f: game_rumble_jolt(pad, 8, 220); break;   /* the crash sequence's big step (15f88): on the ground again */
    case 0x9e087f: game_rumble_jolt(pad, 7, 110); break;   /* and its small one */
    case 0x9e077f: game_rumble_jolt(pad, 8, 180); break;   /* a wall hit (16788) */
    case 0x9e0b7f: case 0x9e0c7f:                          /* the wall rub, right and left: repeats while it lasts */
        game_rumble_jolt(pad, 5, 150); break;
    case 0x9e1d7f: game_rumble_jolt(pad, 6, 100); break;   /* a prop knocked over (cones, boards) */
    case 0x9e257f: game_rumble_jolt(pad, 5, 120); break;   /* the rear tyres' skid, by grip: below 0.2 */
    case 0x9e135f: case 0x9e247f: game_rumble_jolt(pad, 4, 120); break;
    }
}

void game_rumble_engine(unsigned pad, int rpm, unsigned gear) {
    start();
    typeof(*pads) *p = &pads[pad];
    /* From the idle's throb (under 1,500 a minute) to nearly half the blanks at the red line (8,500). */
    const float r = rpm < 1500 ? 0 : rpm > 8500 ? 1 : (float)(rpm - 1500) * (1.0f / 7000);
    const int changed = p->engine_left && rpm && gear != p->gear;
    disable_interrupts();
    p->engine = rpm > 0 ? IDLE + (unsigned)(80.0f * r) : 0;
    p->engine_left = 30;
    p->rev = 0;
    p->gear = gear;
    enable_interrupts();
    if (changed) game_rumble_jolt(pad, 6, 70);
}

void game_rumble_rev(unsigned pad) {
    start();
    pads[pad].rev = 1;
}

void game_rumble_stop(void) {
    disable_interrupts();
    for (unsigned pad = 0; pad < 2; ++pad) {
        pads[pad] = (typeof(*pads)){ 0 };
        if (joypad_get_rumble_supported(JOYPAD_PORT_1 + pad)) joypad_set_rumble_active(JOYPAD_PORT_1 + pad, 0);
    }
    enable_interrupts();
}
