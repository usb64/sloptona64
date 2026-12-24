#ifndef SLOPTONA64_ATTRACT_LAYER_H
#define SLOPTONA64_ATTRACT_LAYER_H
/* The attract's 2D layer over the cinematic, the ranking and the V.R. demo (game/attract_layer.c): upstream's port
 * of the arcade's writers (include/attract_2d.h) on the arcade's characters (tools/scene/convert_attract_2d.py). */
#include <stdint.h>
#include "race.h"

int attract_layer_load(void);
/* Phase 2: a course's loop starts (the footer, the AM2 block); records: the course's table (its ranking). */
void attract_layer_begin(unsigned course, const nm_race_record_t *records, int time_trials);
/* One tick of the loop in `phase` (3..7); counter: the frame counter (the blinking line); last: the ranking's
 * last tick. */
void attract_layer_tick(unsigned phase, uint32_t counter, int last);
/* The layer over the attached frame. */
void attract_layer_draw(void);
/* A word (at most 31 characters, the arcade's font) centred at character row `row`, over the attached frame: the
 * pause screen's PAUSE, the free camera's note. */
void attract_layer_text(const char *word, unsigned row);
/* The same for `count` lines at once, each at its row (NULL: none), in one pass (the boot menu). */
void attract_layer_lines(const char *const *words, const uint8_t *rows, unsigned count);
/* A word in the bottom left corner, or the right one (the FPS counter). */
void attract_layer_corner(const char *word, int right);
#endif
