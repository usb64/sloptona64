#ifndef SLOPTONA64_SOUND_H
#define SLOPTONA64_SOUND_H
/* The game's sound (game/sound.c): the arcade's sound board commands, played
 * from recordings of its own output (tools/soundtest_assets.py). */
#include <stdint.h>
void sound_init(void);
/* One command as the game sends it to the sound board. */
void sound_command(uint32_t command);
/* Music off (stopped; later music commands ignored, the pause silent) or on again (from the next music command): the
 * settings' MUSIC row, and the report's toggle. */
void sound_music_enable(int on);
/* Keep the mixer fed; call at least once a frame. */
void sound_update(void);
/* Only the output's buffers refilled: between long pieces of a frame's work (the race's ticks, render_set_idle). */
void sound_top_up(void);
/* A little of the sound's CPU work ahead of its time (night's echo), for the renderer's waits. */
void sound_idle(void);
/* How many times a refill found the output silent, every buffer played (a click), since boot; the longest
 * time between two refills, in ms, since it was last cleared (the report reads and clears it). */
extern unsigned sound_underruns, sound_gap_ms;
/* The engine's layers silent until the next race sends its controllers (a race's end). */
void sound_engine_off(void);
/* The cars' volume, the player's and the opponents': the engines, tyres, crashes, scrapes and passes (the settings' row):
 * 0 normal, 1 low, 2 off (not mixed). */
void sound_engine_volume(unsigned level);
/* Everything but the music silent (0) or heard again (1): effects, voices, engines, rain (the settings' SOUND EFFECTS). */
void sound_effects_enable(int on);
/* The silent effects' open files and buffers out of the heap, until the next one: before a scene is loaded, whose files need
 * large blocks. */
void sound_trim(void);
/* Everything stopped, the music too (the sound test). */
void sound_stop(void);
/* The benchmark's sound split: SOUND_MUTE_EFFECTS, SOUND_MUTE_ENGINE left silent (not mixed) until set to 0. */
enum { SOUND_MUTE_EFFECTS = 1, SOUND_MUTE_ENGINE = 2 };
void sound_mute(unsigned parts);
/* The Saturn version's soundtrack (the settings' SOUNDTRACK), from the next piece, where the ROM has it (sound_saturn_there). */
void sound_saturn(int on);
int sound_saturn_there(void);
/* A piece by its track number rather than a command (the sound test's Saturn pieces). */
void sound_music_piece(unsigned track, int loops);
/* Night: the music with an echo (a second, delayed stream on the music's free channel), from the next piece. */
void sound_music_echo(int on);
/* The pause: every sound held where it is, a drum loop in their place (from sound_top_up), until sound_pause(0). */
void sound_pause(int on);
/* The piece just started held silent, its buffers allocated, until sound_music_release starts it from its first sample
 * (the attract: allocated before the course, heard from its first picture). */
void sound_music_hold(void);
void sound_music_release(void);
/* The settings screen's music: four "hidden" short versions the arcade's program holds but never plays: this command The
 * King of Speed (t44), then Pounding Pavement (t42), Let's Go Away (t41) and Sky High (t43). */
#define SOUND_MUSIC_SETTINGS UINT32_C(0xae102c)
enum { SETTINGS_PIECES = 4 };
/* Rain: its loop on a channel of its own, under the music, until SOUND_RAIN_OFF; under cover the same, quietly. Called every
 * frame, it goes from one to the other in about a third of a second. */
enum { SOUND_RAIN_OFF, SOUND_RAIN_OPEN, SOUND_RAIN_COVERED };
void sound_rain(int how);
void sound_tornado(float near);   /* its tornado's: 0 none, 1 at its foot */
#endif
