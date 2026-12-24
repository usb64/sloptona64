/* The boot menu and its options menu: game/game_settings.h. The course select's art (select.t2d) darkened behind the
 * arcade's characters (the attract layer's atlas); in the options menu one row a setting, from the table below, eight a
 * page. */
#include <libdragon.h>
#include <string.h>
#include "game_settings.h"
#include "attract_layer.h"
#include "controls.h"
#include "race.h"
#include "rumble.h"
#include "render.h"
#include "resize.h"
#include "save.h"
#include "sound.h"
#include "sound_test.h"
#include "testopt.h"

static const game_settings_t DEFAULTS = { .resolution = 1 };
static game_settings_t chosen = { .resolution = 1 };   /* the rows' values, as saved */
game_settings_t settings = { .resolution = 1 };        /* what the game goes by (settings_apply) */

/* The options menu's rows, in its order: each value's line, the byte it sets, that byte's place in the save and its test
 * switch (game/testopt.h). A new setting is a row here, with the next free place, and its effect where the race is set
 * up (main.c run_race). All settings lines are of one length: the labels and the values line up. stock: there with custom
 * content disabled too. `run`: no setting, a row that does something of its own. */
enum { RUN_SETTING, RUN_CONTROLS, RUN_SOUND_TEST, RUN_RESIZE, RUN_CUSTOM, RUN_CLEAR };
typedef struct { const char *line[5]; uint8_t count, saved, *value, stock, run; const char *option; } row_t;
static const row_t rows[] = {
    { { "WEATHER            NORMAL", "WEATHER             NIGHT", "WEATHER              SNOW",
        "WEATHER              RAIN", "WEATHER            AUTUMN" }, 5, 0, &chosen.weather, 0, 0, "weather" },
    { { "SUPERSPEED            OFF", "SUPERSPEED            X.5", "SUPERSPEED             X1", "SUPERSPEED             X2",
        "SUPERSPEED          CHAOS" }, 5, 3, &chosen.superspeed, 0, 0, "superspeed" },
    { { "MIRROR MODE           OFF", "MIRROR MODE            ON" }, 2, 16, &chosen.mirror, 0, 0, "mirror" },
    { { "RESOLUTION            LOW", "RESOLUTION         NORMAL", "RESOLUTION           HIGH",
        "RESOLUTION         ARCADE", "RESOLUTION         POTATO" }, 5, 2, &chosen.resolution, 1, 0, "resolution" },
    { { "FILTERING              ON", "FILTERING             OFF" }, 2, 10, &chosen.unfiltered, 0, 0, "unfiltered" },
    { { "MUSIC                  ON", "MUSIC         NOT IN MENU", "MUSIC                 OFF" }, 3, 4, &chosen.music, 1, 0, "music_set" },
    { { "SOUNDTRACK         ARCADE", "SOUNDTRACK         SATURN" }, 2, 14, &chosen.saturn, 0, 0, "saturn" },   /* not in every ROM */
    { { "SOUND EFFECTS          ON", "SOUND EFFECTS         OFF" }, 2, 11, &chosen.effects_off, 1, 0, "effects_off" },
    { { "ENGINE VOL         NORMAL", "ENGINE VOL            LOW", "ENGINE VOL            OFF" }, 3, 5, &chosen.engine, 1, 0, "engine_vol" },
    { { "RUMBLE             NORMAL", "RUMBLE               HIGH", "RUMBLE                OFF", "RUMBLE                LOW" }, 4, 15, &chosen.rumble, 1, 0, "rumble" },
    { { "LANGUAGE    INTERNATIONAL", "LANGUAGE         JAPANESE" }, 2, 12, &chosen.japanese, 0, 0, "japanese" },
    { { "FPS COUNTER           OFF", "FPS COUNTER            ON" }, 2, 7, &chosen.fps, 1, 0, "fps" },   /* 1 and 6 were TIME TRIAL and SPECTATOR */
    { { "DEBUG MODE            OFF", "DEBUG MODE             ON" }, 2, 8, &chosen.debug, 0, 0, "debug" },
    { { "DIRECT BOOT           OFF", "DIRECT BOOT            ON" }, 2, 9, &chosen.direct_boot, 0, 0, "direct_boot" },
    { { "CHANGE CONTROLS" }, .run = RUN_CONTROLS },
    { { "RESIZE SCREEN" }, .stock = 1, .run = RUN_RESIZE },
    { { "SOUND TEST" }, .run = RUN_SOUND_TEST },
    { { "DISABLE CUSTOM CONTENT", "ENABLE CUSTOM CONTENT" }, 2, 13, &chosen.stock, 1, RUN_CUSTOM, "stock" },
    { { "CLEAR SAVED DATA" }, .stock = 1, .run = RUN_CLEAR },
};
enum { ROWS = sizeof rows / sizeof rows[0], PAGE = 8, LINES = PAGE + 4 };
static const char *const boot_rows[] = { "START SOLO GAME", "START MULTIPLAYER GAME", "START HEAD TO HEAD GAME", "START TIME TRIAL GAME",
                                         "START SPECTATOR MODE", "START BENCHMARK (L)", "OPTIONS MENU" };
