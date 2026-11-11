#ifndef SLOPTONA64_TITLE_SCREEN_H
#define SLOPTONA64_TITLE_SCREEN_H
/* The title screen (game/title_screen.c): the arcade's art (tools/scene/convert_title.py) and upstream's timing
 * (include/title.h: the logo's slide-in, the prompt's blink). */
#include <stdint.h>
int title_load(const char *path);
void title_unload(void);
/* Draw the title as it is `tick` ticks (57.5 Hz) in, into the attached frame (render_begin_2d). */
void title_draw(uint64_t tick);
#endif
