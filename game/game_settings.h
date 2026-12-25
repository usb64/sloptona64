#ifndef SLOPTONA64_GAME_SETTINGS_H
#define SLOPTONA64_GAME_SETTINGS_H
/* The boot menu (game/game_settings.c), a row a mode, and its options menu, two pages of settings, screens of their own
 * (controls.h, sound_test.h) and a row that clears the save: the settings are kept in the cartridge's EEPROM with the
 * records (game/save.c), the mode is not. */
#include <stdint.h>
#include "screen2d.h"

typedef struct {
    uint8_t weather;    /* the races' weather: render.h's RENDER_CLEAR (normal), _NIGHT, _SNOW, _RAIN, _AUTUMN */
    uint8_t time_trial; /* the boot menu's TIME TRIAL: the player alone on the course, no opponents (race_set_solo) */
    uint8_t spectator;  /* the boot menu's SPECTATOR: the computer drives the player's car, the pad has the cameras (game/main.c run_race) */
    uint8_t multiplayer; /* the boot menu's MULTIPLAYER: two drivers, a half of the picture each (race_set_multiplayer);
                         * with time_trial, HEAD TO HEAD: the two alone on the course, no records */
    uint8_t benchmark;  /* the options menu's START BENCHMARK: the computer races every course, then a screen of numbers (game/main.c run_benchmark) */
    uint8_t resolution; /* the race's picture: 0 low, 1 normal, 2 high, 3 arcade, 4 potato (game/main.c RESOLUTIONS) */
    uint8_t superspeed; /* 0 off, 1 (X.5) every car at one and a half times the speed, 2 (X1) at twice, 3 (X2) at four times, 4 (Chaos) X2 with the player flipping easily (race_set_superspeed) */
    uint8_t music;      /* 0 on, 1 the boot and options menus silent, 2 off everywhere (sound_music_enable) */
    uint8_t engine;     /* the cars' volume, engines, tyres and crashes: 0 normal, 1 low, 2 off (sound_engine_volume) */
    uint8_t fps;        /* 1: the frames a second in the picture's bottom left corner (game/main.c fps_draw) */
    uint8_t debug;      /* 1: L opens the debug screen (the report) in a race */
    uint8_t direct_boot; /* 1: a cold start goes past the boot menu, to a solo game (Z+START still opens it) */
    uint8_t unfiltered; /* 1: no blur anywhere: textures and 2D art unfiltered, the video hardware's smoothing off */
    uint8_t effects_off; /* 1: only the music is heard (sound_effects_enable) */
    uint8_t japanese;   /* 1: the Japanese board's text, HUD, km/h and voices (game_country) */
    uint8_t saturn;     /* 1: the Saturn version's music, in the ROM that has it (sound_saturn) */
    uint8_t rumble;     /* the Rumble Paks: 0 normal, 1 high, 2 off, 3 low (game/rumble.c) */
    uint8_t mirror;     /* 1: the courses left and right changed over (render_set_mirror) */
    uint8_t stock;      /* 1: DISABLE CUSTOM CONTENT: what the arcade does not have, off and out of the menus */
} game_settings_t;
/* What the game goes by: those chosen in the options menu, with custom content disabled the hidden ones at their defaults. */
extern game_settings_t settings;

/* The arcade's COUNTRY (53e59a) by the LANGUAGE setting: 1 JPN, or the one the ROM was built for (Makefile REGION: 0 USA,
 * 2 EXPORT). */
#ifdef GAME_COUNTRY
static inline unsigned game_country(void) { return settings.japanese ? 1u : GAME_COUNTRY; }
#endif

/* The saved settings, if the EEPROM holds them. */
void settings_load(void);
/* The menus: up and down choose a row, left, right and A step a setting or open its screen; C-left and C-right turn the options
 * menu's pages, R puts its settings back to the defaults; A or START start the chosen mode, START or B go back from the options menu (saving what changed). */
void settings_run(void);

/* For the options menu's screens: port 1's D-pad or stick, a step a push (MENU_REPEAT: and while held; MENU_C: C-left
 * and C-right too). page: C-left -1, C-right 1. Polls the pads (game_poll). */
enum { MENU_REPEAT = 1, MENU_C = 2 };
typedef struct { int down, across, page; uint8_t a, r, leave; /* START or B */ } menu_input_t;
menu_input_t menu_input(unsigned how);
/* Their back: the course select's art darkened (NULL: black). */
void menu_back(const screen2d_t *art);
/* What the game goes by at the defaults, for the benchmark: the settings chosen, and saved, stay (its end is the full reset). */
void settings_benchmark(void);
/* The menus' last piece of music, kept over Z+START's reset: the next is another. */
extern unsigned menu_piece;
/* joypad_poll, and Z+START anywhere: the full reset back to the boot menu (game/main.c). Call it between frames only. */
void game_poll(void);
#endif
