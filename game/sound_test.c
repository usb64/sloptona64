/* The sound test: game/sound_test.h. A number in the manner of Sega's own (two hex digits: left and right turn the second,
 * up and down the first), the arcade's name for the sound under it (tools/sound_names.py), and a cube that spins, its
 * faces a picture of the author's cat (game/art/cat.png), turned by the C buttons. */
#include <libdragon.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "sound_test.h"
#include "attract_layer.h"
#include "audio/music_map.h"
#include "game_settings.h"
#include "render.h"
#include "sound.h"
#include "testopt.h"

/* The sounds: the index's lines in its order (music, effects, voices), then what has no line there. */
enum { EXTRA_ENGINE = 1, EXTRA_RAIN, EXTRA_DRUMS };
#define SATURN UINT32_C(0xcd0000)   /* + the track: a piece of the Saturn's */
typedef struct { uint32_t command; char name[32]; uint8_t music, loops; } entry_t;   /* command: the sound board's, SATURN or an EXTRA */

static entry_t *entries_load(unsigned *count) {
    unsigned n = 0, room = 0;
    entry_t *e = NULL;
    char line[160];
    FILE *f = fopen("rom:/index.txt", "r");
    while (f && fgets(line, sizeof line, f)) {   /* kind, path, loops, title */
        char *path = strchr(line, '\t'), *loops = path ? strchr(path + 1, '\t') : NULL, *title = loops ? strchr(loops + 1, '\t') : NULL;
        if (!title) continue;
        if (n + 4 > room) e = realloc(e, (room += 64) * sizeof *e);
        entry_t *const x = &e[n];
        *x = (entry_t){ .music = line[0] == 'M', .loops = loops[1] == '1' };
        title[1 + strcspn(title + 1, "\r\n")] = 0;
        char *const other = strchr(title + 1, '\t');   /* a command that shares the path's recording (game/sound.c) */
        if (other) *other = 0;
        snprintf(x->name, sizeof x->name, "%s", title + 1);
        if (!strncmp(path + 1, "saturn/t", 8)) x->command = SATURN | (unsigned)strtoul(path + 9, NULL, 10);
        else if (x->music) {   /* music/tNN.wav64: the command that starts that track */
            const unsigned track = (unsigned)strtoul(path + 8, NULL, 10);
            for (unsigned i = 0; i < sizeof nm_music_map / sizeof nm_music_map[0]; ++i)
                if (nm_music_map[i].track == track) x->command = nm_music_map[i].command;
        } else x->command = (uint32_t)strtoul(other ? other + 1 : path + 6, NULL, 16);   /* sfx/eCCCCCC.wav64 */
        if (x->command) ++n;
    }
    if (f) fclose(f);
    if (!e) e = malloc(3 * sizeof *e);
    e[n++] = (entry_t){ EXTRA_ENGINE, "ENGINE", 0 };
    e[n++] = (entry_t){ EXTRA_RAIN, "RAIN", 0 };
    e[n++] = (entry_t){ EXTRA_DRUMS, "PAUSE DRUMS", 1 };
    *count = n;
    return e;
}

/* ---- The cube -------------------------------------------------------------- */
/* The picture in four tiles that fit TMEM (41x41, a texel shared between neighbours), each drawn on every face seen; the
 * cube is convex: the faces turned away left out, no depth needed. */
enum { SIDE = 81, TILE_SIDE = 41 };
/* The screen's lines (attract_layer.c's rows of 4 pixels from y 24, a line three of them), and between them the cube's room:
 * the ball its corners turn in fills it less two pixels, so no turn of it reaches the text. */
