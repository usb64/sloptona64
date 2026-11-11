#ifndef SLOPTONA64_CINEMATIC_H
#define SLOPTONA64_CINEMATIC_H
/* A stretch of the arcade's attract as it drew it (game/cinematic.c): its camera path (tools/scene/camera_path.py,
 * CAM4, with each frame's attract phase) and every object it drew, frame by frame (tools/scene/convert_actors.py,
 * AFR3: compressed, read in order), for the actors of its .act. */
#include <stdint.h>
#include "render.h"

int cinematic_open(const char *camera_path, const char *objects);
void cinematic_close(void);
/* Frames in the path (at the arcade's 57.5242 Hz). */
uint32_t cinematic_frames(void);
/* The arcade's attract phase of frame `index` (3 the cinematic, 4/5 the ranking, 6/7 the V.R. demo). */
unsigned cinematic_phase(uint32_t index);
/* Frame `index` (0 .. frames - 1) into f, its objects into `objects` (RENDER_MAX_OBJECTS). Frames are meant to
 * go forward (an earlier one reads the stream again from its start). */
void cinematic_frame(uint32_t index, render_frame_t *f, render_object_t *objects);
#endif