enum { BOOT_SOLO, BOOT_MULTIPLAYER, BOOT_VERSUS, BOOT_TIME_TRIAL, BOOT_SPECTATOR, BOOT_BENCHMARK, BOOT_OPTIONS, BOOT_ROWS };
enum { ASK_IDLE, ASK_SURE, ASK_DONE };   /* CLEAR and DISABLE: asked, then done by a second push */

enum { SAVED_BYTES = 20, WAS_BYTES = 16 };   /* before 25 December: 16, SUPERSPEED without its X.5 */

/* The rows chosen, into what the game goes by; the mode is the boot menu's. */
static void settings_apply(void) {
    const game_settings_t was = settings;
    settings = chosen;
    settings.time_trial = was.time_trial; settings.spectator = was.spectator; settings.multiplayer = was.multiplayer;
    settings.benchmark = was.benchmark;
    if (chosen.stock)   /* the hidden rows at their defaults: chosen, and so the save, keeps them */
        settings.weather = settings.superspeed = settings.unfiltered = settings.japanese = settings.debug = settings.direct_boot = settings.saturn = settings.mirror = 0;
}

/* The settings as saved before 23 December (save.c): a byte of all of them, the engine's volume before it. */
static void old_settings(void) {
    uint8_t b[5];
    eeprom_read_bytes(b, 2043, 5);
    if (memcmp(b + 1, "SET", 3)) return;
    chosen.weather = b[4] & 3;
    chosen.resolution = b[4] >> 3 & 3;
    if (chosen.resolution < 2) chosen.resolution ^= 1;   /* normal was 0 */
    chosen.superspeed = b[4] >> 5 & 3;
    if (chosen.superspeed) ++chosen.superspeed;
    chosen.music = b[4] >> 7;
    if ((b[0] & 0xfc) == 0x50 && (b[0] & 3) < 3) chosen.engine = b[0] & 3;
}

void settings_load(void) {
    uint8_t b[SAVED_BYTES] = { 0 };
    const int now = save_read(SAVE_SETTINGS, b, SAVED_BYTES);
    if (now || save_read(SAVE_SETTINGS, b, WAS_BYTES)) {
        if (!now && b[3]) ++b[3];
        for (unsigned r = 0; r < ROWS; ++r) if (rows[r].value && b[rows[r].saved] < rows[r].count) *rows[r].value = b[rows[r].saved];
    } else if (save_present()) old_settings();
    controls_load();
    resize_load();
    for (unsigned r = 0; r < ROWS; ++r)
        if (rows[r].value) *rows[r].value = (uint8_t)((unsigned)testopt(rows[r].option, *rows[r].value) % rows[r].count);
    settings_apply();
}

