/* The settings screen: game/game_settings.h. The course select's art (select.t2d) darkened behind the arcade's
 * characters (the attract layer's atlas); one row a setting, from the table below. */
#include <libdragon.h>
#include <string.h>
#include "game_settings.h"
#include "screen2d.h"
#include "attract_layer.h"
#include "sound.h"

game_settings_t settings = { .resolution = 1 };

/* The rows: each value's line and the byte it sets. A new setting is a row here and its effect where the race is set
 * up (main.c run_race). Lines padded to one length so the label stays put. */
typedef struct { const char *line[4]; uint8_t count, *value; } row_t;
static const row_t rows[] = {
    { { "WEATHER   NORMAL", "WEATHER   NIGHT ", "WEATHER   SNOW  ", "WEATHER   RAIN  " }, 4, &settings.weather },
    { { "TIME TRIAL   OFF", "TIME TRIAL    ON" }, 2, &settings.time_trial },
    { { "RESOLUTION    LOW", "RESOLUTION NORMAL", "RESOLUTION   HIGH", "RESOLUTION ARCADE" }, 4, &settings.resolution },
    { { "SUPERSPEED   OFF", "SUPERSPEED    X1", "SUPERSPEED    X2", "SUPERSPEED CHAOS" }, 4, &settings.superspeed },
    { { "MENU MUSIC    ON", "MENU MUSIC   OFF" }, 2, &settings.menu_music_off },
    { { "ENGINE VOL NORMAL", "ENGINE VOL    LOW", "ENGINE VOL    OFF" }, 3, &settings.engine },
};
enum { ROWS = sizeof rows / sizeof rows[0] };

enum { SETTINGS_AT = 2044,      /* the 16 kbit EEPROM's last 4 bytes; the records end at 1744 */
       ENGINE_AT = 2043, ENGINE_MAGIC = 0x50 };
static const uint8_t MAGIC[3] = { 'S', 'E', 'T' };

static int present(void) { return eeprom_present() == EEPROM_16K; }

void settings_load(void) {
    uint8_t b[4];
    if (!present()) return;
    eeprom_read_bytes(b, SETTINGS_AT, 4);
    if (memcmp(b, MAGIC, 3)) return;
    settings.weather = b[3] & 3;   /* the first saves held night as 1, RENDER_NIGHT */
    settings.time_trial = b[3] >> 2 & 1;
    settings.resolution = b[3] >> 3 & 3;
    if (settings.resolution < 2) settings.resolution ^= 1;   /* normal is saved as 0 */
    settings.superspeed = b[3] >> 5 & 3;
    settings.menu_music_off = b[3] >> 7;
    uint8_t engine;
    eeprom_read_bytes(&engine, ENGINE_AT, 1);
    if ((engine & 0xfc) == ENGINE_MAGIC && (engine & 3) < 3) settings.engine = engine & 3;   /* else saved before the row */
    debugf("SETTINGS read: weather %u, time trial %u, resolution %u, superspeed %u, engine %u\n", settings.weather, settings.time_trial,
           settings.resolution, settings.superspeed, settings.engine);
}

static void settings_save(void) {
    if (!present()) return;
    uint8_t b[4] = { MAGIC[0], MAGIC[1], MAGIC[2], (uint8_t)(settings.weather | settings.time_trial << 2 | (settings.resolution < 2 ? settings.resolution ^ 1 : settings.resolution) << 3 |
                                                             settings.superspeed << 5 | settings.menu_music_off << 7) };
    eeprom_write_bytes(b, SETTINGS_AT, 4);
    const uint8_t engine = ENGINE_MAGIC | settings.engine;
    eeprom_write_bytes(&engine, ENGINE_AT, 1);
}

static void menu_music(void) {
    static uint32_t last = SETTINGS_PIECES;   /* none; kept over the soft reboot */
    sound_music_enable(!settings.menu_music_off);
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
    const game_settings_t before = settings;
    unsigned at = 0, stick_armed = 1;
    uint32_t frame = 0;
    menu_music();
    debugf("GAME settings\n");
    for (;; ++frame) {
        game_poll();
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        const joypad_inputs_t pad = joypad_get_inputs(JOYPAD_PORT_1);
        int across = pressed.d_left || pressed.c_left ? -1 : pressed.d_right || pressed.c_right || pressed.a ? 1 : 0;
        int down = pressed.d_up ? -1 : pressed.d_down ? 1 : 0;
        if (stick_armed && (pad.stick_x <= -40 || pad.stick_x >= 40)) { across = pad.stick_x < 0 ? -1 : 1; stick_armed = 0; }
        if (stick_armed && (pad.stick_y <= -40 || pad.stick_y >= 40)) { down = pad.stick_y > 0 ? -1 : 1; stick_armed = 0; }
        if (pad.stick_x > -20 && pad.stick_x < 20 && pad.stick_y > -20 && pad.stick_y < 20) stick_armed = 1;
        if (down) at = (at + ROWS + (unsigned)down) % ROWS;
        if (across) {
            *rows[at].value = (uint8_t)((*rows[at].value + rows[at].count + across) % rows[at].count);
            if (rows[at].value == &settings.menu_music_off) menu_music();
        }
        if (pressed.start) break;

        render_begin_2d();
        if (have_art) {
            screen2d_mode(0);
            screen2d_draw(&art, 1, 0, 0);   /* the course select's back (select_screen.c ROLE_COURSE_BG) */
            screen2d_darken(170);
        } else {
            rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
            rdpq_fill_rectangle(0, 0, 320, 240);
        }
        attract_layer_text("SETTINGS", 10);
        for (unsigned r = 0; r < ROWS; ++r)   /* the chosen row blinks */
            if (r != at || (frame & 16)) attract_layer_text(rows[r].line[*rows[r].value % rows[r].count], 14 + 4 * r);
        attract_layer_text("PUSH START", 38);
        render_end();
        sound_update();
    }
    sound_music_enable(1);   /* MENU MUSIC OFF is this screen's only */
    if (memcmp(&before, &settings, sizeof settings)) settings_save();
    debugf("GAME settings: weather %u, time trial %u, resolution %u, superspeed %u, engine %u\n", settings.weather, settings.time_trial,
           settings.resolution, settings.superspeed, settings.engine);
    if (have_art) screen2d_free(&art);
}
