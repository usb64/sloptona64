#ifndef SLOPTONA64_HUD_GAME_H
#define SLOPTONA64_HUD_GAME_H
/* The race HUD (game/hud.c). */
#include <stdint.h>
#include "race_scene.h"

/* Load the HUD art (hud/hud.dp, hud/sheet-N.dt under root). */
int hud_load(const char *root);
/* The picture's size the HUD is drawn at (render_resolution), before hud_race_start. */
void hud_resolution(unsigned w, unsigned h);
/* At the race's start, then after every tick (with the view buttons held). */
void hud_race_start(const nm_race_scene_t *race, const nm_drive_params_t *math, unsigned course, unsigned manual);
/* watched: the car the picture follows (spectator mode), 0 the player's: its place and speed, no lap times. */
void hud_race_tick(const nm_race_scene_t *race, uint32_t views_held, unsigned watched);
/* Draw it over the frame (rdpq, after the 3D). */
void hud_draw(void);
#endif
