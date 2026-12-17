#ifndef SLOPTONA64_SOUND_H
#define SLOPTONA64_SOUND_H
/* The game's sound (game/sound.c): the arcade's sound board commands, played
 * from recordings of its own output (tools/soundtest_assets.py). */
#include <stdint.h>
void sound_init(void);
/* One command as the game sends it to the sound board. */
void sound_command(uint32_t command);
/* Music off (stopped; later music commands ignored) or on again (from the next music command): for
 * measuring what decoding it costs (the report's toggles). */
void sound_music_enable(int on);
/* Keep the mixer fed; call at least once a frame. */
void sound_update(void);
/* How many times sound_update found every audio buffer played (the output ran dry: a click), since boot. */
extern unsigned sound_underruns;
/* The engine's layers silent until the next race sends its controllers (a race's end). */
void sound_engine_off(void);
/* The benchmark's sound split: SOUND_MUTE_EFFECTS, SOUND_MUTE_ENGINE left silent (not mixed) until set to 0. */
enum { SOUND_MUTE_EFFECTS = 1, SOUND_MUTE_ENGINE = 2 };
void sound_mute(unsigned parts);
#endif
