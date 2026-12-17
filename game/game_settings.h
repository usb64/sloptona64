#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The settings screen at startup (game/game_settings.c): night, with room for other conditions later. Kept in the
 * EEPROM's last four bytes, apart from the records (save.c). */
#include <stdint.h>

typedef struct {
    uint8_t night;      /* 1: the races at night (render_set_night, race_set_lights) */
} game_settings_t;
extern game_settings_t settings;

/* The saved settings, if the EEPROM holds them. */
void settings_load(void);
/* The screen: up and down choose a row, left, right or A change it, START leaves (saving what changed). */
void settings_run(void);
#endif
