/* The boot menu and its options menu: game/game_settings.h. The course select's art (select.t2d) darkened behind the
 * arcade's characters (the attract layer's atlas); in the options menu one row a setting, from the table below, a
 * page a section. */
#include <libdragon.h>
#include <math.h>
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

/* The options menu's rows, in its order, a page a section: each value's line, the byte it sets, that byte's place in the save
 * and its test switch (game/testopt.h). A new setting is a row here, with the next free place, and its effect where the race is
 * set up (main.c run_race). All lines are of one length: the labels and the values line up. stock: there with custom
 * content disabled too. `run`: no setting, a row that does something of its own. */
enum { RUN_SETTING, RUN_CONTROLS, RUN_SOUND_TEST, RUN_RESIZE, RUN_CUSTOM, RUN_CLEAR, RUN_BENCHMARK };
enum { GAME, PICTURE, SOUND, SYSTEM };
static const char *const sections[] = { "GAME", "PICTURE", "SOUND", "SYSTEM" };
typedef struct { uint8_t section; const char *line[5]; uint8_t count, saved, *value, stock, run; const char *option; } row_t;
static const row_t rows[] = {
    { GAME, { "WEATHER            NORMAL", "WEATHER             NIGHT", "WEATHER              SNOW",
              "WEATHER              RAIN", "WEATHER            AUTUMN" }, 5, 0, &chosen.weather, 0, 0, "weather" },
    { GAME, { "SUPERSPEED            OFF", "SUPERSPEED            X.5", "SUPERSPEED             X1", "SUPERSPEED             X2",
              "SUPERSPEED          CHAOS" }, 5, 3, &chosen.superspeed, 0, 0, "superspeed" },
    { GAME, { "MIRROR MODE           OFF", "MIRROR MODE            ON" }, 2, 16, &chosen.mirror, 0, 0, "mirror" },
    { GAME, { "LANGUAGE    INTERNATIONAL", "LANGUAGE         JAPANESE" }, 2, 12, &chosen.japanese, 0, 0, "japanese" },
    { GAME, { "RUMBLE             NORMAL", "RUMBLE               HIGH", "RUMBLE                OFF", "RUMBLE                LOW" }, 4, 15, &chosen.rumble, 1, 0, "rumble" },
    { GAME, { "CHANGE CONTROLS         >" }, .run = RUN_CONTROLS },
    { PICTURE, { "RESOLUTION            LOW", "RESOLUTION         NORMAL", "RESOLUTION           HIGH",
                 "RESOLUTION         ARCADE", "RESOLUTION         POTATO" }, 5, 2, &chosen.resolution, 1, 0, "resolution" },
    { PICTURE, { "FILTERING              ON", "FILTERING             OFF" }, 2, 10, &chosen.unfiltered, 0, 0, "unfiltered" },
    { PICTURE, { "FPS COUNTER           OFF", "FPS COUNTER            ON" }, 2, 7, &chosen.fps, 1, 0, "fps" },   /* 1 and 6 were TIME TRIAL and SPECTATOR */
    { PICTURE, { "RESIZE SCREEN           >" }, .stock = 1, .run = RUN_RESIZE },
    { SOUND, { "MUSIC                  ON", "MUSIC         NOT IN MENU", "MUSIC                 OFF" }, 3, 4, &chosen.music, 1, 0, "music_set" },
    { SOUND, { "SOUNDTRACK         ARCADE", "SOUNDTRACK         SATURN" }, 2, 14, &chosen.saturn, 0, 0, "saturn" },   /* not in every ROM */
    { SOUND, { "SOUND EFFECTS          ON", "SOUND EFFECTS         OFF" }, 2, 11, &chosen.effects_off, 1, 0, "effects_off" },
    { SOUND, { "ENGINE VOLUME      NORMAL", "ENGINE VOLUME         LOW", "ENGINE VOLUME         OFF" }, 3, 5, &chosen.engine, 1, 0, "engine_vol" },
    { SOUND, { "SOUND TEST              >" }, .run = RUN_SOUND_TEST },
    { SYSTEM, { "DIRECT BOOT           OFF", "DIRECT BOOT            ON" }, 2, 9, &chosen.direct_boot, 0, 0, "direct_boot" },
    { SYSTEM, { "DEBUG MODE            OFF", "DEBUG MODE             ON" }, 2, 8, &chosen.debug, 0, 0, "debug" },
    { SYSTEM, { "START BENCHMARK         >" }, .run = RUN_BENCHMARK },
    { SYSTEM, { "CUSTOM CONTENT         ON", "CUSTOM CONTENT        OFF" }, 2, 13, &chosen.stock, 1, RUN_CUSTOM, "stock" },
    { SYSTEM, { "CLEAR SAVED DATA        >" }, .stock = 1, .run = RUN_CLEAR },
};
enum { ROWS = sizeof rows / sizeof rows[0], LINES = 10 };   /* a section: six rows at most */
enum { BOOT_SOLO, BOOT_TIME_TRIAL, BOOT_MULTIPLAYER, BOOT_VERSUS, BOOT_SPECTATOR, BOOT_OPTIONS, BOOT_ROWS, BOOT_BENCHMARK };
static const char *const boot_rows[BOOT_ROWS] = {
    [BOOT_SOLO] = "START SOLO GAME", [BOOT_TIME_TRIAL] = "START TIME TRIAL GAME", [BOOT_MULTIPLAYER] = "START MULTIPLAYER GAME",
    [BOOT_VERSUS] = "START HEAD TO HEAD GAME", [BOOT_SPECTATOR] = "START SPECTATOR MODE", [BOOT_OPTIONS] = "OPTIONS MENU" };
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

