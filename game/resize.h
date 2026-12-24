#ifndef SLOPTONA64_RESIZE_H
#define SLOPTONA64_RESIZE_H
/* The options menu's RESIZE SCREEN (game/resize.c): the picture moved and stretched to a television's own edges, kept in
 * the EEPROM with the settings. */
#include "screen2d.h"

/* The saved place, or the whole picture where the console puts it. */
void resize_load(void);
/* That one again, saved. */
void resize_reset(void);
/* The screen, over the menus' back: until START or B. */
void resize_run(const screen2d_t *back);
#endif
