#ifndef SLOPTONA64_SOUND_H
#define SLOPTONA64_SOUND_H
/* The game's sound (game/sound.c): the arcade's sound board commands, played
 * from recordings of its own output (tools/soundtest_assets.py). */
#include <stdint.h>
void sound_init(void);
/* One command as the game sends it to the sound board. */
void sound_command(uint32_t command);
/* Keep the mixer fed; call at least once a frame. */
void sound_update(void);
#endif