enum { ROW_TITLE = 0, ROW_NUMBER = 4, ROW_NAME = 7, ROW_KEYS = 11, ROW_PORT = 31, ROW_BY = 34, ROW_START = 45 };
enum { CUBE_TOP = 24 + 4 * (ROW_KEYS + 3), CUBE_BOTTOM = 24 + 4 * ROW_PORT, CUBE_ROOM = (CUBE_BOTTOM - CUBE_TOP) / 2 - 2 };
static void cube_draw(const surface_t *picture, float spin, float yaw, float pitch) {
    /* the cube's own turn about its upright and a slant, then the view's */
    const float tilt = 0.45f * sinf(spin * 0.37f), cs = cosf(spin), ss = sinf(spin), ct = cosf(tilt), st = sinf(tilt);
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    static const int8_t FACES[6][3][3] = {   /* outward, along the picture's rows, down its columns */
        { { 0, 0, 1 }, { 1, 0, 0 }, { 0, -1, 0 } }, { { 0, 0, -1 }, { -1, 0, 0 }, { 0, -1, 0 } },
        { { 1, 0, 0 }, { 0, 0, -1 }, { 0, -1, 0 } }, { { -1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } },
        { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } } };
    float axis[6][3][3];
    for (unsigned f = 0; f < 6; ++f)
        for (unsigned k = 0; k < 3; ++k) {
            const float x = FACES[f][k][0], y = FACES[f][k][1], z = FACES[f][k][2];
            const float x1 = cs * x + ss * z, z1 = cs * z - ss * x;                     /* spin */
            const float x2 = ct * x1 - st * y, y2 = st * x1 + ct * y;                   /* slant */
            const float x3 = cy * x2 + sy * z1, z3 = cy * z1 - sy * x2;                 /* the view round it */
            axis[f][k][0] = x3; axis[f][k][1] = cp * y2 - sp * z3; axis[f][k][2] = sp * y2 + cp * z3;
        }
    enum { X = 160, Y = (CUBE_TOP + CUBE_BOTTOM) / 2 };
    const float FAR = 5.0f, FOCUS = CUBE_ROOM * sqrtf(FAR * FAR - 3) / sqrtf(3);   /* the eye FAR half sides from the middle */
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
    rdpq_mode_persp(true);
    rdpq_mode_filter(settings.unfiltered ? FILTER_POINT : FILTER_BILINEAR);
    for (unsigned tile = 0; tile < 4; ++tile) {
        const int s0 = (int)(tile & 1) * (TILE_SIDE - 1), t0 = (int)(tile >> 1) * (TILE_SIDE - 1);
        rdpq_tex_upload_sub(TILE0, picture, NULL, s0, t0, s0 + TILE_SIDE, t0 + TILE_SIDE);
        for (unsigned f = 0; f < 6; ++f) {
            const float *const n = axis[f][0], *const u = axis[f][1], *const v = axis[f][2];
            if (n[2] * FAR <= 1.0f) continue;   /* its middle is n: seen when the eye (0, 0, FAR) is on its outer side */
            float p[4][5];
            for (unsigned c = 0; c < 4; ++c) {
                const float s = s0 + (c == 1 || c == 2 ? TILE_SIDE - 1 : 0), t = t0 + (c >= 2 ? TILE_SIDE - 1 : 0);
                const float a = s * 2 / (SIDE - 1) - 1, b = t * 2 / (SIDE - 1) - 1;
                const float z = FAR - (n[2] + a * u[2] + b * v[2]);
                p[c][0] = X + FOCUS * (n[0] + a * u[0] + b * v[0]) / z;
                p[c][1] = Y - FOCUS * (n[1] + a * u[1] + b * v[1]) / z;
                p[c][2] = s + 0.5f; p[c][3] = t + 0.5f; p[c][4] = 1 / z;
            }
            /* lit from over the viewer's left shoulder */
            float light = 0.45f + 0.6f * (-0.35f * n[0] + 0.5f * n[1] + 0.79f * n[2]);
            light = light > 1 ? 1 : light < 0.3f ? 0.3f : light;
            const uint8_t g = (uint8_t)(255 * light);
            rdpq_set_prim_color(RGBA32(g, g, g, 255));
            rdpq_triangle(&TRIFMT_TEX, p[0], p[1], p[2]);
            rdpq_triangle(&TRIFMT_TEX, p[0], p[2], p[3]);
        }
    }
}

/* ---- The screen ------------------------------------------------------------- */
static void silence(void) { sound_pause(0); sound_stop(); }