static void settings_save(void) {
    uint8_t b[SAVED_BYTES] = { 0 };
    for (unsigned r = 0; r < ROWS; ++r) if (rows[r].value) b[rows[r].saved] = *rows[r].value;
    save_put(SAVE_SETTINGS, b, sizeof b);
}

/* CLEAR: the settings' and the controls' defaults and the arcade's records, saved in place of what was. */
static void clear_all(void) {
    chosen = DEFAULTS;
    race_records_reset();
    save_write(0);
    save_write(1);
    settings_save();
    controls_reset();
    resize_reset();
}

menu_input_t menu_input(unsigned how) {
    static int armed, last_down, last_across;
    static uint64_t since;
    game_poll();
    const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    const joypad_inputs_t pad = joypad_get_inputs(JOYPAD_PORT_1);
    menu_input_t in = { .a = pressed.a, .leave = pressed.start || pressed.b };
    in.across = pressed.d_left ? -1 : pressed.d_right ? 1 : 0;
    in.down = pressed.d_up ? -1 : pressed.d_down ? 1 : 0;
    if (how & MENU_C && (pressed.c_left || pressed.c_right)) in.across = pressed.c_left ? -1 : 1;
    if (armed && (pad.stick_x <= -40 || pad.stick_x >= 40)) { in.across = pad.stick_x < 0 ? -1 : 1; armed = 0; }
    if (armed && (pad.stick_y <= -40 || pad.stick_y >= 40)) { in.down = pad.stick_y > 0 ? -1 : 1; armed = 0; }
    if (pad.stick_x > -20 && pad.stick_x < 20 && pad.stick_y > -20 && pad.stick_y < 20) armed = 1;
    /* Held: after 0.4 s ten steps a second. */
    const int d = pad.btn.d_up || pad.stick_y >= 40 ? -1 : pad.btn.d_down || pad.stick_y <= -40 ? 1 : 0;
    const int a = pad.btn.d_left || pad.stick_x <= -40 ? -1 : pad.btn.d_right || pad.stick_x >= 40 ? 1 : 0;
    const uint64_t now = get_ticks();
    if (in.down || in.across || d != last_down || a != last_across) { since = now; last_down = d; last_across = a; }
    else if (how & MENU_REPEAT && (d || a) && TIMER_MICROS(now - since) > 400000) {
        since += TICKS_FROM_US(100000);
        if (d) in.down = d; else in.across = a;
    }
    return in;
}

void menu_back(const screen2d_t *art) {
    if (art && art->file) {
        /* The course select's back (select_screen.c ROLE_COURSE_BG), going to the right, 15 pixels a second: its whole
         * width, wider than the screen, is one turn of the arcade's layer, so its ends meet (tools/scene/convert_select.py). */
        const int turn = screen2d_part(art, 1)->image.width, x = (int)(get_ticks_ms() / 66 % (unsigned)turn);
        screen2d_mode(0);
        screen2d_draw(art, 1, x, 0);
        screen2d_draw(art, 1, x - turn, 0);
        screen2d_darken(170);
    } else {
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, 320, 240);
    }
}

unsigned menu_piece = SETTINGS_PIECES;   /* none yet */
static void menu_music(void) {
    sound_music_enable(chosen.music == 0);
    /* One of them at random, never the last one again: played once. */
    menu_piece = menu_piece == SETTINGS_PIECES ? getentropy32() % SETTINGS_PIECES
                                               : (menu_piece + 1 + getentropy32() % (SETTINGS_PIECES - 1)) % SETTINGS_PIECES;
    sound_command(SOUND_MUSIC_SETTINGS + menu_piece);
}

