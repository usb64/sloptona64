#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The boot menu (game/game_settings.c), a row a mode, and its options menu, a row a setting and one that clears the save:
 * the settings are kept in the cartridge's EEPROM with the records (game/save.c), the mode is not. */
#include <stdint.h>

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN, _AUTUMN */
    uint8_t time_trial; /* the boot menu's TIME TRIAL: the player alone on the course, no opponents (race_set_solo) */
    uint8_t spectator;  /* the boot menu's SPECTATOR: the computer drives the player's car, the pad has the cameras (game/main.c run_race) */
    uint8_t multiplayer; /* the boot menu's MULTIPLAYER: two drivers, a half of the picture each (race_set_multiplayer) */
    uint8_t resolution; /* the race's picture: 0 low, 1 normal, 2 high, 3 arcade, 4 potato (game/main.c RESOLUTIONS) */
    uint8_t superspeed; /* 0 off, 1 (X1) every car at twice the speed, 2 (X2) at four times, 3 (Chaos) X2 with the player flipping easily (race_set_superspeed) */
    uint8_t music;      /* 0 on, 1 the boot and options menus silent, 2 off everywhere (sound_music_enable) */
    uint8_t engine; /* the engines' volume: 0 normal, 1 low, 2 off (sound_engine_volume) */
    uint8_t fps;        /* 1: the frames a second in the picture's bottom left corner (game/main.c fps_draw) */
    uint8_t debug;      /* 1: L opens the debug screen (the report) in a race */
} game_settings_t;
extern game_settings_t settings;

/* The saved settings, if the EEPROM holds them. */
void settings_load(void);
/* The menus: up and down choose a row, left and right step a setting; A or START start the chosen mode, or go into the
 * options menu and back (saving what changed). */
void settings_run(void);
/* joypad_poll, and Z+START anywhere: the soft reboot back to the boot menu (game/main.c). Call it between
 * frames only. Each screen frees what an interrupted run of it left before loading again. */
void game_poll(void);
#endif
