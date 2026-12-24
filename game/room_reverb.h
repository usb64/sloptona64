#ifndef SLOPTONA64_ROOM_REVERB_H
#define SLOPTONA64_ROOM_REVERB_H
/* Night's music in an echoing room (game/room_reverb.c): the music piece decoded a second time on the CPU and sent
 * through a reverb (early reflections, a damped tail), whose output a mixer channel plays beside the dry
 * music, the RSP resampling and mixing it. */
#include <stdbool.h>

/* A piece whose repeats are stored once (tools/music_repeats.py): at sample `at` of its file it goes on at `to`, both on
 * whole VADPCM frames, each jump once a time round, in order. */
typedef struct { int at, to; } music_jump_t;
enum { MUSIC_JUMPS = 48 };

/* The mixer channel the reverb plays on: once, after mixer_init. */
void room_reverb_init(int ch);
/* Start the reverb of a music file as it starts playing (sample 0, in step with it), looping where it loops, with its jumps.
 * 0: not a VADPCM file (the reverb then stays off). */
int room_reverb_start(const char *path, bool loop, const music_jump_t *jumps, unsigned count);
void room_reverb_stop(void);
/* Before each refill of the sound's buffers (mixer_try_play): the reverb made as far as that refill goes. */
void room_reverb_feed(void);
/* 8 ms of the reverb made ahead, while the ring has room: for a time the CPU would only wait. */
void room_reverb_idle(void);
/* The wet level (0..1). */
void room_reverb_level(float level);
#endif
