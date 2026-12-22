/* The name entry: game/name_screen.h.
 *
 * Logic: upstream's (nm_race_postresult_step for phases 29/30: 1920 ticks, ae1005 at the entry or the fade
 * be1a10 without a record; nm_name_scene_step: the 32-tick entrance, the letter under the stick, A accepts,
 * 20 seconds; nm_name_commit: the special names and the announcer's reply; then the exit animation).
 * Drawing follows upstream's name_render.c and name_labels.c: the static blocks behind and in front, the 29
 * letters and the marker as flat-shaded 3D models (lit as upstream's nm_face_lighting_eval, coloured from the
 * arcade's translated palette, focus 280 about (248, 208)), the record's rank and times, the countdown. The
 * RDP draws the models without a depth buffer, in upstream's order. */
#include <libdragon.h>
#include "game_settings.h"
#include <math.h>
#include <string.h>
#include "name_screen.h"
#include "screen2d.h"
#include "render.h"
#include "sound.h"
#include "gameplay/name_scene.h"
#include "name_data.h"          /* upstream prepare_models.py --name-header */
#include "name_entry_data.h"    /* upstream prepare_race_records.py: the special names */
#include "result_actor.h"       /* nm_result_time_glyphs */

#define TICK_HZ 57.5242

/* Upstream include/race.h's phases 29/30 (its name clashes with game/race.h), as it is there: the name entry's
 * 1920 ticks; a negative timer returns to the attract, zero only stops the name actor. */
typedef struct {
    uint32_t timer, name_flags, audio_command;
    uint8_t phase, cabinet_flags, start_name, return_to_attract;
} nm_race_postresult_t;
static int nm_race_postresult_step(nm_race_postresult_t *s, uint32_t notification) {
    if (!s || (s->phase != 29 && s->phase != 30)) return 0;
    s->audio_command = 0; s->start_name = 0; s->return_to_attract = 0;
    if (s->phase == 29) {
        s->phase = 30; s->timer = 1920;
        if (notification) {
            s->name_flags |= UINT32_C(0x80000000);
            s->audio_command = UINT32_C(0xae1005); s->start_name = 1;
            return 1;
        }
    } else {
        --s->timer;
        if (!s->timer) { s->name_flags &= UINT32_C(0x7fffffff); return 1; }
        if (!(s->timer & UINT32_C(0x80000000))) return 1;
    }
    s->cabinet_flags &= 128u;
    s->audio_command = UINT32_C(0xbe1a10);
    s->return_to_attract = 1; s->phase = 2;
    return 1;
}

enum { ROLE_STATIC = 1, ROLE_COUNTDOWN = 16, ROLE_TIME = 32, ROLE_RANK = 48 };

/* ---- the models ---- */

typedef struct {
    uint8_t count, flags;
    uint16_t header[4];
    float normal[3], diffuse, ambient, scale;
    uint8_t control, pad[3];
    float v[4][3];
} face_t;
typedef struct { face_t *faces; unsigned count; } model_t;

static uint8_t *mesh_file;
static model_t models[30];
static int material_of[2];   /* our two headers -> nm_name_material_headers' rows */

