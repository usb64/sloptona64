#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The settings screen at startup (game/game_settings.c): the weather and the time trial. Kept in the EEPROM's last
 * four bytes, apart from the records (save.c): the fourth holds the weather (bits 0-1), the time trial (bit 2) and the
 * 60 fps mode (bit 3). */
#include <stdint.h>

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN */
    uint8_t time_trial; /* 1: the player alone on the course, no opponents (race_set_solo) */
    uint8_t fps60;      /* 1: the 60 fps mode: the race cut down (game/main.c run_race, fps60_options) */
} game_settings_t;
extern game_settings_t settings;

/* The saved settings, if the EEPROM holds them. */
void settings_load(void);
/* The screen: up and down choose a row, left and right (or A) step its value, START leaves (saving what changed). */
void settings_run(void);
/* joypad_poll, and Z+START anywhere: the soft reboot back to the settings screen (game/main.c). Call it between
 * frames only. Each screen frees what an interrupted run of it left before loading again. */
void game_poll(void);
#endif
