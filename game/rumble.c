/* The Rumble Pak: game/rumble.h.
 *
 * The arcade's force-feedback wheel is not modelled upstream, so the events come from the player's own sound
 * commands, sent when the arcade plays them (upstream include/race_sound.h and the intent rows): the player's
 * are at full velocity (7f); the nearby opponents' crash and spin cues are quieter (4f..0f) and do not rumble.
 * The Rumble Pak's motor is only on or off: a strength of n of 8 keeps it on n frames in 8. */
#include <libdragon.h>
#include "rumble.h"

static struct {
    unsigned strength;              /* the pulse's, 0..8 */
    uint64_t until;                 /* get_ticks() when it ends */
    unsigned phase;                 /* the on/off accumulator */
    int motor;                      /* as last set */
} pads[2];

/* The pulse a command starts: strength 0..8 (0: none), length in ms. */
static unsigned rumble_pulse(uint32_t command, unsigned *ms) {
    unsigned s = 0, t = 0;
    switch (command) {
    case 0x9e0a7f: s = 8; t = 600; break;   /* the player's crash starts (15d3c) */
    case 0x9e1b7f: s = 8; t = 400; break;   /* the crash sequence's big step (15f88) */
    case 0x9e087f: s = 6; t = 250; break;   /* and its small one */
    case 0x9e077f: s = 7; t = 250; break;   /* a wall hit (16788) */
    case 0x9e0b7f: case 0x9e0c7f:           /* the wall rub, right and left: repeats while it lasts */
    case 0x9e1d7f: s = 4; t = 150; break;   /* a prop knocked over (cones, boards) */
    case 0x9e257f: s = 3; t = 120; break;   /* the rear tyres' skid, by grip: below 0.2 */
    case 0x9e135f: case 0x9e247f: s = 2; t = 120; break;
    }
    *ms = t;
    return s;
}

static void set_motor(unsigned pad, int on) {
    if (on == pads[pad].motor) return;
    pads[pad].motor = on;
    joypad_set_rumble_active(JOYPAD_PORT_1 + pad, on);
}

void game_rumble_command(unsigned pad, uint32_t command) {
    unsigned ms;
    const unsigned s = rumble_pulse(command, &ms);
    if (!s) return;
    const uint64_t end = get_ticks() + TICKS_FROM_MS(ms);
    typeof(*pads) *p = &pads[pad];
    if (get_ticks() >= p->until || s > p->strength) p->strength = s;   /* the stronger of two pulses, the later end */
    if (end > p->until) p->until = end;
}

void game_rumble_update(void) {
    for (unsigned pad = 0; pad < 2; ++pad) {
        typeof(*pads) *p = &pads[pad];
        if (!joypad_get_rumble_supported(JOYPAD_PORT_1 + pad)) { p->motor = 0; continue; }
        if (!p->strength || get_ticks() >= p->until) { p->strength = 0; set_motor(pad, 0); continue; }
        p->phase += p->strength;
        set_motor(pad, p->phase >= 8);
        if (p->phase >= 8) p->phase -= 8;
    }
}

void game_rumble_stop(void) {
    for (unsigned pad = 0; pad < 2; ++pad) {
        pads[pad] = (typeof(*pads)){ .motor = 1 };
        if (joypad_get_rumble_supported(JOYPAD_PORT_1 + pad)) set_motor(pad, 0);
        else pads[pad].motor = 0;
    }
}
