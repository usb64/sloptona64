#ifndef SLOPTONA64_CINEMATIC_H
#define SLOPTONA64_CINEMATIC_H
/* A course cinematic as the arcade drew it (game/cinematic.c): its camera
 * path (tools/scene/camera_path.py, CAM3) and every object it drew, frame by
 * frame (tools/scene/convert_actors.py, AFR2), for the actors of its .act. */
#include <stdint.h>
#include "render.h"

int cinematic_open(const char *camera_path, const char *objects);
void cinematic_close(void);
/* Frames in the path (at the arcade's 57.5242 Hz). */
uint32_t cinematic_frames(void);
/* Frame `index` (0 .. frames - 1) into f, its objects into `objects` (RENDER_MAX_OBJECTS). */
void cinematic_frame(uint32_t index, render_frame_t *f, render_object_t *objects);
#endif