/* The chosen row's blinking: three times a second. */
#define BLINK(frame) ((frame) % 20 < 12)
/* The rows shown: a page of the options menu's, and all it has. */
static unsigned rows_shown(uint8_t out[ROWS]) {
    unsigned n = 0;
    for (unsigned r = 0; r < ROWS; ++r)
        if ((!chosen.stock || rows[r].stock) && (rows[r].value != &chosen.saturn || sound_saturn_there())) out[n++] = (uint8_t)r;
    return n;
}

/* The options menu, over the boot menu's back: until START or B. */
static void options_run(const screen2d_t *art) {
    const game_settings_t before = chosen;
    unsigned at = (unsigned)testopt("menu", 1) - 1, ask = ASK_IDLE;
    int pushes = testopt("menu_push", 0);   /* a check without a pad: A pushed on that row so many times */
    debugf("GAME options menu\n");
    for (uint32_t frame = 0;; ++frame) {
        uint8_t shown[ROWS];
        unsigned count = rows_shown(shown);
        const menu_input_t in = menu_input(MENU_C);
        if (in.leave) break;
        if (in.down) { at = (at + count + (unsigned)in.down) % count; ask = ASK_IDLE; frame = 0; }
        if (at >= count) at = 0;
        const row_t *const row = &rows[shown[at]];
        const int across = in.a || (pushes && pushes--) ? 1 : in.across, music = chosen.music == 0;
        if (across && row->run == RUN_SETTING) *row->value = (uint8_t)((*row->value + row->count + across) % row->count);
        else if (across > 0 && row->run == RUN_CONTROLS) controls_run(art);
        else if (across > 0 && row->run == RUN_RESIZE) resize_run(art);
        else if (across > 0 && row->run == RUN_SOUND_TEST) { sound_test_run(art); menu_music(); }
        else if (across && row->run == RUN_CUSTOM) {   /* off is asked first, as the clearing is; on again is not */
            if (chosen.stock || (ask == ASK_SURE && across > 0)) {
                chosen.stock ^= 1;
                ask = ASK_IDLE;
                count = rows_shown(shown);
                for (at = 0; rows[shown[at]].run != RUN_CUSTOM; ++at) { }
            } else ask = across > 0 ? ASK_SURE : ASK_IDLE;
        } else if (across && row->run == RUN_CLEAR) {
            if (ask == ASK_SURE && across > 0) { clear_all(); ask = ASK_DONE; }
            else ask = across > 0 ? ASK_SURE : ASK_IDLE;
        }
        if (music != (chosen.music == 0)) menu_music();
        settings_apply();
        if (across && row->value == &chosen.rumble) game_rumble_jolt(0, 5, 400);   /* felt at once */
        render_sharp(settings.unfiltered);   /* seen at once */

        render_begin_2d();
        menu_back(art);
        const char *line[LINES];
        uint8_t place[LINES];
        unsigned n = 0;
        const unsigned first = at / PAGE * PAGE, pages = (count + PAGE - 1) / PAGE;
        char title[24];
        snprintf(title, sizeof title, pages > 1 ? "OPTIONS MENU %u/%u" : "OPTIONS MENU", at / PAGE + 1, pages);
        line[n] = title; place[n++] = 3;
        count = rows_shown(shown);
        for (unsigned r = first; r < count && r < first + PAGE; ++r) {   /* the chosen row blinks */
            const row_t *const q = &rows[shown[r]];
            const char *text = q->line[q->value ? *q->value % q->count : 0];
            if (r == at && ask == ASK_SURE) text = q->run == RUN_CLEAR ? "CLEAR ALL?  RIGHT AGAIN" : "ARE YOU SURE?  RIGHT AGAIN";
            if (r == at && ask == ASK_DONE) text = "SAVED DATA CLEARED";
            line[n] = r != at || BLINK(frame) ? text : NULL; place[n++] = (uint8_t)(9 + 4 * (r - first));
        }
        line[n] = "PUSH START"; place[n++] = 44;
        attract_layer_lines(line, place, n);
        render_end();
        sound_update();
    }
    if (memcmp(&before, &chosen, sizeof chosen)) settings_save();
}

