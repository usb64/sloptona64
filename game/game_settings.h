#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The settings screen at startup (game/game_settings.c): the weather, the time trial, the resolution, Superspeed, its own music. Kept in the EEPROM's last
 * four bytes, apart from the records (save.c): the fourth holds the weather (bits 0-1), the time trial (bit 2) and the
 * resolution (bits 3-4: 0 normal, 1 low, 2 high, 3 arcade; bit 3 was the 60 fps mode's, so a save with it on reads as low), and
 * Superspeed (bits 5-6), and this screen's music off (bit 7). The byte before them: the engine's volume (bits 0-1), its
 * other bits 0x50 once saved. */
#include <stdint.h>

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN */
    uint8_t time_trial; /* 1: the player alone on the course, no opponents (race_set_solo) */
    uint8_t resolution; /* the race's picture: 0 low, 1 normal, 2 high, 3 arcade (game/main.c RESOLUTIONS) */
    uint8_t superspeed; /* 0 off, 1 (X1) every car at twice the speed, 2 (X2) at four times, 3 (Chaos) X2 with the player flipping easily (race_set_superspeed) */
    uint8_t menu_music_off; /* 1: the settings screen silent */
    uint8_t engine; /* the engines' volume: 0 normal, 1 low, 2 off (sound_engine_volume) */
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
