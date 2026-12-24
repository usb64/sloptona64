#ifndef SLOPTONA64_CONTROLS_H
#define SLOPTONA64_CONTROLS_H
/* What each driver's buttons do in a race (game/controls.c): the options menu's CHANGE CONTROLS, kept in the EEPROM. The
 * menus and Z+START, the way back to the boot menu, are not among them. */
#include <libdragon.h>
#include "screen2d.h"

enum { ACT_NONE, ACT_ACCEL, ACT_BRAKE, ACT_GEAR_UP, ACT_GEAR_DOWN, ACT_VIEW1, ACT_VIEW2, ACT_VIEW3, ACT_VIEW4, ACT_PAUSE,
       ACT_START /* the arcade's START: recovery, reels, the CONDITION panel */, ACT_FREECAM, ACT_DEBUG, ACTIONS };
#define ACT(a) (1u << (a))
typedef struct { uint32_t held, pressed; /* ACT bits */ int8_t steer; } controls_read_t;

void controls_load(void);
/* Both drivers' as they came, saved (CLEAR SAVED DATA). */
void controls_reset(void);
/* A driver's (0 or 1, the pad in that port) actions and wheel now, once a frame. no_dpad: the D-pad is the debug
 * screen's. */
controls_read_t controls_read(unsigned driver, int no_dpad);
/* The screen, over the options menu's back (NULL: black); saves on the way out. */
void controls_run(const screen2d_t *back);
#endif