/* The game's version, small, in the bottom right corner. A release's name is the user's to choose. */
#define GAME_VERSION "Prerelease"

void settings_run(void) {
    static screen2d_t art;
    screen2d_load(&art, "rom:/select.t2d");
    if (!attract_layer_load()) { screen2d_free(&art); return; }
    unsigned at = 0, no_pad = 0;   /* no_pad: two players asked for without a second controller: said until one is there */
    menu_music();
    debugf("GAME boot menu\n");
    if (testopt("menu", 0)) options_run(&art);
    for (uint32_t frame = 0;; ++frame) {
        static const uint8_t STOCK[] = { BOOT_SOLO, BOOT_OPTIONS };
        const unsigned count = settings.stock ? sizeof STOCK : BOOT_ROWS;
        const menu_input_t in = menu_input(0);
        if (in.down) { at = (at + count + (unsigned)in.down) % count; frame = 0; }
        if (at >= count) at = count - 1;   /* OPTIONS MENU, where it was changed */
        const unsigned mode = settings.stock ? STOCK[at] : at;
        if (!settings.stock && joypad_get_buttons_pressed(JOYPAD_PORT_1).l) { at = BOOT_BENCHMARK; break; }   /* one push */
        if (in.a || joypad_get_buttons_pressed(JOYPAD_PORT_1).start) {
            if (mode == BOOT_OPTIONS) { options_run(&art); frame = 0; at = settings.stock ? 1 : BOOT_OPTIONS; continue; }
            if ((mode != BOOT_MULTIPLAYER && mode != BOOT_VERSUS) || joypad_is_connected(JOYPAD_PORT_2)) { at = mode; break; }
            no_pad = 1;
        }
        if ((mode != BOOT_MULTIPLAYER && mode != BOOT_VERSUS) || joypad_is_connected(JOYPAD_PORT_2)) no_pad = 0;

        render_begin_2d();
        menu_back(&art);
        const char *line[BOOT_ROWS + 4];
        uint8_t place[BOOT_ROWS + 4];
        unsigned n = 0;
        line[n] = "BOOT MENU"; place[n++] = 3;
        for (unsigned r = 0; r < count; ++r) {
            line[n] = r != at || BLINK(frame) ? boot_rows[settings.stock ? STOCK[r] : r] : NULL;
            place[n++] = (uint8_t)(settings.stock ? 15 + 5 * r : 9 + 4 * r);
        }
        line[n] = "Accessible at any time by"; place[n++] = 36;
        line[n] = "Holding Z and pressing START"; place[n++] = 39;
        line[n] = no_pad ? "CONNECT CONTROLLER 2" : "PUSH START"; place[n++] = 44;
        attract_layer_lines(line, place, n);
        rdpq_text_print(&(rdpq_textparms_t){ .width = 288, .align = ALIGN_RIGHT }, 1, 16, 228, GAME_VERSION);
        render_end();
        sound_update();
    }
    sound_music_enable(settings.music < 2);   /* 1: only this screen silent */
    settings.time_trial = at == BOOT_TIME_TRIAL || at == BOOT_VERSUS;
    settings.spectator = at == BOOT_SPECTATOR;
    settings.benchmark = at == BOOT_BENCHMARK;
    settings.multiplayer = at == BOOT_MULTIPLAYER || at == BOOT_VERSUS;
    debugf("GAME settings: weather %u, time trial %u, spectator %u, multiplayer %u, resolution %u, superspeed %u, music %u, engine %u, "
           "unfiltered %u, effects off %u, japanese %u, stock %u\n", settings.weather, settings.time_trial, settings.spectator,
           settings.multiplayer, settings.resolution, settings.superspeed, settings.music, settings.engine, settings.unfiltered,
           settings.effects_off, settings.japanese, settings.stock);
    screen2d_free(&art);
}