static float be_float(const uint8_t *p) {
    const uint32_t u = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    float f; memcpy(&f, &u, 4); return f;
}
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static int load_models(void) {
    int size;
    mesh_file = asset_load("rom:/name.nms", &size);
    if (!mesh_file || memcmp(mesh_file, "NMS1", 4) || be16(mesh_file + 4) != 30) return 0;
    /* Unpacked model by model (the file's floats are big-endian, as the CPU's): 29394 faces of 88 bytes are
     * 2.5 MB, which as one block a fragmented heap after a race may not have; the file is freed after. */
    const uint8_t *p = mesh_file + 8;
    for (unsigned m = 0; m < 30; ++m) {
        const unsigned n = be16(p); p += 2;
        face_t *out = models[m].faces = malloc(n * sizeof *out);
        models[m].count = n;
        if (!out && n) { debugf("GAME name entry: no memory for model %u\n", m); return 0; }
        for (unsigned f = 0; f < n; ++f, ++out) {
            out->count = p[0]; out->flags = p[1];
            for (int i = 0; i < 4; ++i) out->header[i] = be16(p + 2 + 2 * i);
            for (int i = 0; i < 3; ++i) out->normal[i] = be_float(p + 10 + 4 * i);
            out->diffuse = be_float(p + 22); out->ambient = be_float(p + 26); out->scale = be_float(p + 30);
            out->control = p[34];
            for (unsigned k = 0; k < out->count && k < 4; ++k)
                for (int i = 0; i < 3; ++i) out->v[k][i] = be_float(p + 38 + 12 * k + 4 * i);
            p += 38 + 12 * out->count;
        }
    }
    free(mesh_file); mesh_file = NULL;
    return 1;
}

static void free_models(void) {
    for (unsigned m = 0; m < 30; ++m) { free(models[m].faces); models[m].faces = NULL; models[m].count = 0; }
    free(mesh_file); mesh_file = NULL;
}

static unsigned material(const face_t *f) {
    for (unsigned i = 0; i < 2; ++i)
        if (!memcmp(f->header, nm_name_material_headers[i], 8)) return i;
    return 0;
}

/* One model under a pose (upstream's 3x4: x' = m0 x + m3 y + m6 z + m9). */
static void draw_model(unsigned binding, const float m[12]) {
    if (binding >= 30) return;
    const model_t *model = &models[binding];
    for (unsigned f = 0; f < model->count; ++f) {
        const face_t *face = &model->faces[f];
        float p[4][3], s[4][2];
        int behind = 0;
        for (unsigned k = 0; k < face->count; ++k) {
            const float *v = face->v[k];
            for (int a = 0; a < 3; ++a) p[k][a] = m[a] * v[0] + m[a + 3] * v[1] + m[a + 6] * v[2] + m[a + 9];
            if (p[k][2] < 0.02f) behind = 1;
        }
        if (behind) continue;
        /* nm_face_lighting_eval, mode 1: the source normal turned by the pose, light (0, 0, 1). */
        float n[3];
        for (int a = 0; a < 3; ++a) n[a] = m[a] * face->normal[0] + m[a + 3] * face->normal[1] + m[a + 6] * face->normal[2];
        /* Unit length: the pose's scale (0.02) would leave only the ambient term (the arcade's letters are lit). */
        const float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len > 0) for (int a = 0; a < 3; ++a) n[a] /= len;
        const float dotl = n[2], dotp = n[0] * p[2][0] + n[1] * p[2][1] + n[2] * p[2][2];
        if (!(face->flags & 1) && dotp < 0) continue;   /* its back */
        float lum = (dotl * dotp < 0 ? 0 : fabsf(dotl)) * face->diffuse + face->ambient;
        float spec = 2 * dotl * n[2] - 1.0f;
        if (spec < 0 || face->control == 0) spec = 0;
        if (face->control >> 1) spec *= spec;
        if (face->control >> 2) spec *= spec;
        if ((face->control + 1) >> 3) spec *= spec;
        lum += spec * face->scale;
        if (lum < 0) lum = 0;
        if (lum > 255) lum = 255;
        const uint32_t argb = nm_name_colors[material_of[material(face)]][0][((unsigned)lum & 255) >> 2];
        rdpq_set_prim_color(RGBA32(argb >> 16 & 255, argb >> 8 & 255, argb & 255, 255));
        for (unsigned k = 0; k < face->count; ++k) {
            s[k][0] = (RENDER_FIT_X + (248.0f + 280.0f * p[k][0] / p[k][2]) * RENDER_FIT) * (display_get_width() / 320.0f);
            s[k][1] = (RENDER_FIT_Y + (208.0f - 280.0f * p[k][1] / p[k][2]) * RENDER_FIT) * (display_get_height() / 240.0f);
        }
        rdpq_triangle(&TRIFMT_FILL, s[0], s[1], s[2]);
        if (face->count == 4) rdpq_triangle(&TRIFMT_FILL, s[0], s[2], s[3]);
    }
}

