/* The boot menu and its options menu: game/game_settings.h. The course select's art (select.t2d) darkened behind the
 * arcade's characters (the attract layer's atlas); in the options menu one row a setting, from the table below. */
#include <libdragon.h>
#include <string.h>
#include "game_settings.h"
#include "save.h"
#include "race.h"
#include "screen2d.h"
#include "attract_layer.h"
#include "sound.h"

static const game_settings_t DEFAULTS = { .resolution = 1 };
game_settings_t settings = { .resolution = 1 };

/* The rows: each value's line, the byte it sets and that byte's place in the save. A new setting is a row here, with the
 * next free place, and its effect where the race is set up (main.c run_race). All lines are of one length: the labels
 * and the values line up. */
typedef struct { const char *line[5]; uint8_t count, saved, *value; } row_t;
static const row_t rows[] = {
    { { "WEATHER     NORMAL", "WEATHER      NIGHT", "WEATHER       SNOW",
        "WEATHER       RAIN", "WEATHER     AUTUMN" }, 5, 0, &settings.weather },
    { { "RESOLUTION     LOW", "RESOLUTION  NORMAL", "RESOLUTION    HIGH",
        "RESOLUTION  ARCADE", "RESOLUTION  POTATO" }, 5, 2, &settings.resolution },
    { { "SUPERSPEED     OFF", "SUPERSPEED      X1", "SUPERSPEED      X2",
        "SUPERSPEED   CHAOS" }, 4, 3, &settings.superspeed },
    { { "MUSIC           ON", "MUSIC  NOT IN MENU", "MUSIC          OFF" }, 3, 4, &settings.music },
    { { "ENGINE VOL  NORMAL", "ENGINE VOL     LOW", "ENGINE VOL     OFF" }, 3, 5, &settings.engine },
    { { "FPS COUNTER    OFF", "FPS COUNTER     ON" }, 2, 7, &settings.fps },   /* 1 and 6 were TIME TRIAL and SPECTATOR */
    { { "DEBUG MODE     OFF", "DEBUG MODE      ON" }, 2, 8, &settings.debug },
};
enum { ROWS = sizeof rows / sizeof rows[0], CLEAR_ROW = ROWS, LINES = ROWS + 3 };   /* and the title, CLEAR, PUSH START */
static const char *const boot_rows[] = { "START SOLO GAME", "START MULTIPLAYER GAME", "START TIME TRIAL GAME",
                                         "START SPECTATOR MODE", "OPTIONS MENU" };
enum { BOOT_SOLO, BOOT_MULTIPLAYER, BOOT_TIME_TRIAL, BOOT_SPECTATOR, BOOT_OPTIONS, BOOT_ROWS };
enum { CLEAR_IDLE, CLEAR_ASK, CLEAR_DONE };

enum { SAVED_BYTES = 16 };   /* room for more rows */

/* The settings as saved before 23 December (save.c): a byte of all of them, the engine's volume before it. */
static void old_settings(void) {
    uint8_t b[5];
    eeprom_read_bytes(b, 2043, 5);
    if (memcmp(b + 1, "SET", 3)) return;
    settings.weather = b[4] & 3;
    settings.resolution = b[4] >> 3 & 3;
    if (settings.resolution < 2) settings.resolution ^= 1;   /* normal was 0 */
    settings.superspeed = b[4] >> 5 & 3;
    settings.music = b[4] >> 7;
    if ((b[0] & 0xfc) == 0x50 && (b[0] & 3) < 3) settings.engine = b[0] & 3;
}

void settings_load(void) {
    uint8_t b[SAVED_BYTES];
    if (save_read(SAVE_SETTINGS, b, sizeof b)) {
        for (unsigned r = 0; r < ROWS; ++r) if (b[rows[r].saved] < rows[r].count) *rows[r].value = b[rows[r].saved];
    } else if (save_present()) old_settings();
}

static void settings_save(void) {
    uint8_t b[SAVED_BYTES] = { 0 };
    for (unsigned r = 0; r < ROWS; ++r) b[rows[r].saved] = *rows[r].value;
    save_put(SAVE_SETTINGS, b, sizeof b);
}

/* CLEAR: the settings' defaults and the arcade's records, saved in place of what was. */
static void clear_all(void) {
    settings = DEFAULTS;
    race_records_reset();
    save_write();
    settings_save();
}

static void menu_music(void) {
    static uint32_t last = SETTINGS_PIECES;   /* none; kept over the soft reboot */
    sound_music_enable(settings.music == 0);
    /* One of them at random, never the last one again: played once. */
    last = last == SETTINGS_PIECES ? getentropy32() % SETTINGS_PIECES
                                   : (last + 1 + getentropy32() % (SETTINGS_PIECES - 1)) % SETTINGS_PIECES;
    sound_command(SOUND_MUSIC_SETTINGS + last);
}

