#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The settings screen at startup (game/game_settings.c): the weather, with room for more rows. Kept in the EEPROM's
 * last four bytes, apart from the records (save.c). */
#include <stdint.h>

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN */
} game_settings_t;
extern game_settings_t settings;

/* The saved settings, if the EEPROM holds them. */
void settings_load(void);
/* The screen: up and down choose a row, left and right (or A) step its value, START leaves (saving what changed). */
void settings_run(void);
#endif
