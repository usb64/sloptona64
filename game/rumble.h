#ifndef SLOPTONA64_RUMBLE_H
#define SLOPTONA64_RUMBLE_H
/* The Rumble Pak (game/rumble.c): the player's crashes, hits, wall rubs and skids, taken from the sound
 * commands the race sends for them. */
#include <stdint.h>

/* A race sound command: starts a pulse if it is one of the player's hits. pad: 0 port 1's, 1 port 2's. */
void game_rumble_command(unsigned pad, uint32_t command);
/* Once a frame: the motors on or off for their pulses' strength. */
void game_rumble_update(void);
/* The motors off and the pulses dropped (the race over). */
void game_rumble_stop(void);

#endif
