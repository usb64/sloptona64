#ifndef SLOPTONA64_ROOM_REVERB_H
#define SLOPTONA64_ROOM_REVERB_H
/* Night's music in an echoing room (game/room_reverb.c): the music piece decoded a second time on the CPU and sent
 * through a stereo reverb (early reflections, a damped tail), whose output a stereo mixer channel plays beside the dry
 * music, the RSP resampling and mixing it. */
#include <stdbool.h>

/* The mixer channel the reverb plays on, stereo (it takes the next one too): once, after mixer_init. */
void room_reverb_init(int ch);
/* Start the reverb of a music file as it starts playing (sample 0, in step with it), looping where it loops.
 * 0: not a VADPCM file (the reverb then stays off). */
int room_reverb_start(const char *path, bool loop);
void room_reverb_stop(void);
/* Before each refill of the sound's buffers (mixer_try_play): the reverb made as far as that refill goes. */
void room_reverb_feed(void);
/* 8 ms of the reverb made ahead, while the ring has room: for a time the CPU would only wait. */
void room_reverb_idle(void);
/* The wet level (0..1). */
void room_reverb_level(float level);
#endif