void settings_run(void) {
    static screen2d_t art;
    screen2d_free(&art);   /* a run left by the reboot */
    const int have_art = screen2d_load(&art, "rom:/select.t2d");
    if (!attract_layer_load()) { if (have_art) screen2d_free(&art); return; }
    game_settings_t before = settings;
    unsigned at = 0, options = 0, stick_armed = 1, clear = CLEAR_IDLE;   /* options: the options menu, not the boot menu */
    unsigned no_pad = 0;   /* MULTIPLAYER asked for without a second controller: said until one is there */
    uint32_t frame = 0;
    menu_music();
    debugf("GAME boot menu\n");
    for (;; ++frame) {
        game_poll();
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        const joypad_inputs_t pad = joypad_get_inputs(JOYPAD_PORT_1);
        int across = pressed.d_left || pressed.c_left ? -1 : pressed.d_right || pressed.c_right ? 1 : 0;
        int down = pressed.d_up ? -1 : pressed.d_down ? 1 : 0;
        if (stick_armed && (pad.stick_x <= -40 || pad.stick_x >= 40)) { across = pad.stick_x < 0 ? -1 : 1; stick_armed = 0; }
        if (stick_armed && (pad.stick_y <= -40 || pad.stick_y >= 40)) { down = pad.stick_y > 0 ? -1 : 1; stick_armed = 0; }
        if (pad.stick_x > -20 && pad.stick_x < 20 && pad.stick_y > -20 && pad.stick_y < 20) stick_armed = 1;
        const unsigned count = options ? ROWS + 1 : BOOT_ROWS;
        if (down) { at = (at + count + (unsigned)down) % count; clear = CLEAR_IDLE; }
        if (options && at == CLEAR_ROW) {   /* asked first: right again clears, anything else does not */
            if (clear == CLEAR_ASK && across > 0) {
                const int music = settings.music;
                clear_all();
                before = settings;
                clear = CLEAR_DONE;
                if (music != settings.music) menu_music();
            } else if (across) clear = across > 0 ? CLEAR_ASK : CLEAR_IDLE;
        } else if (options && across) {
            const int music = settings.music;
            *rows[at].value = (uint8_t)((*rows[at].value + rows[at].count + across) % rows[at].count);
            if ((music == 0) != (settings.music == 0)) menu_music();
        }
        if (pressed.a || pressed.start) {
            if (options) {
                if (memcmp(&before, &settings, sizeof settings)) settings_save();
                options = 0; at = BOOT_OPTIONS; clear = CLEAR_IDLE;
            } else if (at == BOOT_OPTIONS) { before = settings; options = 1; at = 0; }
            else if (at != BOOT_MULTIPLAYER || joypad_is_connected(JOYPAD_PORT_2)) break;
            else no_pad = 1;
        }
        if (at != BOOT_MULTIPLAYER || options || joypad_is_connected(JOYPAD_PORT_2)) no_pad = 0;

        render_begin_2d();
        if (have_art) {
            screen2d_mode(0);
            screen2d_draw(&art, 1, 0, 0);   /* the course select's back (select_screen.c ROLE_COURSE_BG) */
            screen2d_darken(170);
        } else {
            rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
            rdpq_fill_rectangle(0, 0, 320, 240);
        }
        const char *line[LINES];
        uint8_t place[LINES];
        unsigned n = 0;
        line[n] = options ? "OPTIONS MENU" : "BOOT MENU"; place[n++] = 6;
        for (unsigned r = 0; r < (options ? ROWS + 1 : BOOT_ROWS); ++r) {   /* the chosen row blinks */
            const char *text = !options ? boot_rows[r] : r < ROWS ? rows[r].line[*rows[r].value % rows[r].count]
                               : clear == CLEAR_ASK ? "CLEAR ALL?  RIGHT AGAIN" : clear == CLEAR_DONE ? "SAVED DATA CLEARED" : "CLEAR SAVED DATA";
            line[n] = r != at || (frame & 32) ? text : NULL; place[n++] = (uint8_t)(options ? 11 + 4 * r : 14 + 5 * r);
        }
        line[n] = no_pad ? "CONNECT CONTROLLER 2" : "PUSH START"; place[n++] = 44;
        attract_layer_lines(line, place, n);
        render_end();
        sound_update();
    }
    sound_music_enable(settings.music < 2);   /* 1: only this screen silent */
    settings.time_trial = at == BOOT_TIME_TRIAL;
    settings.spectator = at == BOOT_SPECTATOR;
    settings.multiplayer = at == BOOT_MULTIPLAYER;
    debugf("GAME settings: weather %u, time trial %u, spectator %u, multiplayer %u, resolution %u, superspeed %u, music %u, engine %u\n", settings.weather,
           settings.time_trial, settings.spectator, settings.multiplayer, settings.resolution, settings.superspeed, settings.music, settings.engine);
    if (have_art) screen2d_free(&art);
}
