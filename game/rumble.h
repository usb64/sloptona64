#ifndef SLOPTONA64_RUMBLE_H
#define SLOPTONA64_RUMBLE_H
/* The Rumble Pak (game/rumble.c): the player's crashes, hits, wall rubs and skids, taken from the sound
 * commands the race sends for them. */
#include <stdint.h>

/* A race sound command: starts a pulse if it is one of the player's hits. */
void game_rumble_command(uint32_t command);
/* Once a frame: the motor on or off for the pulse's strength. */
void game_rumble_update(void);
/* The motor off and the pulse dropped (the race over). */
void game_rumble_stop(void);

#endif