/* ---- the screen ---- */

static screen2d_t art;
static nm_name_scene_t scene;
static unsigned draw_phase, completion_phase;
static uint16_t completion_tick;
static uint32_t frame;
static const race_record_result_t *rec;

/* Arcade pixels to the screen as the art is fitted (RENDER_FIT, tools/scene/convert_name.py). */
static int n64x(float a) { return RENDER_FIT_X + (int)lrintf(a * RENDER_FIT); }
static int n64y(float a) { return RENDER_FIT_Y + (int)lrintf(a * RENDER_FIT); }

static void draw_static(int foreground) {
    screen2d_mode(1);
    for (unsigned i = 0; i < 4 && i < art.data_count; ++i)
        if (art.data[i] == foreground) screen2d_draw(&art, ROLE_STATIC + i, 0, 0);
}

/* upstream nm_name_labels_record: the record's rank (1st..24th) and its times. */
static void draw_record(void) {
    if (!rec->record) return;
    const unsigned rank = rec->record->rank;
    if (!rank || rank > 24) return;
    screen2d_mode(1);
    if (rank >= 10) screen2d_draw(&art, ROLE_RANK + rank / 10, n64x(24), n64y(32));
    screen2d_draw(&art, ROLE_RANK + rank % 10, n64x(40), n64y(32));
    const unsigned last = rank % 10, suffix = rank / 10 == 1 || last < 1 || last > 3 ? 13 : 9 + last;
    screen2d_draw(&art, ROLE_RANK + suffix, n64x(56), n64y(32));
    const uint32_t times[2] = { rec->record->time_copy, rec->best_lap };
    for (unsigned t = 0; t < (rec->completed ? 2u : 1u); ++t) {
        uint16_t glyphs[8];
        nm_result_time_glyphs(times[t], glyphs);
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned code = glyphs[i] & 255;
            if (code == 0x20) continue;
            const unsigned glyph = code == 0x27 ? 10 : code == 0x22 ? 11 : code - 0x30;
            screen2d_draw(&art, ROLE_TIME + glyph, n64x((t ? 376 : 152) + 8 * i), n64y(336));
        }
    }
}

static void draw_countdown(int seconds) {
    if (seconds < 0) return;
    screen2d_mode(1);
    if (seconds >= 10) screen2d_draw(&art, ROLE_COUNTDOWN + seconds / 10, n64x(432), n64y(40));
    screen2d_draw(&art, ROLE_COUNTDOWN + seconds % 10, n64x(448), n64y(40));
}

static void draw_models(void) {
    const nm_drive_params_t *math = race_math();
    if (!math) return;
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    const nm_name_layout_t *layout = &nm_name_layout_data;
    float pose[12];
    unsigned binding;
    if (draw_phase == 1) return;   /* the commit's setup tick has no models */
    if (draw_phase) {
        for (unsigned g = 0; g < 29; ++g)
            if (nm_name_exit_pose(math, layout, g, draw_phase, completion_tick, pose)) draw_model(g, pose);
        for (unsigned i = 0; i < scene.entry.count; ++i) {
            const uint8_t c = scene.entry.name[i];
            const unsigned b = c == '.' ? 26 : c >= 'A' && c <= 'Z' ? (unsigned)(c - 'A') : 30;
            if (b < 30 && nm_name_initial_pose(math, layout->initial_x[i], 0, pose)) draw_model(b, pose);
        }
        return;
    }
    if (scene.draw_intro >= 0) {
        for (unsigned g = 0; g < 29; ++g) {
            const float radius = (float)scene.draw_intro * 0.03f + layout->radius[g];
            if (nm_name_ring_pose(math, radius, layout->angle[g], (uint16_t)((unsigned)scene.draw_intro << 11), pose))
                draw_model(g, pose);
        }
        return;
    }
    const unsigned draws = nm_name_draw_count(&scene.draw_entry);
    for (unsigned d = 0; d < draws; ++d)
        if (nm_name_draw_pose(math, layout, &scene.draw_entry, &scene.marker, frame, d, &binding, pose))
            draw_model(binding, pose);
}

