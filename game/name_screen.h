#ifndef SLOPTONA64_NAME_SCREEN_H
#define SLOPTONA64_NAME_SCREEN_H
/* The name entry (game/name_screen.c): after the results, phases 29/30. A time in the course's top six asks
 * for initials (upstream code/gameplay/name_mode.c, name_scene.c, include/name_entry.h), the arcade's 3D
 * letter ring and its 2D screen; otherwise straight back to the attract. */
#include "race.h"
/* Runs to its end. */
void name_run(const race_record_result_t *record);
#endif
