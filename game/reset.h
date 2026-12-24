#ifndef SLOPTONA64_RESET_H
#define SLOPTONA64_RESET_H
/* The full reset, as the console's own button: call it between frames. keep (0..200) is all that lasts. */
__attribute__((noreturn)) void game_reset(unsigned keep);
/* 1 after game_reset, and what it kept; 0 after the power switch or the console's button. */
int game_was_reset(unsigned *kept);
#endif