static void draw(void) {
    render_begin_2d();
    rdpq_clear(RGBA32(0, 0, 0, 0));
    draw_static(0);
    draw_models();
    draw_static(1);
    draw_record();
    draw_countdown(scene.draw_intro < 0 && !completion_phase ? (int)scene.draw_seconds : -1);
    render_end();
}

void name_run(const race_record_result_t *record) {
    rec = record;
    nm_race_postresult_t post = { .phase = 29 };
    if (!nm_race_postresult_step(&post, record->notification)) return;
    if (post.audio_command) sound_command(post.audio_command);
    if (!post.start_name) { debugf("GAME no record: no name entry\n"); return; }
    for (unsigned i = 0; i < 2; ++i) material_of[i] = (int)i;
    screen2d_free(&art); free_models();   /* a run left by the reboot */
    if (!screen2d_load(&art, "rom:/name.t2d") || !load_models() || !nm_name_scene_init(&scene, &nm_name_layout_data)) {
        debugf("GAME name entry: no art\n");
        screen2d_free(&art); free_models();
        return;
    }
    debugf("GAME name entry: record rank %lu\n", (unsigned long)(record->record ? record->record->rank : 0));
    int committed = 0, accept = 0;
    draw_phase = completion_phase = 0; completion_tick = 0; frame = 0;
    const uint64_t start = get_ticks();
    uint64_t done = 0;
    for (;;) {
        game_poll();
        const joypad_inputs_t pad = joypad_get_inputs(JOYPAD_PORT_1);
        const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        int x = pad.stick_x * 127 / 80;
        if (pad.btn.d_left) x = -127;
        if (pad.btn.d_right) x = 127;
        const int8_t steering = (int8_t)(x > 127 ? 127 : x < -127 ? -127 : x);
        accept |= pressed.a || pressed.start;
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        int over = 0;
        for (unsigned k = 0; k < 4 && done < due && !over; ++k, ++done) {
            ++frame;
            if (!nm_race_postresult_step(&post, record->notification)) { over = 1; break; }
            if (post.audio_command) sound_command(post.audio_command);
            if (post.return_to_attract || !(post.name_flags & UINT32_C(0x80000000))) { over = 1; break; }
            if (!committed) {
                const int result = nm_name_scene_step(&scene, &nm_name_layout_data, steering, (unsigned)accept);
                accept = 0;   /* one press accepts once */
                if (!result) { over = 1; break; }
                for (unsigned i = 0; i < 2; ++i) if (scene.commands[i]) sound_command(scene.commands[i]);
                if (result == 2) {
                    nm_name_commit_t commit = { 0 };
                    uint32_t dummy = 0;
                    uint32_t *name = record->record ? &record->record->name : &dummy;
                    if (!nm_name_commit(&scene.entry, &nm_name_rules, frame, record->notification, name, &commit)) {
                        over = 1; break;
                    }
                    post.timer = commit.timer;
                    if (commit.command) sound_command(commit.command);
                    committed = 1; completion_phase = commit.phase; completion_tick = 0;
                    debugf("GAME name: %c%c%c\n", scene.entry.name[0], scene.entry.name[1], scene.entry.name[2]);
                }
            } else if (completion_phase == 4 || completion_phase == 6) {
                ++completion_phase; completion_tick = 0; draw_phase = 1;
            } else {
                ++completion_tick;
                if (completion_phase == 7 && completion_tick > 20) completion_tick = 20;
                draw_phase = completion_phase;
            }
        }
        if (done < due) done = due;
        if (over) break;
        draw();
        sound_update();
    }
    rspq_wait();
    screen2d_free(&art);
    free_models();
    debugf("GAME name entry over\n");
}