void settings_benchmark(void) {
    settings = DEFAULTS;
    settings.benchmark = settings.spectator = 1;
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
    menu_input_t in = { .a = pressed.a, .r = pressed.r, .leave = pressed.start || pressed.b };
    in.across = pressed.d_left ? -1 : pressed.d_right ? 1 : 0;
    in.down = pressed.d_up ? -1 : pressed.d_down ? 1 : 0;
    in.page = pressed.c_left ? -1 : pressed.c_right ? 1 : 0;
    if (how & MENU_C && in.page) in.across = in.page;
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

/* The course select's back (select_screen.c ROLE_COURSE_BG), going to the left a quarter of a pixel each sixtieth of a second,
 * between the pixels too: whole ones, four frames apart, were steps to see. Its whole width, wider than the screen, is one
 * turn of the arcade's layer, so its ends meet (tools/scene/convert_select.py). Darkened as it is drawn, dithered: its
 * colours move smoothly too. */
void menu_back(const screen2d_t *art) {
    if (!art || !art->file) {
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, 0, 320, 240);
        return;
    }
    static float at;
    static uint64_t last;
    const uint64_t now = get_ticks();
    /* By whole frames: the time between two is never even to the last bit. */
    float frames = last ? roundf(TIMER_MICROS_LL(now - last) * 60e-6f) : 0;
    last = now;
    if (frames < 1) frames = 1;
    if (frames > 6) frames = 6;
    const surface_t *const image = &screen2d_part(art, 1)->image;
    const int turn = image->width;
    at += 0.25f * frames;
    if (at >= turn) at -= turn;
    const int kept = (int)ceilf(turn - at), across = kept < 320 ? kept : 320;   /* pixels before the seam */
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, PRIM, 0), (0, 0, 0, 1)));
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_dithering(DITHER_SQUARE_NONE);
    rdpq_set_prim_color(RGBA32(80, 80, 80, 255));   /* the art's two greys to colours the screen has: no dither in them */
    enum { STRIP = 6 };   /* rows of 321 texels the texture memory holds */
    for (int y = 0; y < 240 && y < image->height; y += STRIP) {
        const int end = y + STRIP < image->height ? y + STRIP : image->height, first = (int)at;
        rdpq_tex_upload_sub(TILE0, image, NULL, first, y, first + 321 < turn ? first + 321 : turn, end);
        rdpq_texture_rectangle(TILE0, 0, y, across, end, at, y);
        if (across < 320) {
            rdpq_tex_upload_sub(TILE0, image, NULL, 0, y, 321 - across, end);
            rdpq_texture_rectangle(TILE0, across, y, 320, end, at + across - turn, y);
        }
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
/* A line in small letters across the picture's foot, or the one under it. */
static void menu_hint(int under, const char *text) {
    rdpq_text_print(&(rdpq_textparms_t){ .width = 320, .align = ALIGN_CENTER }, 1, 0, 219 + 10 * under, text);
}
/* The rows shown, of all the options menu's. */
static unsigned rows_shown(uint8_t out[ROWS]) {
    unsigned n = 0;
    for (unsigned r = 0; r < ROWS; ++r)
        if ((!chosen.stock || rows[r].stock) && (rows[r].value != &chosen.saturn || sound_saturn_there())) out[n++] = (uint8_t)r;
    return n;
}

/* The options menu, over the boot menu's back: until START or B. 1: START BENCHMARK pushed. */
static int options_run(const screen2d_t *art) {
    const game_settings_t before = chosen;
    unsigned at = (unsigned)testopt("menu", 1) - 1, ask = ASK_IDLE;
    int benchmark = 0;
    /* Checks without a pad: A pushed on that row so many times, C-right, R. */
    int pushes = testopt("menu_push", 0), pages_on = testopt("menu_page", 0), r_push = testopt("menu_r", 0);
    int restored = 0;
    debugf("GAME options menu\n");
    for (uint32_t frame = 0;; ++frame) {
        uint8_t shown[ROWS];
        unsigned count = rows_shown(shown);
        const menu_input_t in = menu_input(0);
        if (in.leave) break;
        if (in.down) at = (at + count + (unsigned)in.down) % count;
        if (at >= count) at = 0;
        const int page_by = pages_on ? (--pages_on, 1) : in.page;
        if (page_by) {   /* the next or the last section's first row */
            enum { SECTIONS = sizeof sections / sizeof sections[0] };
            const unsigned to = (rows[shown[at]].section + SECTIONS + (unsigned)page_by) % SECTIONS;   /* each has rows, whatever is hidden */
            for (at = 0; at + 1 < count && rows[shown[at]].section != to; ++at) { }
        }
        if (in.down || page_by) { ask = ASK_IDLE; restored = 0; frame = 0; }
        const row_t *const row = &rows[shown[at]];
        const int across = in.a || (pushes && pushes--) ? 1 : in.across, music = chosen.music == 0;
        if (across) restored = 0;
        if (in.r || (r_push && !pushes && r_push--)) {   /* the rows' settings; the buttons, the screen's size and the records stay */
            chosen = DEFAULTS;
            ask = ASK_IDLE;
            restored = 1;
        } else if (across && row->run == RUN_SETTING) *row->value = (uint8_t)((*row->value + row->count + across) % row->count);
        else if (across > 0 && row->run == RUN_CONTROLS) controls_run(art);
        else if (across > 0 && row->run == RUN_RESIZE) resize_run(art);
        else if (across > 0 && row->run == RUN_BENCHMARK) { benchmark = 1; break; }
        else if (across > 0 && row->run == RUN_SOUND_TEST) { sound_test_run(art); menu_music(); }
        else if (across && row->run == RUN_CUSTOM) {   /* off is asked first, as the clearing is; on again is not */
            if (chosen.stock || (ask == ASK_SURE && across > 0)) {
                chosen.stock ^= 1;
                ask = ASK_IDLE;
            } else ask = across > 0 ? ASK_SURE : ASK_IDLE;
        } else if (across && row->run == RUN_CLEAR) {
            if (ask == ASK_SURE && across > 0) { clear_all(); ask = ASK_DONE; }
            else ask = across > 0 ? ASK_SURE : ASK_IDLE;
        }
        count = rows_shown(shown);   /* CUSTOM CONTENT, off or back on, brings or hides rows: still on the same one */
        for (at = 0; at + 1 < count && &rows[shown[at]] != row; ++at) { }
        if (music != (chosen.music == 0)) menu_music();
        settings_apply();
        if (across && row->value == &chosen.rumble) game_rumble_jolt(0, 5, 400);   /* felt at once */
        render_sharp(settings.unfiltered);   /* seen at once */

        render_begin_2d();
        menu_back(art);
        const char *line[LINES];
        uint8_t place[LINES];
        unsigned n = 0;
        const unsigned section = rows[shown[at]].section;
        unsigned first = at, page = 0, pages = 0;
        while (first && rows[shown[first - 1]].section == section) --first;
        for (unsigned r = 0; r < count; ++r)
            if (!r || rows[shown[r]].section != rows[shown[r - 1]].section) { ++pages; page += r <= at; }
        char title[32];
        snprintf(title, sizeof title, "%s OPTIONS %u/%u", sections[section], page, pages);
        line[n] = title; place[n++] = 3;
        for (unsigned r = first; r < count && rows[shown[r]].section == section; ++r) {   /* the chosen row blinks */
            const row_t *const q = &rows[shown[r]];
            const char *text = q->line[q->value ? *q->value % q->count : 0];
            if (r == at && ask == ASK_SURE) text = q->run == RUN_CLEAR ? "CLEAR ALL?    PUSH AGAIN " : "ARE YOU SURE? PUSH AGAIN ";
            if (r == at && ask == ASK_DONE) text = "SAVED DATA CLEARED       ";
            line[n] = r != at || BLINK(frame) ? text : NULL; place[n++] = (uint8_t)(9 + 5 * (r - first));
        }
        line[n] = "PUSH START"; place[n++] = 42;
        attract_layer_lines(line, place, n);
        menu_hint(0, restored ? "Defaults restored" : "Left, Right: change     B: back");
        menu_hint(1, "C Left, C Right: page     R: restore defaults");
        render_end();
        sound_update();
    }
    if (memcmp(&before, &chosen, sizeof chosen)) settings_save();
    return benchmark;
}

/* The game's version, small, in the bottom right corner. A release's name is the author's to choose. */
#define GAME_VERSION "Pre-release 1"

void settings_run(void) {
    static screen2d_t art;
    screen2d_load(&art, "rom:/select.t2d");
    if (!attract_layer_load()) { screen2d_free(&art); return; }
    unsigned at = 0, no_pad = 0;   /* no_pad: two players asked for without a second controller: said until one is there */
    menu_music();
    debugf("GAME boot menu\n");
    int benchmark = testopt("menu", 0) && options_run(&art);
    for (uint32_t frame = 0; !benchmark; ++frame) {
        static const uint8_t STOCK[] = { BOOT_SOLO, BOOT_OPTIONS };
        const unsigned count = settings.stock ? sizeof STOCK : BOOT_ROWS;
        const menu_input_t in = menu_input(0);
        if (in.down) { at = (at + count + (unsigned)in.down) % count; frame = 0; }
        if (at >= count) at = count - 1;   /* OPTIONS MENU, where it was changed */
        const unsigned mode = settings.stock ? STOCK[at] : at;
        if (in.a || joypad_get_buttons_pressed(JOYPAD_PORT_1).start) {
            if (mode == BOOT_OPTIONS) { benchmark = options_run(&art); frame = 0; at = settings.stock ? 1 : BOOT_OPTIONS; continue; }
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
            place[n++] = (uint8_t)(settings.stock ? 17 + 7 * r : r == BOOT_OPTIONS ? 35 : 9 + 5 * r);   /* the modes, then the options */
        }
        line[n] = no_pad ? "CONNECT CONTROLLER 2" : "PUSH START"; place[n++] = 42;
        attract_layer_lines(line, place, n);
        menu_hint(0, "Hold Z and press START: this menu, at any time");
        rdpq_text_print(&(rdpq_textparms_t){ .width = 288, .align = ALIGN_RIGHT }, 1, 16, 230, GAME_VERSION);
        render_end();
        sound_update();
    }
    if (benchmark) at = BOOT_BENCHMARK;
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