void sound_test_run(const screen2d_t *back) {
    static screen2d_t art;
    static entry_t *entries;
    free(entries); entries = NULL;
    unsigned count;
    entries = entries_load(&count);
    screen2d_load(&art, "rom:/cat.t2d");
    const screen2d_part_t *const picture = screen2d_part(&art, 0);
    /* Heard whatever the settings say, at the full volume. */
    silence();
    sound_music_enable(1); sound_effects_enable(1); sound_engine_volume(0); sound_saturn(0);
    const uint64_t start = get_ticks();
    float yaw = 0, pitch = 0.35f, last = 0, revs = 0;
    unsigned at = (unsigned)testopt("sound", 0) % count;
    int engine = 0, playing = -1, test = testopt("sound", -1) >= 0;
    debugf("GAME sound test: %u sounds\n", count);
    for (;;) {
        const menu_input_t in = menu_input(MENU_REPEAT);
        const joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1), pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        if (pressed.start) break;
        if (in.across) at = (at + count + (unsigned)in.across) % count;
        if (in.down) {   /* the first digit, round within the second's column */
            const unsigned column = at % 16, rows = (count - column + 15) / 16;
            at = column + (at / 16 + rows + (unsigned)-in.down) % rows * 16;
        }
        const entry_t *const e = &entries[at];
        if (pressed.b) { silence(); engine = 0; playing = -1; }
        if (in.a || test) {
            test = 0;
            if (e->music || e->command == EXTRA_RAIN || playing < 0 || entries[playing].command <= EXTRA_DRUMS) silence();   /* effects over the music, as in a race */
            engine = 0;
            if (e->command == EXTRA_ENGINE) { engine = 1; revs = 0; }
            else if (e->command == EXTRA_RAIN) sound_rain(SOUND_RAIN_OPEN);
            else if (e->command == EXTRA_DRUMS) sound_pause(1);
            else if (e->command >> 16 == SATURN >> 16) { sound_saturn(1); sound_music_piece(e->command & 0xff, e->loops); sound_saturn(0); }
            else sound_command(e->command);
            if (e->music || playing < 0 || !entries[playing].music) playing = (int)at;
            debugf("GAME sound test %02X: %s\n", at, e->name);
        }
        const float now = TIMER_MICROS_LL(get_ticks() - start) / 1e6f, dt = now - last;
        last = now;
        if (engine) {   /* from idling up to the red line and down again */
            revs += dt;
            sound_command(0xbe1700u | (unsigned)(66.0f - 46.0f * cosf(revs * 1.2f)));
        }
        const float turn = 2.0f * (dt < 0.1f ? dt : 0.1f);
        yaw += turn * (held.c_right - held.c_left);
        pitch += turn * (held.c_up - held.c_down);
        pitch = pitch > 1.5f ? 1.5f : pitch < -1.5f ? -1.5f : pitch;

        render_begin_2d();
        menu_back(back);
        screen2d_darken(165);   /* darker than the menus: the text and the cube stand out */
        if (picture) cube_draw(&picture->image, now * 0.9f, yaw, pitch);
        char number[16];
        snprintf(number, sizeof number, "< %02X >", at);
        const char *const line[] = { "SOUND TEST", number, e->name, "A:PLAY    B:STOP", "N64 port of the recomp by", "windowWizard and Claude Code",
                                     "Press Start to Exit" };
        static const uint8_t place[] = { ROW_TITLE, ROW_NUMBER, ROW_NAME, ROW_KEYS, ROW_PORT, ROW_BY, ROW_START };
        attract_layer_lines(line, place, 7);
        /* Whose game it is, in small letters. */
        static const char *const owner[] = { "Daytona USA, its music and its sounds are by SEGA.", "This fan port is not made or endorsed by SEGA." };
        for (int i = 0; i < 2; ++i) rdpq_text_print(&(rdpq_textparms_t){ .width = 320, .align = ALIGN_CENTER }, 1, 0, (float)(184 + 10 * i), owner[i]);
        render_end();
        sound_update();
    }
    silence();
    sound_effects_enable(!settings.effects_off);   /* the music's own setting: the caller's */
    sound_engine_volume(settings.engine);
    sound_saturn(settings.saturn);
    screen2d_free(&art);
    free(entries); entries = NULL;
}
