#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The settings screen at startup (game/game_settings.c), a row a setting and one that clears the save: kept in the
 * cartridge's EEPROM with the records (game/save.c). */
#include <stdint.h>

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN */
    uint8_t time_trial; /* 1: the player alone on the course, no opponents (race_set_solo) */
    uint8_t spectator;  /* 1: the computer drives the player's car, the pad has the cameras (game/main.c run_race) */
    uint8_t resolution; /* the race's picture: 0 low, 1 normal, 2 high, 3 arcade, 4 potato (game/main.c RESOLUTIONS) */
    uint8_t superspeed; /* 0 off, 1 (X1) every car at twice the speed, 2 (X2) at four times, 3 (Chaos) X2 with the player flipping easily (race_set_superspeed) */
    uint8_t music;      /* 0 on, 1 the settings screen silent, 2 off everywhere (sound_music_enable) */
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
