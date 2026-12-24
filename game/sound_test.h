#ifndef SLOPTONA64_SOUND_TEST_H
#define SLOPTONA64_SOUND_TEST_H
/* The options menu's SOUND TEST (game/sound_test.c): every piece of music and every sound in the ROM by its number. */
#include "screen2d.h"
/* back: the options menu's (NULL: black). Everything is silent on the way out: the caller starts its music again. */
void sound_test_run(const screen2d_t *back);
#endif
