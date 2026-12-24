#ifndef SLOPTONA64_RUMBLE_H
#define SLOPTONA64_RUMBLE_H
/* The Rumble Paks (game/rumble.c): the engine by its revs, the jolts of crashes, landings, hits, skids and gear changes,
 * and the menus' choices. As strong as the options menu's RUMBLE says. pad: 0 port 1's, 1 port 2's. */
#include <stdint.h>

/* A race sound command: a jolt if it is one of the player's hits. */
void game_rumble_command(unsigned pad, uint32_t command);
/* A jolt of its own: strength 1..8, its length in ms. */
void game_rumble_jolt(unsigned pad, unsigned strength, unsigned ms);
/* The engine as it runs, every frame of a race (it stops by itself half a second after the last): its revs a minute (0:
 * none, in the air) and the gear, whose change is felt. */
void game_rumble_engine(unsigned pad, int rpm, unsigned gear);
/* GENTLEMEN START YOUR ENGINES: revved with the sound (9e037f), then idling until the race's first game_rumble_engine. */
void game_rumble_rev(unsigned pad);
/* The motors off, all dropped (a pause, the race over). */
void game_rumble_stop(void);

#endif
