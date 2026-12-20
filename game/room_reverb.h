#ifndef SLOPTONA64_ROOM_REVERB_H
#define SLOPTONA64_ROOM_REVERB_H
/* Night's music in an echoing room (game/room_reverb.c): the music piece decoded a second time on the CPU and sent
 * through a stereo reverb (early reflections, a damped tail), whose output two mixer channels play beside the dry
 * music, the RSP resampling and mixing them. */
#include <stdbool.h>

/* The mixer channels the reverb plays on (left, right): once, after mixer_init. */
void room_reverb_init(int left_ch, int right_ch);
/* Start the reverb of a music file as it starts playing (sample 0, in step with it), looping where it loops.
 * 0: not a VADPCM file (the reverb then stays off). */
int room_reverb_start(const char *path, bool loop);
void room_reverb_stop(void);
/* The wet level (0..1). */
void room_reverb_level(float level);
#endif
