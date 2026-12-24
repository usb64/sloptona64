#ifndef SLOPTONA64_HUD_GAME_H
#define SLOPTONA64_HUD_GAME_H
/* The race HUD (game/hud.c). */
#include <stdint.h>
#include "race_scene.h"

/* The HUD's art and tables of the country in the settings (game_country), read when it is not the one held: 0 when it is
 * missing. */
int hud_country(void);
/* The picture's size the HUD is drawn at (render_resolution), and whether it goes in two halves (two drivers), before
 * hud_race_start. */
void hud_resolution(unsigned w, unsigned h, int halves);
/* Whose the next hud_race_start and hud_race_tick are: 0 the first driver's, 1 the second's (race_seat does it). */
void hud_seat(unsigned driver);
/* At the race's start, then after every tick (with the view buttons held). */
void hud_race_start(const nm_race_scene_t *race, const nm_drive_params_t *math, unsigned course, unsigned manual);
/* watched: the car the picture follows (spectator mode), 0 the player's: its place and speed, no lap times. */
void hud_race_tick(const nm_race_scene_t *race, uint32_t views_held, unsigned watched);
/* Draw it over the frame (rdpq, after the 3D): 0 the whole picture's, 1 the first driver's in the top half, 2 the
 * second's in the bottom half. */
void hud_draw(unsigned half);
#endif
