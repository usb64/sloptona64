/* The race: upstream's native simulation (platform/dreamcast-native), ticked
 * as code/practice.c ticks it (and tests/trace_race_native.c, whose
 * production mode the race test ROM checks bit for bit), with the pad's
 * controls; and what a frame of it shows, for the renderer.
 *
 * Not yet here: the sound commands of a tick, the HUD, the podium and the
 * results after the finish, the pit crew's and the props' draws. */
#include <libdragon.h>
#include "rint.h"
#include <string.h>
#include "race.h"
#include "race_scene.h"
#include "race_intent_data.h"
#include "race_start_data.h"
#include "race_record_data.h"
#include "intro_scene.h"
#include "clock_scene.h"
#include "visibility.h"
#include "pose.h"
#include "player_parts.h"
#include "car_effects.h"
#include "pit_crew.h"
#include "race_camera.h"
#include "course_assets.h"
#include "settings.h"
#include "steer_curve.h"
#include "race_sound.h"
#include "audio/music_select.h"
#include "hud_game.h"
#include "shifter.h"
#include "player_wheels.h"   /* generated: tools/native/player_wheels.py */
#include "race_sim.h"
#include "game_settings.h"
#include "attract.h"
#include "vr_demo.h"
#include "frontend.h"
#include "podium_data.h"     /* nm_attract_courses: each course's cinematic */
#include "props_scene.h"      /* the props (cones) that tumble when the player hits them */
#include "props.h"
#include "expert_actors.h"    /* Expert's birds, horses and statue, ticked with the props */

static nm_race_scene_t race;
static nm_intro_scene_t first_view, *seen = &first_view;   /* only view, cells, detail, reflection: as practice.c */
#define presentation (*seen)   /* multiplayer: the seated driver's (race_seat) */
static nm_drive_params_t *math;
static nm_contact_pack_t contact;
static nm_road_pack_t road;
static nm_path_pack_t paths[8];
static nm_scenery_pack_t scenery;
static nm_road_marks_t marks;
static uint8_t steer_table[256];
static nm_controls_t last;
static uint32_t view_held;
static unsigned transmission;
/* The sound side of the race, from power-on as the reference keeps it (tests/trace_race_native.c). */
static nm_race_sound_t race_sound = NM_RACE_SOUND_BOOT;
static uint8_t front_smoke;
static nm_race_sound_beep_t beep;
static nm_race_sound_cooldowns_t cooldowns;
static uint8_t ambient[2];
static uint32_t commands[48];
static unsigned command_count;
/* Multiplayer (race_set_multiplayer; upstream patch 0014): nm_race_duo.car is the second driver's car. */
nm_race_duo_t nm_race_duo;
uint8_t nm_race_unseen;   /* race_input_t's, of the tick that runs (upstream patch 0015) */
static uint32_t rumbles[2][8];      /* each driver's effects of the ticks since race_rumble_commands */
static uint8_t rumble_count[2];
/* Two drivers on one speaker: whether the second's command is heard too: an effect the first's tick does not play, a voice
 * that is neither the last one again nor over another. */
static int heard(uint32_t command) {
    static uint32_t voice, voice_tick;
    if (command >> 16 == 0x9e) {
        for (unsigned i = 0; i < command_count; ++i) if (commands[i] == command) return 0;
        return 1;
    }
    const uint32_t since = race.ticks - voice_tick;
    if (nm_race_duo.second && (since < 128 || (command == voice && since < 640))) return 0;
    voice = command; voice_tick = race.ticks;
    return 1;
}
static void sound(uint32_t command) {
    if (nm_race_duo.car && command >> 16 != 0xbe) {
        const unsigned seat = nm_race_duo.second;
        if (command >> 16 == 0x9e && rumble_count[seat] < 8) rumbles[seat][rumble_count[seat]++] = command;
        if (command && !heard(command)) return;
    }
    if (command && command_count < sizeof commands / sizeof commands[0]) commands[command_count++] = command;
}
/* The windows' twins with Advanced's tunnel texture (race_set_tunnel_twins: pairs mesh, twin) and which are shown:
 * [0] the shared windows (the opponents'), [1] the player's (upstream nm_practice_render_tunnel's two materials). */
static const uint16_t *tunnel_twins;
static unsigned tunnel_twin_count;
static uint8_t tunnel_windows[2];
static uint16_t tunnel_mesh(uint16_t mesh, int on) {
    if (on)
        for (unsigned i = 0; i < tunnel_twin_count; ++i) if (tunnel_twins[2 * i] == mesh) return tunnel_twins[2 * i + 1];
    return mesh;
}
static const uint32_t *catalog_addresses;  /* the catalogue's model addresses (race_set_catalog) */
static unsigned catalog_address_count;
static nm_race_cameras_t cameras = { nm_race_keyed_tracks,
#ifdef NM_RACE_VIEW_DATA
    nm_race_pit_view_tracks,
#else
    NULL,
#endif
    nm_race_crash_keys, nm_race_crash_times, NM_RACE_CRASH_KEYS };

static int16_t reflection_heading(const nm_player_t *car) {
    int16_t angles[3], heading;
    if (car->camera_mode == 2 && nm_race_view_angles(car, angles, &heading)) return heading;
    return nm_follow_heading(car);
}

static int started;

/* The standing start's signal (Advanced, Expert): the arcade's view-space draws of its five models by race tick
 * (tools/scene/convert_start.py table: "SIG1", first tick, frames, the five addresses; per frame a count, per draw
 * the model and 12 floats). NULL on Beginner (its rolling start has no signal). */
#define SIGNAL_FOCUS 280.0f
static uint8_t *signal_data;
static const uint8_t **signal_frames;
static unsigned signal_first, signal_count;

static void signal_load(unsigned course) {
    char name[24];
    snprintf(name, sizeof name, "rom:/start%u.sig", course);
    int size = 0;
    if (course == 0 || !(signal_data = asset_load(name, &size))) return;
    assertf(size >= 28 && !memcmp(signal_data, "SIG1", 4), "%s: not a start signal table", name);
    signal_first = signal_data[4] << 8 | signal_data[5];
    signal_count = signal_data[6] << 8 | signal_data[7];
    signal_frames = malloc(signal_count * sizeof *signal_frames);
    const uint8_t *at = signal_data + 28;
    for (unsigned i = 0; i < signal_count; ++i) { signal_frames[i] = at; at += 1 + at[0] * 49; }
    assertf(at == signal_data + size, "%s: truncated", name);
}

static unsigned catalog_entry(uint32_t address);

/* The course's world objects the race chooses a mesh of (tools/scene/world_actors.py: "WOB1", the row count; per
 * row kind, cell, flags, variant, the catalogue index of its first mesh, pad, and a PLACED row's placement). */
enum { WORLD_PLACED = 0x200, WORLD_SPIN = 0x400, WORLD_MESHES = 0x800 };
static uint8_t *world_data;
static unsigned world_rows;
/* The live attract (race_attract_start; race_victory_start too runs as 1): 1 its cinematic and ranking (phases 3 to 5: the intro scene, which is then
 * the presentation itself), 2 its V.R. demo (phases 6 and 7: a race scene, drawn as a race without the HUD). */
static int attract;
static uint32_t attract_cells[16];   /* the cinematic's cell bitmaps (nm_scenery_bitmaps), each frame */
static int potato;   /* race_set_potato */
void race_set_potato(int on) { potato = on; }
static int clock_on = 1;
void race_set_clock(int on) { clock_on = on; }

static void world_load(unsigned course) {
    char name[24];
    snprintf(name, sizeof name, "rom:/world%u.obj", course);
    int size = 0;
    free(world_data);
    world_rows = 0;
    if (!(world_data = asset_load(name, &size))) return;
    assertf(size >= 8 && !memcmp(world_data, "WOB1", 4), "%s: not a world object table", name);
    memcpy(&world_rows, world_data + 4, 4);
}

/* The course's frame-counter animations (tools/scene/world_clock.py: clockN.clk; upstream clock_actors.h): per group
 * its condition, cells and window, its frame count and the catalogue index of its animated mesh. */
static uint8_t *clock_data;
static unsigned clock_rows;
enum { CLOCK_ROW = 20 };   /* world_clock.py's CLK3 rows */
static unsigned start_edges;   /* the arcade's START (Expert's statue turns, its bird grows) */
static void clock_load(unsigned course) {
    char name[24];
    snprintf(name, sizeof name, "rom:/clock%u.clk", course);
    int size = 0;
    nm_props_world_actors(NULL, 0);
    free(clock_data);
    clock_rows = 0;
    if (!(clock_data = asset_load(name, &size))) return;
    assertf(size >= 8 && !memcmp(clock_data, "CLK3", 4), "%s: not a clock table", name);
    memcpy(&clock_rows, clock_data + 4, 4);
    const int rows = 8 + CLOCK_ROW * (int)clock_rows;
    assertf(size >= rows && clock_rows <= NM_CLOCK_GROUPS_MAX, "%s: truncated", name);
    nm_props_start_edges(&start_edges);
    if (size > rows) nm_props_world_actors(clock_data + rows, course);   /* they tick with the props */
}

/* The glass of Beginner's stands (223b08: one of 64 models by the bearing of a point from the camera entity, 0, 0 under
 * the cinematic's camera): render.c moves its texture (practice.c practice_object_variants). */
static uint8_t glazing(void) {
    static float origin[2];
    const nm_player_t *car = &race.cars[0].car;
    if (attract == 1 || !race.count) origin[0] = origin[1] = 0.0f;
    else if (car->camera_mode != 1) { origin[0] = car->boundary.ground.position[0]; origin[1] = car->boundary.ground.position[2]; }
    const int32_t angle = nm_force_angle(math, -380.0f - origin[1], origin[0] - 210.0f);
    return (uint32_t)-angle >> 5 & 63u;
}

/* Spectator mode (race_set_spectator): the computer drives the player's car (autopilot.h), and the picture may follow
 * another car (race_watch). */
#include "autopilot.h"
#include "superspeed.h"
#include "tornado.h"
static int spectator;
static autopilot_t autopilots[2];
#define autopilot autopilots[nm_race_duo.second]
static unsigned watched;   /* the car the picture follows: 0 the player's */
static struct {            /* the camera behind a watched opponent, and what it sees */
    float view[12];
    int16_t heading, pitch;
    uint16_t scroll;
    uint8_t set, order[44], level[44];
    uint32_t cells[16];
} watch;

/* Each group whose condition holds this tick (render/scene/practice.c practice_clocks), at its frame, in world
 * coordinates; Expert's actors as their last tick left them (expert_actors.h), a PLACED one with its placement.
 * Coloured when its frame changes (light 3 otherwise: they stand in the world), a PLACED one when it turns. */
static unsigned clock_parts(const uint16_t *catalog, unsigned catalog_count, render_object_t *out, unsigned n,
                            unsigned room) {
    if (potato || !clock_on || !clock_rows) return n;
    nm_clock_input_t in;
    if (!nm_clock_scene_input(&in, &race, &presentation, attract == 1, 0,
                              attract == 1 ? attract_cells : watched ? watch.cells : race.shared.visible_cells)) return n;
    const nm_xa_draw_t *draws = nm_props_world_actor_draws(attract == 1);
    for (unsigned i = 0; i < clock_rows; ++i) {
        const uint8_t *at = clock_data + 8 + CLOCK_ROW * i;
        nm_clock_group_t g = { .cond = at[0], .near = at[1], .shift = at[2], .cell_count = at[3] };
        memcpy(g.cell, at + 4, 4);
        uint16_t entry;
        memcpy(&g.window[0], at + 8, 2); memcpy(&g.window[1], at + 10, 2); memcpy(&g.frames, at + 12, 2);
        memcpy(&entry, at + 14, 2);
        float radius;
        memcpy(&radius, at + 16, 4);
        const int frame = g.cond != NM_CLOCK_ACTOR ? nm_clock_frame(&g, &in) : draws ? draws[i].frame : -1;
        if (frame < 0 || n >= room || entry >= catalog_count || catalog[entry] == 0xffff) continue;
        out[n].mesh = catalog[entry]; out[n].light = 3; out[n].scroll = 0;
        out[n].anim = 1; out[n].frame = (uint8_t)frame; out[n].radius = 0;
        if (radius > 0) {
            float model[12];
            nm_xa_pose_matrix(&draws[i], model);
            if (!nm_pose_compose(presentation.view, model, out[n].matrix)) continue;
            if (g.frames == 1) out[n].anim = 0;   /* the statue: 840 faces, lit once */
            else {
                out[n].light = 0;
                out[n].radius = radius * sqrtf(model[0] * model[0] + model[1] * model[1] + model[2] * model[2]);
            }
        } else memcpy(out[n].matrix, presentation.view, 48);
        ++n;
    }
    return n;
}

/* The value of a kind (render/scene/practice.c practice_object_variants, practice_object_value): the gantry
 * board's START/CHECK/GOAL from the laps, the spinning top's mesh and the crew's pose from the ticks the cell was
 * near, the screen from the tick, the rank boards from the race's order, the slot machine's reels. */
static unsigned world_value(unsigned kind, unsigned cell) {
    const nm_player_t *player = &race.cars[0].car;
    const unsigned n = presentation.object_near_ticks[cell];
    const int cinematic = attract == 1;   /* the attract's: the intro scene's ranks, reels and clock (practice.c) */
    switch (kind) {
    case 1:  return cinematic ? 0u : race.start_flags & 1u ? 2u
                              : (uint32_t)player->checkpoints.total_laps - player->lap.completed <= 1u;
    case 3:  return n & 255u;
    case 4:  return n % 25u / 8u;
    case 5:  return ((cinematic ? presentation.ticks + 3u : race.ticks - 1u) >> 3) & 3u;
    case 6: case 7: case 8: case 9: case 10: return cinematic ? presentation.rank_order[kind - 6] : race.order.rank[kind - 6];
    case 11: case 12: case 13: return (cinematic ? presentation.slot_machine.reel[kind - 11] : race.slot_machine.reel[kind - 11]) & 63u;
    default: return 0;
    }
}

/* The world objects of the cells drawn this frame (practice_object_place): a world-space mesh with the view; a
 * PLACED one with the view times its placement, times the turn about z of 256 x the cell's near ticks (SPIN). */
/* A turn of `angle` about one axis of the model's frame (render/scene/practice.c practice_cone_rotate). */
static void cone_rotate(float m[12], unsigned axis, int16_t angle) {
    if (!angle) return;
    const float turn = (float)(uint16_t)angle * (6.28318530717958647692f / 65536.0f), c = cosf(turn), sn = sinf(turn);
    float *const a = m + (axis == 0 ? 3 : 0), *const b = m + (axis == 2 ? 3 : 6);
    for (unsigned r = 0; r < 3; ++r) {
        const float u = a[r], v = b[r];
        if (axis == 1) { a[r] = u * c + v * sn; b[r] = v * c - u * sn; }
        else { a[r] = u * c - v * sn; b[r] = u * sn + v * c; }
    }
}
static unsigned world_parts(const uint32_t *cells, const uint16_t *catalog, unsigned catalog_count,
                            render_object_t *out, unsigned n, unsigned room) {
    if (potato || race.shared.pit.suspended) return n;   /* the pit suspends the world actors' rows (practice.c) */
    const uint8_t *at = world_data + 8;
    for (unsigned i = 0; i < world_rows; ++i) {
        const unsigned kind = at[0], cell = at[1];
        uint16_t flags, variant, first;
        memcpy(&flags, at + 2, 2); memcpy(&variant, at + 4, 2); memcpy(&first, at + 6, 2);
        const float *placement = flags & WORLD_PLACED ? (const float *)(at + 12) : NULL;
        at += 12 + (placement ? 48 : 0);
        if (kind == NM_OBJECT_CONE) {   /* where the props' last tick drew it (render/scene/practice.c practice_cones) */
            const nm_props_t *props = attract == 1 ? nm_props_intro() : nm_props_race();
            if (props && variant < props->count) {
                const nm_prop_t *c = props->cone + variant;
                if (!c->drawn || n >= room || first >= catalog_count || catalog[first] == 0xffff) continue;
                float model[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, c->x, c->draw_y, c->z };
                cone_rotate(model, 0, c->h54); cone_rotate(model, 2, c->h56); cone_rotate(model, 1, c->yaw);
                cone_rotate(model, 2, c->he); cone_rotate(model, 1, c->hc); cone_rotate(model, 0, c->ha);
                if (!nm_pose_compose(presentation.view, model, out[n].matrix)) continue;
                out[n].mesh = catalog[first]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0;   /* it turns: lit anew */
                ++n;
                continue;
            }
        }
        if (!(cells[cell >> 5] >> (cell & 31) & 1u)) continue;
        const unsigned value = world_value(kind, cell);
        unsigned entry = first;
        if (kind == NM_OBJECT_CONE) {}   /* no props this scene: at rest, by its cell */
        else if (flags & WORLD_MESHES) { if (value > variant) continue; entry += value; }
        else if (value != variant) continue;
        if (n >= room || entry >= catalog_count || catalog[entry] == 0xffff) continue;
        /* shortcut: coloured once, from the view it is first drawn in (the side test and specular of that view),
         * where upstream's world pack holds a light per side; light per side if a face seen from behind looks wrong. */
        out[n].mesh = catalog[entry]; out[n].light = 3; out[n].scroll = 0; out[n].anim = 0;
        if (!placement) memcpy(out[n].matrix, presentation.view, 48);
        else {
            float model[12];
            memcpy(model, placement, 48);
            if (flags & WORLD_SPIN) {
                const float turn = (float)(uint16_t)(256u * presentation.object_near_ticks[cell]) * (6.28318530718f / 65536.0f);
                const float c = cosf(turn), sn = sinf(turn), spin[12] = {c, -sn, 0, sn, c, 0, 0, 0, 1, 0, 0, 0};
                if (!nm_pose_compose(placement, spin, model)) continue;
            }
            if (!nm_pose_compose(presentation.view, model, out[n].matrix)) continue;
        }
        ++n;
    }
    return n;
}

/* The signal's draws of this tick, after the cars: each matrix as the arcade's (focus 280), its x and y rows
 * scaled to the frame's focus, the model's mesh from the catalogue. The arcade draws it over everything, as
 * its HUD: here the whole draw is scaled by SIGNAL_NEAR toward the eye, which leaves its picture as it is
 * and puts it nearer than the player's car (2.9 units at the closest; the signal is 4.7 or more away). */
#define SIGNAL_NEAR 0.4f
#define SIGNAL_RADIUS 2.1f   /* the bar's half width, 1.613 x its scale 1.3: the largest of the five */
#define SIGNAL_MIN_Z 1.0f    /* render.c RENDER_NEAR */
static unsigned signal_parts(float focus, const uint16_t *catalog, unsigned catalog_count, render_object_t *out,
                             unsigned n, unsigned room) {
    if (!signal_data || race.ticks < signal_first || race.ticks - signal_first >= signal_count) return n;
    const uint8_t *at = signal_frames[race.ticks - signal_first];
    const float k = SIGNAL_FOCUS / focus;
    for (unsigned i = 0, count = *at++; i < count; ++i, at += 49) {
        uint32_t address;
        memcpy(&address, signal_data + 8 + 4 * at[0], 4);
        const unsigned entry = catalog_entry(address);
        if (n >= room || entry >= catalog_count || catalog[entry] == 0xffff) continue;
        out[n].mesh = catalog[entry]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0;
        memcpy(out[n].matrix, at + 1, 48);
        for (unsigned c = 0; c < 4; ++c) {
            out[n].matrix[c * 3] *= k * SIGNAL_NEAR; out[n].matrix[c * 3 + 1] *= k * SIGNAL_NEAR;
            out[n].matrix[c * 3 + 2] *= SIGNAL_NEAR;
        }
        /* After GO one copy of the bar flies through the camera (the arcade shows it for 4 frames, clipped at its
         * near plane); nearer than the renderer's near plane (RENDER_NEAR) its far faces would draw over its near
         * ones, so a copy that reaches it is left out, from about 8 ticks before the arcade's flash. */
        if (out[n].matrix[11] - SIGNAL_RADIUS * SIGNAL_NEAR < SIGNAL_MIN_Z) continue;
        ++n;
    }
    return n;
}

static void duo_stop(void);
void race_stop(void) {
    if (watched) race_watch(0);   /* or the attract after it would draw by the watched car's lists */
    duo_stop();
    free(signal_data); free(signal_frames);
    signal_data = NULL; signal_frames = NULL;
    /* The world and clock tables too: left between scenes they broke up the heap (ares, the attract's third course:
     * the cars' faces found no block after the title). */
    nm_props_world_actors(NULL, 0);
    free(world_data); free(clock_data);
    world_data = clock_data = NULL; world_rows = clock_rows = 0;
    if (!started) return;
    nm_contact_unload(&contact);
    nm_road_unload(&road);
    nm_scenery_unload(&scenery);
    for (unsigned i = 0; i < 8; ++i) nm_path_unload(paths + i);
    free(marks.values);
    marks.values = NULL;
    memset(&race, 0, sizeof race);
    started = 0;
    attract = 0;
}

/* The course's collision data (up to 600 KiB) out of memory, once no more ticks are to run: room for the results' art
 * and the scenery behind it. race_stop still ends the race. */
void race_free_contact(void) { nm_contact_unload(&contact); }

/* The time trial (race_set_solo): read by upstream's step (patch 0010). */
uint8_t nm_race_solo;
void race_set_solo(int on) { nm_race_solo = on != 0; }
static unsigned trial_place(void);

void race_set_spectator(int on) { spectator = on != 0; }
unsigned race_watched(void) { return watched; }

/* Superspeed (race_set_superspeed; patch 0011): how far the cars move a tick against the arcade's: 1, 1.5, 2 or 4. */
static const nm_race_pace_t PACE_ARCADE = { 1, 1, 1, 1, 1, 0, 0 };
nm_race_pace_t nm_race_pace = { 1, 1, 1, 1, 1, 0, 0 };
static float superspeed = 1;
static int chaos;
static int coasting;   /* race_set_coasting's mode */
void race_set_superspeed(unsigned level) {
    static const float PACES[] = { 1, 1.5f, 2, 4, 4 };
    superspeed = PACES[level];
    nm_race_pace = PACE_ARCADE;
    chaos = level == 4;
    nm_race_pace.knocks = level > 0;   /* any touch crashes an opponent (the author, 23 December) */
    race_set_coasting(coasting);
}
static void crash_pace(void) {
    nm_race_pace.ease = chaos ? nm_race_pace.player : 1 + 0.3f * (nm_race_pace.player - 1) / (superspeed - 1);
    nm_race_pace.crash_height = superspeed == 4 ? 4.0f : superspeed == 2 ? 2.5f : 1.75f;
    nm_race_pace.crash_turns = superspeed == 4 ? 3 : 2;
}
/* Before a tick: the pace taken up over about a second once the rolling start is over. The pit runs at the arcade's (its
 * stop is a set path), the field on. A crash flies higher and turns two or three times as often, and starts more easily:
 * at 1/1.3 of the arcade's speeds (the author, 24 December: a little easier than the arcade's), in Chaos by the whole pace. */
static void pace_tick(void) {
    if (superspeed == 1) return;
    const float step = (superspeed - 1) / 64.0f;
    const unsigned rolling = race.rolling[0];
    nm_race_pace.player = rolling == 1 || rolling == 4 || rolling == 5 ? 1 : fminf(superspeed, nm_race_pace.player + step);
    if (rolling != 1 && !nm_race_duo.second) nm_race_pace.field = fminf(superspeed, nm_race_pace.field + step);
    crash_pace();
}

/* The rain's tornado (tornado.h). race_set_tornado: 0 never, 1 rarely, 2 and on in every race, a way for each number (the test switch). */
static tornado_t tornado = { .due = -1 };
static int tornado_mode;
void race_set_tornado(int mode) { tornado_mode = mode; }
static float ground_height(float x, float z, float expect, float reach);
/* After a driver's step; the field with the first's. Whoever it touches crashes as in Superspeed's X2: the opponents by the
 * flag a collision sets, the player's car as one starts (15cc8, 15d18). */
static void tornado_tick(void) {
    if (!nm_race_duo.second) {
        for (unsigned i = 0; i < race.count; ++i) {
            const nm_damage_state_t *d = &race.cars[i].car.boundary.damage;
            if (nm_race_pace.tossed >> i & 1 && d->remaining <= 0 && !(d->flags & 1u << 6)) nm_race_pace.tossed &= ~(1ull << i);
        }
        if (((race.phase != 22 || race.rolling[0]) && tornado.due) || !tornado_step(&tornado, &paths[0], &road, (uint16_t)race.cars[0].car.phase[0])) return;
        tornado.at[1] = ground_height(tornado.at[0], tornado.at[2], tornado.at[1], 6.0f);
        for (unsigned i = 1; i < race.count; ++i) {
            nm_damage_state_t *d = &race.cars[i].car.boundary.damage;
            if (i == nm_race_duo.car || d->remaining > 0 || d->inhibit_ticks || !tornado_touches(&tornado, race.cars[i].car.boundary.ground.position)) continue;
            d->flags |= 1u << 6;
            d->override_count = 32;
            nm_race_pace.tossed |= 1ull << i;
        }
    }
    nm_player_t *car = &race.cars[0].car;
    nm_damage_state_t *d = &car->boundary.damage;
    if (race.phase != 22 || race.rolling[0] || d->remaining > 0 || d->inhibit_ticks || !tornado_touches(&tornado, car->boundary.ground.position) ||
        !nm_crash_begin(math, transmission, 0, race.shared.flags, d)) return;
    nm_race_pace.tossed |= 1;
    car->camera_mode = 1; car->camera_transition = 0; race.camera_restart = 1;
    debugf("RACE tornado: a driver thrown at tick %lu\n", (unsigned long)race.ticks);
}
/* How near it is to a driver: 0 out of hearing, 1 at its foot. */
float race_tornado_near(void) {
    if (tornado.due || !started) return 0;
    float d = tornado_distance2(&tornado, race.cars[0].car.boundary.ground.position);
    if (nm_race_duo.car) d = fminf(d, tornado_distance2(&tornado, race.cars[nm_race_duo.car].car.boundary.ground.position));
    const float near = fmaxf(0, 1 - sqrtf(d) / TORNADO_HEARD);
    return tornado.strength * near * near;
}
static int wild(void) { return superspeed != 1 || nm_race_pace.tossed & 1; }   /* the player's crash is no arcade one */

/* The course's packs (drive table once, contact, road, visibility, the eight routes), its camera tables and the
 * road marks: what a race and the attract share. */
int race_load_drive(const char *root) {
    if (math) return 1;
    char path[256];
    if (!nm_course_asset(path, sizeof path, root, 0, NM_COURSE_DRIVE, 0) || !(math = nm_drive_load(path))) {
        debugf("RACE no drive pack\n"); return 0;
    }
#ifdef NM_NATIVE_MATH
    nm_native_math_init(math);
#endif
    return 1;
}

/* The smoke of a car that spins out (car_effects.h, task 9e2c): eight puffs left behind, from the car the arcade's
 * inhibit owner names, the player's or an opponent's. */
static nm_spin_smoke_t spin_smoke;
static int spin_tick(void) {
    const unsigned owner = race.shared.inhibit_owner < race.count ? race.shared.inhibit_owner : 0u;
    return nm_spin_smoke_tick(math, &spin_smoke, race.active_phase, &race.cars[owner].car, &race.cars[0].car, race.view);
}

/* ---- Multiplayer ---- */
static int multiplayer;             /* race_set_multiplayer: the race started next has two drivers */
static unsigned second_transmission;
void race_set_multiplayer(int on, unsigned gearbox) { multiplayer = on; second_transmission = gearbox; }

/* What a driver has besides the car, of the one not seated (race_seat). */
static struct {
    uint8_t scene[sizeof race - offsetof(nm_race_scene_t, shared)];
    nm_intro_scene_t *view;
    nm_controls_t last;
    uint32_t view_held;
    unsigned transmission;
    uint8_t tunnel_windows[2];
    nm_race_sound_beep_t beep;
    nm_race_sound_cooldowns_t cooldowns;
    nm_spin_smoke_t spin_smoke;
    float pace;
} away;
/* What the other driver's tick asks of one, whoever is seated. */
static struct {
    uint8_t pit, racing, done, goal;   /* done: over the line (goal) or out of time, and coasting until the other is too */
    int32_t rpm;
    uint8_t gear, tossed;
    int16_t slip;
    uint32_t cells[16];
    race_result_t result;
} drivers[2];
static unsigned ending;                /* ticks since both were done */

static void exchange(void *a, void *b, unsigned size) {
    uint8_t t[256];
    for (uint8_t *p = a, *q = b; size;) {
        const unsigned n = size < sizeof t ? size : sizeof t;
        memcpy(t, p, n); memcpy(p, q, n); memcpy(q, t, n);
        p += n; q += n; size -= n;
    }
}
#define EXCHANGE(a, b) exchange(&(a), &(b), sizeof(a))

/* Seats a driver (0 the first, 1 the second): theirs becomes car 0 and the scene about it, so that everything written for
 * the arcade's one player serves both. The field, its order and its rolling cars are the race's and stay. */
void race_seat(unsigned seat) {
    const unsigned duo = nm_race_duo.car;
    if (!duo || seat == nm_race_duo.second) return;
    nm_race_duo.second = (uint8_t)seat;
    const nm_race_order_t order = race.order;
    uint8_t rolling[sizeof race.rolling];
    memcpy(rolling, race.rolling, sizeof rolling);
    EXCHANGE(race.cars[0], race.cars[duo]);
    exchange(&race.shared, away.scene, sizeof away.scene);
    race.order = order;
    memcpy(race.rolling + 1, rolling + 1, sizeof rolling - 1);
#define RENUMBER(id) do { if ((id) == 0) (id) = duo; else if ((id) == duo) (id) = 0; } while (0)
    for (unsigned i = 0; i < race.count; ++i) {
        nm_race_car_t *c = &race.cars[i];
        RENUMBER(c->next); RENUMBER(c->previous); RENUMBER(c->remembered);
        RENUMBER(race.order.rank[i]); RENUMBER(race.order.track[i]);
    }
#undef RENUMBER
    EXCHANGE(seen, away.view);
    EXCHANGE(last, away.last);
    EXCHANGE(view_held, away.view_held);
    EXCHANGE(transmission, away.transmission);
    EXCHANGE(tunnel_windows, away.tunnel_windows);
    EXCHANGE(beep, away.beep);
    EXCHANGE(cooldowns, away.cooldowns);
    EXCHANGE(spin_smoke, away.spin_smoke);
    EXCHANGE(nm_race_pace.player, away.pace);
    if ((nm_race_pace.tossed ^ nm_race_pace.tossed >> duo) & 1) nm_race_pace.tossed ^= 1ull | 1ull << duo;
    hud_seat(seat);
}

static void duo_stop(void) {
    race_seat(0);
    nm_race_duo = (nm_race_duo_t){ 0 };
    free(away.view);
    away.view = NULL;
}

/* Head to head: only the two drivers. The interactions between the cars work on a window of 14, so 14 there are: the
 * others, neither stepped nor drawn, stand far from the course and from each other, behind in the order, spread over the
 * course's profiles. */
static void park_field(void) {
    for (unsigned i = 1; i < race.count; ++i) {
        if (i == nm_race_duo.car) continue;
        nm_player_t *c = &race.cars[i].car;
        c->boundary.ground.position[0] = 20000.0f + 200.0f * (float)i;
        c->boundary.ground.position[2] = 20000.0f;
        c->phase[0] = c->phase[1] = (int16_t)(i * (road.profile_count - 1u) / race.count);
        c->rank_key = (int16_t)(-32000 + (int)i);
    }
}

/* The second driver's car, beside the first's: the opponent nearest to it on the grid gives up its place. */
static int duo_start(void) {
    if (!multiplayer) return 1;
    unsigned duo = 1;
    float nearest = 1e30f;
    for (unsigned i = 1; i < race.count; ++i) {
        const float *p = race.cars[0].car.boundary.ground.position, *q = race.cars[i].car.boundary.ground.position;
        const float d = (p[0] - q[0]) * (p[0] - q[0]) + (p[2] - q[2]) * (p[2] - q[2]);
        if (d < nearest) { nearest = d; duo = i; }
    }
    nm_race_car_t *car = &race.cars[duo];
    nm_player_t *c = &car->car;
    const uint16_t next = car->next, previous = car->previous;
    *car = race.cars[0];
    car->next = next; car->previous = previous;
    car->rank = (uint8_t)(race.count - 1 - duo);   /* as the order starts (nm_traffic_order_init) */
    c->boundary.damage.body_model = road.start->body_model[second_transmission];
    race.rolling[duo] = 0;
    float *height = &car->effects.height.reference_height;
    if (race.rolling[0]) {   /* the rolling start's other lane; the pose moves the car on by the profile it is given */
        --c->phase[0];
        if (!nm_car_rolling_entry_pose(road.profiles + (uint16_t)c->phase[0], 1, c, height)) return 0;
    } else {
        c->lateral.current = c->lateral.target = c->lateral.current == 384 ? 1408 : 384;
        c->phase[0] = (int16_t)road.grid[0].profile; c->phase[1] = (int16_t)road.grid[0].previous;   /* as the first's was posed */
        if (!nm_player_grid_pose(math, &contact, &road, paths + car->route, c, height)) return 0;
    }
    memset(&away, 0, sizeof away);
    memset(drivers, 0, sizeof drivers);
    memset(rumble_count, 0, sizeof rumble_count);
    ending = 0;
    if (!(away.view = calloc(1, sizeof *away.view))) return 0;
    memcpy(away.scene, &race.shared, sizeof away.scene);
    away.transmission = second_transmission;
    away.pace = nm_race_pace.player;
    nm_spin_smoke_reset(&away.spin_smoke);
    nm_race_duo.car = (uint8_t)duo;
    if (nm_race_solo) park_field();
    autopilots[1] = autopilots[0];
    drivers[0].racing = drivers[1].racing = 1;
    debugf("RACE multiplayer: the second driver is car %u\n", duo);
    return 1;
}

/* After a driver's tick. One who is over the line, or out of time, coasts as the arcade's finish does until the other is
 * done too. */
static void duo_tick(void) {
    const unsigned me = nm_race_duo.second, it = !me;
    const nm_player_t *car = &race.cars[0].car;
    drivers[me].pit = race.rolling[0] == 4 || race.rolling[0] == 5;
    drivers[me].rpm = car->filtered_rpm;
    drivers[me].gear = (uint8_t)car->gear;
    drivers[me].tossed = superspeed_tossed(car);
    drivers[me].slip = car->force.tire_angle[1];
    memcpy(drivers[me].cells, race.shared.visible_cells, sizeof drivers[me].cells);
    race_result_t *r = &drivers[me].result;
    if (race.phase >= 23 && !drivers[me].done) {
        drivers[me].done = 1;
        drivers[me].racing = 0;
        drivers[me].goal = race.phase == 23;
        *r = (race_result_t){ .phase = 25, .rank = race.cars[0].rank, .course = race.course, .clock = race.shared.clock,
                              .best = (int16_t)car->lap.best_ticks };
        if (drivers[me].goal && drivers[it].goal && r->rank <= drivers[it].result.rank) r->rank = drivers[it].result.rank + 1;
        if (!drivers[me].goal) {   /* out of time, perhaps in the pit */
            race.phase = 23;
            race.shared.pit.crew = race.shared.pit.suspended = 0;
            race.shared.timer_hold = 0;
        }
    }
    if (!drivers[me].done) return;
    if (drivers[me].goal) race.cars[0].rank = (uint8_t)r->rank;   /* its place stands, whoever passes it now */
    else r->rank = race.cars[0].rank;                             /* the others go on passing it */
    if (race.phase == 24 && race.finish.timer < 64) race.finish.timer = 64;
}

/* Beginner's rolling-start camera about the player's car, as the author's recording of the arcade shows it: this ROM set's
 * keys hang the same moves on cars 3, 7, 4 and 2, which race far ahead: the picture went through the rocks and trees. */
static const nm_race_keyed_track_t *start_track_on_player(const nm_race_keyed_track_t from[3]) {
    static nm_race_keyed_track_t tracks[3];
    static nm_intro_key_t keys[8];
    memcpy(tracks, from, sizeof tracks);
    assertf(from[0].count <= 8, "rolling start: %u camera keys", (unsigned)from[0].count);
    memcpy(keys, from[0].keys, from[0].count * sizeof *keys);
    for (unsigned i = 0; i < from[0].count; ++i) keys[i].position_anchor = keys[i].target_anchor = 0;
    tracks[0].keys = keys;
    return tracks;
}

static int course_packs(const char *root, unsigned course) {
    char path[256];
#define ASSET(kind, route) (nm_course_asset(path, sizeof path, root, course, kind, route) ? path : "")
    if (!race_load_drive(root)) return 0;
    started = 1;   /* from here race_stop unloads whatever loaded, a partial load too (the unloads take empty packs) */
    nm_contact_load_idle = render_idle;   /* the music plays on through the load */
    if (!nm_contact_load(&contact, ASSET(NM_COURSE_CONTACT, 0)) || (render_idle(), !nm_road_load(&road, ASSET(NM_COURSE_ROAD, 0))) ||
        !nm_scenery_load(&scenery, ASSET(NM_COURSE_VISIBILITY, 0))) { debugf("RACE course packs\n"); return 0; }
    for (unsigned i = 0; i < 8; ++i) {
        render_idle();
        if (!nm_path_load(paths + i, ASSET(NM_COURSE_ROUTE, i))) { debugf("RACE route %u\n", i); return 0; }
    }
#undef ASSET
    const nm_race_course_start_t *tables = nm_race_course_starts + course;
    if (!tables->tracks) { debugf("RACE no start tables for course %u\n", course); return 0; }
    cameras.tracks = course ? tables->tracks : start_track_on_player(tables->tracks); cameras.tunnel = tables->tunnel;
#ifdef NM_RACE_VIEW_DATA
    cameras.pit_views = tables->pit_views;
#endif
    marks.count = road.profile_count - 1;
    marks.values = calloc(road.profile_count, 1);
    tunnel_windows[0] = tunnel_windows[1] = 0;
    memset(&last, 0, sizeof last);
    command_count = 0;
    ambient[0] = ambient[1] = 0;
    nm_spin_smoke_reset(&spin_smoke);
    return 1;
}

/* 501a94: the race's, finish's and podium's music (nm_music_race: 0 The King of Speed, 1 Sky High, 2 Let's Go Away,
 * 3 Pounding Pavement). */
static volatile uint8_t music;   /* set from an interrupt while a race loads (main.c loading_pad) */
void race_set_music(unsigned choice) { music = choice & 3; }
void race_podium_commands(uint32_t out[2]) { out[0] = nm_music_podium[music]; out[1] = NM_VOICE_YOU_MADE_IT; }

int race_start(const char *root, unsigned course, unsigned gearbox) {
    race_stop();
    if (!course_packs(root, course)) { race_stop(); return 0; }
    const nm_race_course_start_t *tables = nm_race_course_starts + course;
    transmission = gearbox;
    if (transmission && !nm_shifter_check(math->gear_selector)) {
        debugf("RACE the drive pack's shifter table is not the one expected: automatic\n");
        transmission = second_transmission = 0;
    }
    /* Alone: the opponents left on the grid unstepped, undrawn, out of the interactions (patch 0010), and the fewest
     * cars upstream's scene takes (3), so every per-car pass runs over 3 in place of the grid's 20 to 40. */
    if (nm_race_solo && road.grid_count > (multiplayer ? 14 : 3)) road.grid_count = multiplayer ? 14 : 3;   /* park_field */
    render_idle();
    nm_steer_table_build(steer_table, NM_STEER_CURVE, NM_STEER_DEADZONE);
    tornado.due = -1;
    if (tornado_mode) tornado_plan(&tornado, tornado_mode > 1 ? (uint32_t)tornado_mode : (uint32_t)get_ticks(), tornado_mode > 1);
    if (tornado.due >= 0) debugf("RACE tornado: in %ld ticks\n", (long)tornado.due);
    if (!nm_race_scene_start_carried(&race, math, &contact, &road, paths, NM_DIFFICULTY_NORMAL, transmission, &marks,
                                     road.profile_count, tables->pit, NULL)) { debugf("RACE start rejected\n"); race_stop(); return 0; }
#ifdef NM_RACE_VIEW_DATA
    race.view_presets = nm_race_view_presets;
#endif
    render_idle();
    watched = 0;
    autopilot = (autopilot_t){ .line = race.cars[0].route,
                               .pace = AP_PACE_LOW + (AP_PACE_HIGH - AP_PACE_LOW) * (float)(get_ticks() / 64 % 256) / 255.0f };
    if (nm_race_solo && !multiplayer) race.cars[0].rank = 0;   /* no traffic pass ranks the player: first, the HUD's place */
    if (!duo_start()) { debugf("RACE multiplayer start\n"); race_stop(); return 0; }
    for (unsigned seat = nm_race_duo.car != 0; ; --seat) {   /* the first driver seated at the end */
        race_seat(seat);
        if (nm_race_duo.car) race.passing = (nm_traffic_pass_t){ race.cars[0].next, race.cars[0].previous, 0 };
        for (unsigned i = 0; i < race.count; ++i) { presentation.detail_order[i] = (uint8_t)i; presentation.detail_depth[i] = INT16_MAX; }
        const char *why = nm_race_camera_pass(&race, &presentation, math, &scenery, &cameras, view_held);
        if (why) { debugf("RACE initial camera pass: %s\n", why); race_stop(); return 0; }
        render_idle();
        hud_race_start(&race, math, course, transmission);
        if (!seat) break;
    }
    sound(nm_music_race[music]);   /* as the game starts it */
    signal_load(course);
    render_idle();
    world_load(course);
    render_idle();
    clock_load(course);
    render_idle();
    return 1;
}

/* ---- The attract, live: upstream's practice.c (practice_reset_attract, practice_attract_update, the V.R. demo:
 * practice_demo_start, practice_demo_tick) on the course's packs, its cars from the race's catalogue. ---- */
static nm_entity_pool_t pool;   /* the cars a scene leaves the next (frontend_pool.h): the arcade's from power-on */
static int pool_ready;
static nm_demo_t demo;
static uint32_t demo_counter;   /* 5010b0 of the demo's phase-6 iteration */

int race_attract_start(const char *root, unsigned course, unsigned pace) {
    race_stop();
    tornado.due = -1;
    race_set_superspeed(pace);
    if (superspeed != 1) {   /* at the whole pace from the first tick, and any two cars crash */
        nm_race_pace.player = nm_race_pace.field = superspeed;
        crash_pace();
        nm_race_pace.knocks = 2;
    }
    if (course > 2 || !(NM_ATTRACT_COURSES >> course & 1u) || !nm_attract_courses[course].stages) return 0;
    if (!course_packs(root, course)) { race_stop(); return 0; }
    if (!pool_ready) { nm_frontend_pool_reset(&pool); pool_ready = 1; }
    transmission = 0;   /* the attract's car is the automatic one (intro_scene.h curve 0) */
    memset(&presentation, 0, sizeof presentation);
    const nm_podium_course_t *graph = nm_attract_courses + course;
    if (!nm_intro_scene_start_attract(&presentation, graph->stages, graph->count, math, &road, paths) ||
        !nm_attract_carry_into_cinematic(&presentation, &pool, &road)) {
        debugf("RACE attract start rejected\n"); race_stop(); return 0;
    }
    nm_intro_scene_light(&presentation, nm_race_course_starts[course].tunnel);
    if (!nm_intro_scene_detail(&presentation, math, &scenery)) { debugf("RACE attract detail\n"); race_stop(); return 0; }
    presentation.object_clock = 3;   /* 5010b0 at the cinematic's start after power-on: phase_clock = object_clock - 3 = 0 */
    presentation.phase_clock = 0;    /* (intro_scene.h; practice_attract_start) */
    world_load(course);
    clock_load(course);
    attract = 1;
    return 1;
}

/* A top-three finish's victory lap (practice.c's phase 28 up to its cleanup): the course's podium graph on the race's
 * packs, its clocks the race's. The race's own scene stays as it ended. */
int race_victory_start(void) {
    const nm_podium_course_t *graph = nm_podium_courses + road.slot;
    if (!started || attract || road.slot > 2 || !graph->stages ||
        !nm_intro_scene_start_stages(&presentation, graph->stages, graph->count, UINT32_C(1) << 28, graph->overrun, math,
                                     &road, paths)) return 0;
    race_set_superspeed(0);
    tornado.due = -1;
    nm_frontend_podium_start(&presentation, &race);
    presentation.object_clock = race.ticks + NM_PODIUM_CLOCK_OFFSET;
    presentation.phase_clock = race.counter_base + presentation.object_clock + 1u;
    nm_intro_scene_light(&presentation, nm_race_course_starts[race.course].tunnel);
    tunnel_windows[0] = tunnel_windows[1] = 0;
    attract = 1;
    if (!nm_intro_scene_detail(&presentation, math, &scenery)) return 0;
    nm_props_intro_step(&presentation, math, &contact);
    return 1;
}

/* An intro scene's tick (the attract's cinematic, the victory lap), with its props and its windows' tunnel texture. */
/* The cinematic's cameras at a car's wheel skim the road, down to 0.1 over it (Advanced, Expert). The drawn road's points
 * are whole half units (convert_cells.py MAX_SCALE), up to 0.25 off: from under it, nothing of it is drawn. So never lower
 * than this over it (one under the road itself is let through: smoothly less, the deeper). */
#define LOWEST_CAMERA 0.35f
static void raise_camera(void) {
    float *V = presentation.view, eye[3];
    for (int c = 0; c < 3; ++c) eye[c] = -(V[3 * c] * V[9] + V[3 * c + 1] * V[10] + V[3 * c + 2] * V[11]);
    nm_contact_result_t at = { .height = eye[1] };
    if (!nm_contact_query(&contact, math, eye[0], eye[2], &at) || at.mask == 1) return;
    const float over = eye[1] - at.height, up = LOWEST_CAMERA - (over > 0 ? over : -3.0f * over);
    if (up > 0) for (int a = 0; a < 3; ++a) V[9 + a] -= up * V[3 + a];
}

static int cinematic_tick(void) {
    if (!nm_intro_scene_step(&presentation, math, &contact, &road, paths) ||
        !nm_intro_scene_detail(&presentation, math, &scenery)) return 0;
    nm_props_intro_step(&presentation, math, &contact);
    raise_camera();
    if (presentation.window_action) {   /* 6fe0 / 7008 in a tunnel of Advanced, as the race's */
        if (presentation.window_action == NM_REFLECTION_TUNNEL) tunnel_windows[0] = tunnel_windows[1] = 1;
        else { tunnel_windows[0] = 0; if (!presentation.window_others) tunnel_windows[1] = 0; }
        presentation.window_action = 0;
    }
    return 1;
}

int race_victory_tick(void) { return attract == 1 && cinematic_tick(); }

/* The V.R. demo's start (practice_demo_start): the race scene from the cinematic's cars, its view the cinematic's. */
static int demo_start(void) {
    demo_counter = presentation.object_clock + presentation.ticks + 1u;
    nm_frontend_pool_from_intro(&pool, &presentation, &road);
    if (!nm_demo_start(&race, &demo, math, &contact, &road, paths, presentation.count, pool.view, nm_race_view_presets,
                       &marks, road.profile_count, &pool, demo_counter & 3u)) { debugf("RACE demo start rejected\n"); return 0; }
    race.counter_base = demo_counter + 1u;
    const char *why = nm_demo_view_start(&race, &presentation, math, &scenery, &cameras, &pool);
    if (why) { debugf("RACE demo view: %s\n", why); return 0; }
    attract = 2;
    return 1;
}

int race_attract_tick(void) {
    if (attract == 1) {
        if (presentation.ticks >= NM_ATTRACT_TICKS) return demo_start() ? 1 : 0;
        presentation.flags = UINT32_C(1) << nm_attract_phase(presentation.ticks);
        if (!cinematic_tick()) { debugf("RACE attract tick rejected\n"); return 0; }
        return 1;
    }
    if (attract != 2) return 0;
    if (race.ticks >= NM_DEMO_TICKS) {
        nm_frontend_pool_from_race(&pool, &race, &presentation.cells);   /* what the next scene carries */
        return 2;
    }
    const uint32_t frame = demo_counter + 1u + race.ticks;
    if (!nm_demo_step(&race, &demo, math, &nm_intro_speeds, &contact, &road, paths, &marks, road.profile_count, frame & 3u,
                      (uint8_t)(frame & 1u), nm_intro_crash_sequences[0].rows, nm_intro_crash_sequences[0].count,
                      road.slot)) { debugf("RACE demo tick rejected\n"); return 0; }
    const nm_player_t *car = &race.cars[0].car;
    const nm_reflection_input_t reflection = { .frame = race.ticks - 1, .speed_index = (uint32_t)car->speed_index,
        .flags = car->path_flags, .previous_flags = car->previous_path_flags, .heading = reflection_heading(car),
        .course = race.course, .next_mode = race.phase, .active_mode = race.active_phase };
    nm_reflection_update_t update;
    if (!nm_reflection_step(&reflection, &presentation.reflection_phase, &update)) return 0;
    if (update.action == NM_REFLECTION_TUNNEL) tunnel_windows[0] = tunnel_windows[1] = 1;
    if (update.action == NM_REFLECTION_RESTORE) { tunnel_windows[0] = 0; if (!update.others_only) tunnel_windows[1] = 0; }
    if (update.action == NM_REFLECTION_UV) { presentation.reflection_u = update.u_offset; presentation.reflection_v = update.v_offset; }
    (void)nm_props_race_step(&race, math, &contact);   /* no sound in the demo */
    const char *why = nm_race_camera_pass(&race, &presentation, math, &scenery, &cameras, 0);
    if (why) { debugf("RACE demo camera pass: %s\n", why); return 0; }
    race.course = (uint8_t)road.slot;
    if (!spin_tick()) return 0;
    return 1;
}

unsigned race_attract_phase(int *last) {
    if (last) *last = attract == 1 && presentation.ticks == NM_ATTRACT_TICKS;   /* the cinematic's last tick */
    if (attract == 1) return nm_attract_phase(presentation.ticks ? presentation.ticks - 1u : 0u);
    return attract == 2 ? (race.ticks ? NM_DEMO_PHASE : 6u) : 0u;
}

uint32_t race_attract_crashes(void) { return presentation.crash_starts; }
uint32_t race_attract_counter(void) {
    return attract == 1 ? presentation.object_clock + presentation.ticks : demo_counter + race.ticks;
}

#ifdef GAME_PROFILE
uint64_t race_prof[4];
#define RACE_MARK(i) do { const uint64_t n_ = get_ticks(); race_prof[i] += n_ - prof_t; prof_t = n_; } while (0)
#else
#define RACE_MARK(i) do { } while (0)
#endif

/* Superspeed's crashes throw the player's car out of the arcade's crash camera's picture: that camera rises half as
 * high, draws back and tilts after it, by how high the car is (none on the ground: it joins the arcade's smoothly). */
static void crash_camera(void) {
    const nm_player_t *car = &race.cars[0].car;
    if (!wild() || car->camera_mode != 1 || car->camera_transition || !car->boundary.damage.overlay_model) return;
    const float up = nm_force_float(car->boundary.damage.overlay_model) - 0.54f;
    if (!(up > 0)) return;
    float *V = presentation.view, at[3];
    for (int a = 0; a < 3; ++a) V[9 + a] -= 0.5f * up * V[3 + a];
    V[11] += 0.6f * up;
    for (int a = 0; a < 3; ++a)
        at[a] = V[a] * car->boundary.ground.position[0] + V[3 + a] * (car->boundary.ground.position[1] + up) +
                V[6 + a] * car->boundary.ground.position[2] + V[9 + a];
    const float tilt = fminf(1, 0.5f * up) * fmaxf(-0.7f, fminf(0.7f, atan2f(at[1], fmaxf(at[2], 1))));
    const float s = sinf(tilt), c = cosf(tilt);
    for (int j = 0; j < 4; ++j) {
        const float y = V[3 * j + 1], z = V[3 * j + 2];
        V[3 * j + 1] = c * y - s * z; V[3 * j + 2] = s * y + c * z;
    }
    presentation.sky_scroll = (uint16_t)(presentation.sky_scroll - (int)(210.0f * tanf(V[4] < 0 ? -tilt : tilt))) & 4095;
}

static void watch_tick(void);
/* The picture to another car (spectator mode), by their places on the road: by 1 the one ahead, -1 the one behind, round
 * from the first to the last; 0 back to the player's. The far cars then take the arcade's full steps: the picture is no
 * longer near the player's car, about which they are thinned out. */
void race_watch(int by) {
    const unsigned from = watched;
    if (!by || race.phase != 22 || nm_race_solo) watched = 0;
    else {
        const int place = race.cars[watched].rank, to = (place - by + race.count) % race.count;
        unsigned next = (watched + (unsigned)(by + race.count)) % race.count;   /* before the places are known */
        for (unsigned i = 0; i < race.count; ++i) if (race.cars[i].rank == to) next = i;
        watched = next;
    }
    watch.set = 0;
    if (!from != !watched) {
        static int before;
        if (watched) { before = coasting; race_set_coasting(-1); } else race_set_coasting(before);
    }
    watch_tick();   /* its camera now: a picture may come before the next tick */
}

/* The camera behind the watched car, after its tick: where the arcade's follow camera (the default view) stands
 * behind the player's, 4 units back, 1.85 up and 18 degrees down, turned and tilted after the car with a little lag. */
static void watch_tick(void) {
    if (watched && race.phase != 22) race_watch(0);   /* the finish: the player's car's */
    if (!watched) return;
    const nm_player_t *car = &race.cars[watched].car;
    const float *p = car->boundary.ground.position;
    if (!watch.set) { watch.heading = car->boundary.heading; watch.pitch = car->boundary.ground.pitch; }
    watch.heading = (int16_t)(watch.heading + (int16_t)(uint16_t)(car->boundary.heading - watch.heading) / 8);
    watch.pitch = (int16_t)(watch.pitch + (int16_t)(uint16_t)(car->boundary.ground.pitch - watch.pitch) / 8);
    const float unit = (float)M_PI / 32768.0f, h = watch.heading * unit, tilt = watch.pitch * unit;
    const float fx = -sinf(h), fz = cosf(h);
    const float back = 4.0f * cosf(tilt) + 1.85f * sinf(tilt), up = 1.85f * cosf(tilt) - 4.0f * sinf(tilt);
    const float down = 0.3142f - tilt, c = cosf(down), s = sinf(down);
    const float eye[3] = { p[0] - fx * back, p[1] + up, p[2] - fz * back };
    float *V = watch.view;   /* columns: the world's axes in the view's (x right, y up, z ahead), then the origin */
    V[0] = fz; V[3] = 0; V[6] = -fx;
    V[1] = fx * s; V[4] = c; V[7] = fz * s;
    V[2] = fx * c; V[5] = -s; V[8] = fz * c;
    for (int a = 0; a < 3; ++a) V[9 + a] = -(V[a] * eye[0] + V[3 + a] * eye[1] + V[6 + a] * eye[2]);
    watch.scroll = (uint16_t)(13 + (int)(210.0f * tanf(down - 0.3142f))) & 4095;
    watch.set = 1;
}

/* What the watched car's camera sees, for the frame: the cars from near to far, at the arcade's levels for their distance
 * and within its budget of each, and the scenery's cells. */
static void watch_frame(void) {
    const float BEHIND = 1e5f;   /* these after all those ahead */
    float depth[44];
    unsigned n = 0;
    for (unsigned i = 0; i < race.count; ++i) {
        const float *p = race.cars[i].car.boundary.ground.position, *V = watch.view;
        const float z = V[2] * p[0] + V[5] * p[1] + V[8] * p[2] + V[11];
        const float key = z < 0 ? BEHIND - z : z;
        unsigned at = n++;
        for (; at && depth[at - 1] > key; --at) { depth[at] = depth[at - 1]; watch.order[at] = watch.order[at - 1]; }
        depth[at] = key; watch.order[at] = (uint8_t)i;
    }
    uint8_t asked[44], given[44];
    for (unsigned k = 0; k < n; ++k) {   /* behind too, the far levels: the free camera may turn to them */
        const float d = depth[k];
        asked[k] = !watch.order[k] ? 0 : d >= BEHIND ? d < BEHIND + 60.0f : nm_intro_detail_level(0, 0, (int32_t)d);
    }
    memset(watch.level, 0, sizeof watch.level);
    if (nm_intro_detail_assign(asked, n, given)) for (unsigned k = 0; k < n; ++k) watch.level[watch.order[k]] = given[k];
    watch.level[watched] = 4;
    const nm_player_t *car = &race.cars[watched].car;
    float from[2];
    uint16_t cell;
    nm_scenery_cells_t cells;
    if (!nm_follow_scenery_origin(math, car, watch.heading, from, &cell) ||
        !nm_scenery_select(&scenery, math, cell, (uint16_t)car->phase[0], from[0], from[1], watch.heading, &cells) ||
        !nm_scenery_bitmaps(&cells, watch.cells)) memcpy(watch.cells, race.shared.visible_cells, sizeof race.shared.visible_cells);
}

static int driver_tick(const race_input_t *in) {
#ifdef GAME_PROFILE
    uint64_t prof_t = get_ticks();
#endif
    /* The pad as practice.c reads the Dreamcast's: the stick through the
     * steering table into the arcade's ADC decoder, the pedals over their
     * ranges (here digital: full or released). */
    nm_controls_t controls;
    int start = in->start;
    if (spectator) {
        controls = last;
        autopilot_step(&autopilot, &race, paths, &controls);
        start = autopilot.start;
        /* The mode shows whole races: ten seconds more where a crash would have the clock run out. */
        if (race.phase == 22 && race.award.remaining < 192) race.award.remaining += 640;
    } else if (in->scripted) {
        /* A race script (tests/trace_race_native.c --script-header): the decoded controls the arcade's run had. */
        controls = (nm_controls_t){ .steer = in->decoded_steer, .accel = in->accel, .brake = in->brake,
                                    .accel_high_edge = (uint8_t)(in->edges & 1), .brake_high_edge = (uint8_t)(in->edges >> 1 & 1) };
    } else {
        controls = nm_controls_decode(nm_steer_table_adc(steer_table, in->stick),
            (uint8_t)(56 + (unsigned)in->accel * 128 / 255), (uint8_t)(56 + (unsigned)in->brake * 96 / 255),
            last.accel, last.brake);
    }
    last = controls;
    nm_player_tick_input_t input = { .active = { .dynamics = { .motion_scale = 1 } }, .phase = 22 };
    input.active.controls = controls;
    input.award.difficulty = NM_DIFFICULTY_NORMAL;
    input.active.force_recovery = start;
    start_edges += start != 0;
    input.active.dynamics.curve = (uint8_t)transmission;
    /* Manual: one gear up or down per press (upstream's sequential shifter, include/shifter.h). */
    input.active.gear_selector = transmission ? nm_shifter_sequential(race.cars[0].car.gear, in->shift) : 0;
    input.active.variant = (uint8_t)((race.counter_base + race.ticks) & 1u);
    if (nm_race_duo.car) {
        const unsigned it = !nm_race_duo.second;
        for (unsigned i = 0; i < 16; ++i) race.shared.visible_cells[i] |= drivers[it].cells[i];   /* the opponents either sees */
        nm_race_duo.apart = drivers[0].pit || drivers[1].pit;
    }
    const uint32_t clock_before = race.shared.clock;
    const uint8_t crashes_before = race.cars[0].car.boundary.damage.crash_count;
    const uint32_t countdown = race.phase >= 20 && race.phase <= 24 ?
        nm_race_sound_countdown(race.phase, UINT32_C(1) << race.phase, race.start_stage,
            (int)road.profile_count - 1 - race.cars[0].car.phase[0], road.profile_count - 1) : 0;
    pace_tick();
    /* A time trial's goal: its place among the course's times, for the finish's voice, the victory lane and the results. */
    if (nm_race_solo && !multiplayer && race.phase == 23) race.cars[0].rank = (uint8_t)trial_place();
    const uint32_t marks_timer = marks.timer;
    const unsigned tumble = superspeed > 1 ? 2 : 0;   /* the opponents' crash: Superspeed's the attract's long one */
    const int result = race_sim_o3(&race, math, &nm_intro_speeds, &contact, &road, paths, &input,
        (race.counter_base + race.ticks) & 3u, &marks, road.profile_count, nm_intro_crash_sequences[tumble].rows,
        nm_intro_crash_sequences[tumble].count);
    RACE_MARK(0);
    if (nm_race_duo.second && marks.timer < marks_timer) marks.timer = marks_timer;   /* the road's marks age once a tick */
    if (result == 2) return 2;          /* the finish: the podium and results come next (not yet here) */
    if (spectator) autopilot_settle(&autopilot, &race);
    else if (wild()) superspeed_face_forward(&race.cars[0].car, &contact);
    if (result != 1) { debugf("RACE step rejected at tick %lu\n", (unsigned long)race.ticks); return 0; }
    if (tornado.due >= 0) tornado_tick();
    /* The tick's sound commands, in code/practice.c's order. */
    sound(countdown);
    if (race.course && race.active_phase == 20) {
        /* The standing start's signal (arcade c594, not in upstream: HANDOFF.md "Standing-start lamps"), by the
         * signal timer as the arcade's sound logs of Advanced and Expert give it: the bar falling in (9e29, louder
         * as it comes), a beep for 3, 2, 1 and GO with its voice. */
        static const struct { uint16_t timer; uint32_t command; } signal_sounds[] = {
            {319, 0x9e291f}, {304, 0x9e293f}, {288, 0x9e293f}, {272, 0x9e295f}, {256, 0x9e295f}, {240, 0x9e297f},
            {224, 0x9e297f}, {208, 0x9e297f}, {193, 0x9e297f}, {192, 0xae216e}, {128, 0xae216e}, {64, 0xae216e},
            {0, 0xae210c}, {0, 0xae216f}};
        for (unsigned i = 0; i < sizeof signal_sounds / sizeof signal_sounds[0]; ++i)
            if (signal_sounds[i].timer == race.start_timer) sound(signal_sounds[i].command);
    }
    if (race.active_phase == 22 && race.phase == 22 && race.shared.clock != clock_before)
        sound(nm_race_sound_beep(&beep, race.shared.flags, race.award.remaining));
    { uint32_t cues[3]; for (unsigned i = 0, n = nm_race_sound_award(&race.award, race.shared.flags, cues); i < n; ++i) sound(cues[i]); }
    sound(nm_race_sound_spin(race.shared.flags, race.cars[0].car.early_sound_request));
    { uint32_t crash[8]; for (unsigned i = 0, n = nm_race_sound_crash(race.shared.flags, crashes_before, &race.cars[0].car, crash); i < n; ++i) sound(crash[i]); }
    /* The opponents' crashes and spins since the last time. Two drivers hear them by turns, as they meet the field. */
    static int16_t remaining_before[44]; static int8_t inhibit_before[44];
    for (unsigned i = 1; i < race.count && i < 44 && (!nm_race_duo.car || nm_race_duo.second == (race.shared.tick & 1)); ++i) {
        const nm_player_t *other = &race.cars[i].car;
        if (other->boundary.damage.remaining > remaining_before[i])
            sound(nm_race_sound_opponent_cue(&cooldowns.crash, nm_race_sound_opponent_crash, race.shared.flags, other, &race.cars[0].car));
        if (!inhibit_before[i] && other->input_inhibit)
            sound(nm_race_sound_opponent_cue(&cooldowns.spin, nm_race_sound_opponent_spin, race.shared.flags, other, &race.cars[0].car));
        remaining_before[i] = other->boundary.damage.remaining; inhibit_before[i] = other->input_inhibit;
    }
    nm_race_sound_cooldowns_tick(&cooldowns);
    if (race.active_phase == 23) {
        const unsigned me = nm_race_duo.second;
        for (unsigned i = 0; i < race.finish.audio_count && (!nm_race_duo.car || drivers[me].goal); ++i) sound(race.finish.audio_commands[i]);
        if (!nm_race_duo.car || drivers[!me].done) {   /* multiplayer: the race goes on until the other is done */
            if (!nm_race_duo.car || drivers[me].goal) sound(nm_music_finish[music]);
            sound(NM_RACE_SOUND_RPM_OFF); sound(NM_RACE_SOUND_SLIP_OFF);
        }
    }
    /* Alone, no calls about other cars (place, a pack ahead, one to pass); of two, none about a pack. */
    uint32_t quiet = input.award.penalty;
    if (nm_race_solo && race.announcement_cursor < nm_race_announcement_counts[race.course])
        quiet = !multiplayer || nm_race_announcement_rows[nm_race_announcement_offsets[race.course] + race.announcement_cursor].predicate == 4;
    nm_race_intent_output_t events;
    if (!nm_race_scene_events(&race, nm_race_intent_rows, 57, nm_race_intent_alternate[race.course],
            nm_race_intent_special[game_country() & 1u], nm_race_announcement_rows + nm_race_announcement_offsets[race.course],
            nm_race_announcement_counts[race.course], nm_race_announcement_ranks, quiet, &events)) return 0;
    for (unsigned i = 0; i < events.count; ++i) if (race.shared.flags & NM_RACE_SOUND_GATE) sound(events.command[i]);
    if (!nm_race_duo.second) { uint32_t out[2]; for (unsigned i = 0, n = nm_race_sound_ambient(ambient, race.shared.flags, race.ticks - 1u, &race.cars[0].car, out); i < n; ++i) sound(out[i]); }
    nm_player_effect_timers(&race.cars[0].car);
    if (!nm_race_duo.second) sound(nm_race_sound_front_smoke(&front_smoke, race.cars[0].car.force.trigger_count[0]));
    sound(nm_race_sound_skid(race.shared.flags, race.cars[0].car.force.trigger_count[1], race.cars[0].car.force.grip[1]));
    { const int16_t lane = nm_race_sound_wall_lane(&race.cars[0].car); if (lane) race.cars[0].car.boundary.damage.signal = lane; }
    (void)nm_player_contact_clear(&race.cars[0].car);
    const nm_player_t *car = &race.cars[0].car;
    const nm_reflection_input_t reflection = { .frame = race.ticks - 1, .speed_index = (uint32_t)car->speed_index,
        .flags = car->path_flags, .previous_flags = car->previous_path_flags, .heading = reflection_heading(car),
        .course = race.course, .next_mode = race.phase, .active_mode = race.active_phase };
    nm_reflection_update_t update;
    if (!nm_reflection_step(&reflection, &presentation.reflection_phase, &update)) return 0;
    /* 6fe0 / 7008: in a tunnel of Advanced the windows show its tunnel texture (their twin meshes); leaving it,
     * both go back, or only the shared ones (others_only). */
    if (update.action == NM_REFLECTION_TUNNEL) tunnel_windows[0] = tunnel_windows[1] = 1;
    if (update.action == NM_REFLECTION_RESTORE) { tunnel_windows[0] = 0; if (!update.others_only) tunnel_windows[1] = 0; }
    if (update.action == NM_REFLECTION_UV) { presentation.reflection_u = update.u_offset; presentation.reflection_v = update.v_offset; }
    if (wild() && superspeed_tossed(&race.cars[0].car)) {   /* no wrong-way message or voice for a crash's turns */
        race.wrong_way = 0;
        race.cars[0].car.boundary.damage.flags &= ~NM_WRONG_WAY_FLAG;
    } else if (!nm_race_scene_wrong_way(&race, &contact)) return 0;
    if (!spin_tick()) return 0;
    if (!nm_race_duo.car) {
        sound(nm_race_sound_rpm(&race_sound, race.shared.flags, race.cars[0].car.filtered_rpm));
        sound(nm_race_sound_slip(&race_sound, race.shared.flags, race.cars[0].car.force.tire_angle[1]));
    }
    uint32_t cues[NM_PIT_CREW]; unsigned cue_count;
    if (!nm_race_scene_pit_crew(&race, cues, &cue_count)) return 0;
    for (unsigned i = 0; i < cue_count; ++i) if (race.shared.flags & NM_RACE_SOUND_GATE) sound(cues[i]);
    /* the props (rows 75..86: after the pit crew, before the slot machine). Multiplayer: once a tick too, by turns, so that
     * both cars knock cones over; Expert's birds and horses follow the first driver alone. */
    if (!nm_race_duo.car || nm_race_duo.second == (race.course != 1 && (race.ticks & 1))) {
        const uint32_t hit = nm_props_race_step(&race, math, &contact);
        if (race.shared.flags & NM_RACE_SOUND_GATE) sound(hit);
    }
    sound(nm_race_scene_slot(&race, start));
    RACE_MARK(1);
    view_held = in->views;
    nm_race_unseen = in->unseen;
    const char *why = nm_race_camera_pass(&race, &presentation, math, &scenery, &cameras, view_held);
    /* Only the picture's, which keeps what the last tick gave it: no reason to end a race. (Two drivers in a knot can have one rolling
     * back, a speed the scene light's table has no row for: 2 races in 700 of tools/native/fuzz_race.c stopped there.) */
    if (why) debugf("RACE camera pass: %s\n", why);
    crash_camera();
    watch_tick();
#ifdef RACE_DEBUG_START_CAMERA
    if (race.start_stage < 2 && race.shared.tick % 20 == 0) {
        const float *V = presentation.view;
        float e[3];
        for (int a = 0; a < 3; ++a) e[a] = -(V[3 * a] * V[9] + V[3 * a + 1] * V[10] + V[3 * a + 2] * V[11]);
        debugf("STARTCAM %lu eye %.1f %.1f %.1f", (unsigned long)race.shared.tick, e[0], e[1], e[2]);
        static const unsigned ids[5] = { 0, 2, 3, 4, 7 };
        for (unsigned k = 0; k < 5; ++k) {
            const float *q = race.cars[ids[k]].car.boundary.ground.position;
            debugf(" c%u %.1f %.1f %.1f", ids[k], q[0], q[1], q[2]);
        }
        debugf("\n");
    }
#endif
    if (nm_race_duo.car) duo_tick();
    hud_race_tick(&race, view_held, watched);
    nm_race_unseen = 0;
    RACE_MARK(2);
    return 1;
}

/* Multiplayer: the first driver's tick, with the opponents', then the second's (in[1]). */
int race_tick(const race_input_t *in) {
    int result = driver_tick(in);
    if (!nm_race_duo.car || result != 1) return result;
    race_seat(1);
    result = driver_tick(in + 1);
    race_seat(0);
    /* One engine for both: the faster one, of those still racing. */
    const int a = drivers[0].racing, b = drivers[1].racing;
    if (a || b) {
        const int32_t rpm = a && (!b || drivers[0].rpm > drivers[1].rpm) ? drivers[0].rpm : drivers[1].rpm;
        const int16_t slip = a && (!b || abs(drivers[0].slip) > abs(drivers[1].slip)) ? drivers[0].slip : drivers[1].slip;
        sound(nm_race_sound_rpm(&race_sound, NM_RACE_SOUND_GATE, rpm));
        sound(nm_race_sound_slip(&race_sound, NM_RACE_SOUND_GATE, slip));
    }
    if (result == 1 && drivers[0].done && drivers[1].done && ++ending > (drivers[0].goal || drivers[1].goal ? 384 : 128)) return 2;
    return result;
}

/* The catalogue entry of a model address (the race-car export's instances), by a hash table: looking
 * through the list took up to 700 loads a part, for each part of every car near (plan row 132). */
enum { CATALOG_SLOTS = 2048 };
static uint16_t catalog_slots[CATALOG_SLOTS];   /* an entry + 1, at its address's place or the next free ones after it */
static unsigned catalog_slot(uint32_t address) { return (address * 2654435761u) >> 21; }
static unsigned catalog_entry(uint32_t address) {
    for (unsigned at = catalog_slot(address); catalog_slots[at]; at = (at + 1) % CATALOG_SLOTS)
        if (catalog_addresses[catalog_slots[at] - 1] == address) return catalog_slots[at] - 1u;
    return UINT32_MAX;
}
static void catalog_index(void) {
    assertf(catalog_address_count <= CATALOG_SLOTS * 3 / 4, "%u models in the catalogue", catalog_address_count);
    memset(catalog_slots, 0, sizeof catalog_slots);
    for (unsigned i = 0; i < catalog_address_count; ++i) {
        if (catalog_entry(catalog_addresses[i]) != UINT32_MAX) continue;   /* the first of two alike */
        unsigned at = catalog_slot(catalog_addresses[i]);
        while (catalog_slots[at]) at = (at + 1) % CATALOG_SLOTS;
        catalog_slots[at] = (uint16_t)(i + 1);
    }
}
/* The intro tables' model numbers count a shorter list than the catalogue's (the same up to 173): each one's entry. */
enum { INTRO_MODELS = sizeof nm_intro_model_ids / sizeof nm_intro_model_ids[0] };
static uint16_t intro_entries[INTRO_MODELS];

/* The damaged bodies crash_model[transmission][d] (word 235b5c+4v+8d): the automatic ones are in the race-car
 * export, the manual ones made from them (tools/scene/convert_start.py manual_crash_bodies). */
static const uint32_t crash_bodies[2][16] = {
    {0x8e9f30,0x8df664,0x8de853,0x8e1286,0x8dda42,0x8e2ea8,0x8e4aca,0x8e830e,
     0x8dcc31,0x8e3cb9,0x8e2097,0x8e74fd,0x8e0475,0x8e66ec,0x8e58db,0x8e911f},
    {0x8f8040,0x8ed774,0x8ec963,0x8ef396,0x8ebb52,0x8f0fb8,0x8f2bda,0x8f641e,
     0x8ead41,0x8f1dc9,0x8f01a7,0x8f560d,0x8ee585,0x8f47fc,0x8f39eb,0x8f722f}};

#ifndef GAME_LOD_LOW
#define GAME_LOD_LOW 24.0f
#endif
#ifndef GAME_LOD_MID
#define GAME_LOD_MID 30.0f
#endif
#ifndef GAME_LOD_SKIP
#define GAME_LOD_SKIP 2.5f      /* opponents smaller than this (rows) are not drawn: under 2 pixels on the N64 */
#endif
#ifndef GAME_LOD_TINY
#define GAME_LOD_TINY 24.0f     /* opponents smaller than this: the level-1 body alone (no windows, wheels) */
#endif
#ifndef GAME_LOD_NEAR
#define GAME_LOD_NEAR 10.0f     /* the nearest opponents this tall or more keep the arcade's level (about 27 units away) */
#endif

/* The player's car as render/scene/practice.c draws it (nm_practice_render_player_car): its own part list
 * (player_parts.h) for the view's show bits, the body and hood the damage word picks (nm_player_damage_body,
 * nm_player_hood), as the pit's draw sees it: the wheels the crew has off left out (nm_pit_drawn_player). Not yet:
 * the glass's own RAM model (the opponents' is drawn). other: multiplayer's other driver's car, seen from outside. */
static unsigned player_parts(const float view[12], float focus, unsigned other, const uint16_t *catalog,
                             unsigned catalog_count, render_object_t *out, unsigned n, unsigned room) {
    static nm_player_t drawn_car;
    unsigned wheels_off = 0;
    /* The attract's cinematic: its car 0 (the Hornet) with the keyed cameras' show bits, no pit (practice.c). */
    const nm_player_t *car = attract == 1 ? &presentation.cars[0] : other ? &race.cars[other].car
                           : nm_pit_drawn_player(&race.shared.pit, &race.cars[0].car, &drawn_car, &wheels_off);
    const unsigned gearbox = other ? away.transmission : transmission;
    const nm_spin_smoke_t *smoke = other ? &away.spin_smoke : &spin_smoke;
    const unsigned show = attract == 1 || watched || other ? nm_player_show(1u, 0u)
                                       : nm_player_show((uint32_t)race.camera_frame.mode, race.camera_frame.eye);
    unsigned mask = nm_player_part_mask(show);
    for (unsigned wheel = 0; wheel < 4; ++wheel)
        if (wheels_off & (1u << nm_pit_wheel_bits[wheel])) mask &= ~(1u << (NM_PLAYER_PART_WHEEL + wheel));
    float matrices[NM_PLAYER_PARTS][12];
    if (!nm_player_parts_shown(math, car, view, player_wheel_offsets, show, matrices)) return n;
    if (other) {   /* as the opponents (car_parts): left out where it cannot show, its body alone far away */
        const float z = matrices[NM_PLAYER_PART_BODY][11], rows = z > 0.1f ? 1.28f * focus / z : 1e9f;
        if (z < -3.0f || rows < GAME_LOD_SKIP) return n;
        if (rows < GAME_LOD_NEAR) mask &= 1u << NM_PLAYER_PART_BODY;
    }
    for (unsigned part = 0; part < NM_PLAYER_PARTS; ++part) {
        if (!(mask & (1u << part))) continue;
        uint32_t model = nm_player_part_model(part, gearbox);
        if (part == NM_PLAYER_PART_BODY) {
            const uint32_t damage = car->boundary.damage.damage;
            const int body = nm_player_damage_body(damage);
            if (show & NM_PLAYER_SHOW_HOOD)
                model = (gearbox ? nm_player_manual_hood_models : nm_player_hood_models)[nm_player_hood(damage)];
            else if (body >= 0) model = crash_bodies[gearbox != 0][body];
        }
        unsigned entry = catalog_entry(model);
        if (part == NM_PLAYER_PART_GLASS) entry = nm_intro_window_models[0];
        if (part == NM_PLAYER_PART_SHADOW) entry = intro_entries[nm_intro_shadow_model];   /* its own is not in the export */
        if (entry < catalog_count && catalog[entry] != 0xffff && n < room) {
            out[n].mesh = tunnel_mesh(catalog[entry], part == NM_PLAYER_PART_GLASS && tunnel_windows[1]);
            /* the glass reflects the sky (2), or the tunnel (1) */
            out[n].light = 0; out[n].scroll = part == NM_PLAYER_PART_GLASS ? (tunnel_windows[1] ? 1 : 2) : 0;
            out[n].anim = 0;
            memcpy(out[n].matrix, matrices[part], 48);
            ++n;
        }
    }
    /* Its contact effects (nm_car_effects: the standing start's wheelspin smoke, off-road dust, sparks), in
     * the body's frame; the smoke's checker faces are glass (drawn last, translucent). */
    nm_car_effect_t fx[NM_CAR_EFFECTS_MAX];
    const unsigned effects = attract == 1 ? 0 : nm_car_effects(car, other ? 2 : race.camera_frame.view, fx);   /* race only */
    float frame[12], M[12];
    if (effects && nm_car_effect_frame(math, car, show & NM_PLAYER_SHOW_WHEELS, matrices[NM_PLAYER_PART_BODY], frame))
        for (unsigned i = 0; i < effects && n < room; ++i) {
            const unsigned entry = catalog_entry(nm_fx_model(fx[i].kind, fx[i].index));
            if (entry >= catalog_count || catalog[entry] == 0xffff || !nm_car_effect_matrix(math, frame, &fx[i], M))
                continue;
            out[n].mesh = catalog[entry]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0;
            memcpy(out[n].matrix, M, 48);
            ++n;
        }
    for (unsigned i = 0; attract != 1 && nm_spin_smoke_phase(race.active_phase) && i < NM_SPIN_SMOKE_PARTICLES && n < room; ++i) {
        if (!(smoke->drawn >> i & 1)) continue;
        const unsigned entry = catalog_entry(nm_fx_model(NM_FX_SPIN, smoke->life[i]));
        if (entry >= catalog_count || catalog[entry] == 0xffff || !nm_spin_smoke_matrix(math, view, smoke, i, out[n].matrix))
            continue;
        out[n].mesh = catalog[entry]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0;
        ++n;
    }
    return n;
}

/* What render/scene/practice.c draws of the cars (nm_practice_render_parts, the
 * race's case): in the detail pass's order, each car at its level of detail:
 * body (and a crash attachment), window and wheels; a shadow under the player's
 * only (the author, 23 December). `catalog` maps
 * upstream's model numbers (the race-car export's instances) to actor meshes. */
static unsigned near_cars = 6;  /* how many of them (race_set_near_cars): the start's grid stays cheap */
void race_set_near_cars(unsigned count) { near_cars = count; }
static unsigned car_parts(const float view[12], float focus, const uint16_t *catalog, unsigned catalog_count,
                          render_object_t *out, unsigned room) {
    unsigned n = 0, near = 0, shown = 0;
#define EMIT(model, mtx) do { \
        const unsigned m_ = intro_entries[model]; \
        if (n < room && m_ < catalog_count && catalog[m_] != 0xffff) { \
            out[n].mesh = catalog[m_]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0; memcpy(out[n].matrix, (mtx), 48); ++n; } } while (0)
    const unsigned count = attract == 1 ? presentation.count : race.count;
    for (unsigned ordinal = 0; ordinal < count; ++ordinal) {
        const unsigned i = watched ? watch.order[ordinal] : presentation.detail_order[ordinal];
        if (i && nm_race_solo && !attract && i != nm_race_duo.car) continue;
        const unsigned level = watched ? watch.level[i] : presentation.detail_level[i];
        /* The attract's special actors (spawn kind 2): their own model by the tick's phase, whatever the body's
         * detail (render/scene/practice.c nm_practice_render_parts). */
        if (attract == 1 && presentation.stages[presentation.stage].spawn[i].kind == 2) {
            float part[12], P[12];
            if (nm_intro_special_pose(math, &presentation.cars[i], part) && nm_pose_compose(view, part, P))
                EMIT(nm_intro_special_phase_models[(presentation.ticks ? presentation.ticks - 1 : 0) & 7], P);
            if (i == 0) continue;
        }
        if (i == 0 || i == nm_race_duo.car) { n = player_parts(view, focus, i, catalog, catalog_count, out, n, room); continue; }
        if (!level || i >= sizeof nm_intro_body_models / sizeof nm_intro_body_models[0]) continue;
        const nm_player_t *car = attract == 1 ? &presentation.cars[i] : &race.cars[i].car;
        float body[12], M[12];
        if (!(i == 0 ? nm_player_part_pose(math, car, 0, body) : nm_intro_body_pose(math, car, body)) ||
            !nm_pose_compose(view, body, M)) continue;
        /* The level drawn: the arcade's, lowered by the body's height on screen (rows at the arcade's 384,
         * the body meshes being 1.28 tall at every level). Upstream draws an opponent under 12 rows with the
         * level-1 body (practice_drawn_level). Here an opponent 30 rows tall or more (GAME_LOD_MID, about 19 N64
         * pixels) keeps the arcade's level, the intro's models (the author's request); under that it is at most
         * level 2, level 1 under GAME_LOD_LOW, its level-1 body alone under GAME_LOD_TINY (a few pixels: the
         * low-poly stand-in) and left out under GAME_LOD_SKIP (under 2 pixels, so the pop is barely seen).
         * The nearest few (near_cars; the list runs from near to far) escape all that down to GAME_LOD_NEAR: they
         * keep the arcade's level, with its wheels and windows (plan row 79). */
        unsigned drawn = level;
        float rows = M[11] > 0.1f ? 1.28f * focus / M[11] : 1e9f;
        if (potato && i) {   /* less detail, as if half as tall; the list runs from near to far */
            rows *= 0.5f;
            if (M[11] < -3.0f) continue;
            if (++shown > RACE_POTATO_CARS) continue;
        }
        if (i && rows < GAME_LOD_SKIP) continue;
        const int keep = i && (i == watched || (!potato && rows >= GAME_LOD_NEAR && near < near_cars));   /* the watched: whole */
        near += keep;
        if (i && !keep && rows < GAME_LOD_TINY) { EMIT(nm_intro_body_models[i][5], M); continue; }
        if (i && !keep && level >= 2) {
            if (rows < GAME_LOD_LOW) drawn = 1;
            else if (potato) drawn = 1;
            else if (rows < GAME_LOD_MID && drawn > 2) drawn = 2;
        }
        EMIT(nm_intro_body_models[i][6 - drawn], M);
        if (drawn <= 2 && car->boundary.damage.overlay_model) EMIT(nm_intro_crash_models[drawn - 1], M);
        const int phase = nm_intro_wheel_phase(drawn, (uint16_t)car->wheel_phase[0]);
        if (phase >= 0) {
            EMIT(nm_intro_window_models[4 - drawn], M);
            if (n && out[n - 1].mesh == catalog[nm_intro_window_models[4 - drawn]]) {
                out[n - 1].scroll = tunnel_windows[0] ? 1 : 2;   /* the reflection: the tunnel's, or the sky's */
                out[n - 1].mesh = tunnel_mesh(out[n - 1].mesh, tunnel_windows[0]);
            }
            EMIT(nm_intro_wheel_phase_models[phase], M);
        }
    }
#undef EMIT
    return n;
}

/* The pit crew's figures and held items on the ticks its rows draw (render/scene/practice.c: pit_crew.h's draws,
 * view space, after the cars), each model from the catalogue; a manual twin missing there draws as the automatic
 * crew's part, as upstream binds it (practice_crew_binding). */
static nm_pit_crew_draw_t crew_draws[NM_PIT_CREW_DRAWS_MAX];
static unsigned crew_parts(const uint16_t *catalog, unsigned catalog_count, render_object_t *out, unsigned n,
                           unsigned room) {
    unsigned count = 0;
    if (potato || !race.shared.pit_data || !race.shared.pit.crew_drawn ||
        !nm_pit_crew_draws(math, race.shared.pit_data, &race.shared.pit, presentation.view, presentation.heading,
                           crew_draws, &count)) return n;
    const nm_pit_crew_art_t *art = race.shared.pit_data->art;
    for (unsigned i = 0; i < count && n < room; ++i) {
        unsigned entry = catalog_entry(crew_draws[i].model);
        for (unsigned set = 0; entry == UINT32_MAX && art && set < art->set_count && set < NM_PIT_CREW_SETS; ++set)
            for (unsigned k = 0; k < NM_PIT_CREW_PARTS; ++k)
                if (art->sets[set].models[1][k] == crew_draws[i].model) { entry = catalog_entry(art->sets[set].models[0][k]); break; }
        if (entry >= catalog_count || catalog[entry] == 0xffff) continue;
        out[n].mesh = catalog[entry]; out[n].light = 0; out[n].scroll = 0; out[n].anim = 0;
        memcpy(out[n].matrix, crew_draws[i].matrix, 48);
        ++n;
    }
    return n;
}

/* Night: each car's headlights on the road ahead, bent to its height, the cars nearer than GAME_POOL_DEPTH only (a pool
 * farther is a few pixels the RDP still blends). */
#ifndef GAME_POOL_DEPTH
#define GAME_POOL_DEPTH 120.0f
#endif
enum { RACE_POOLS = 40 };
static render_pool_t pools[RACE_POOLS];
static int lights_on;
void race_set_lights(int on) { lights_on = on; }

#ifdef NM_OPPONENT_TIERS_EXTERN
/* The opponents' coasting tiers (patches 0006, 0018; plan rows 46, 137): far as the Makefile sets it; near off until set. */
nm_opponent_tier_t nm_opponent_tiers[2] = { { NM_FAR_OPPONENT_PROFILES, NM_FAR_OPPONENT_BEHIND, NM_FAR_OPPONENT_PERIOD },
                                            { 0, 0, 1 } };
void race_set_coasting(int mode) {
    coasting = mode;
    /* Superspeed: as far between full steps as at the arcade's pace, or the cars miss the bends. */
    nm_opponent_tiers[0].period = mode < 0 || NM_FAR_OPPONENT_PERIOD < superspeed ? 1 : (int)(NM_FAR_OPPONENT_PERIOD / superspeed);
    nm_opponent_tiers[1] = mode > 0 && superspeed == 1 ? (nm_opponent_tier_t){ RACE_NEAR_AHEAD, RACE_NEAR_BEHIND, 2 }
                                    : (nm_opponent_tier_t){ 0, 0, 1 };
}
#else
void race_set_coasting(int mode) { (void)mode; }
#endif

#ifdef NM_NATIVE_MATH
/* The FPU instead of the arcade's TGP tables (patch 0008, plan row 53): on unless set. */
int nm_native_math = 1;
float nm_sine_nodes[1025];
void race_set_native_math(int on) { nm_native_math = on; }
#else
void race_set_native_math(int on) { (void)on; }
#endif

/* Beginner's floodlights (plan row 49): the two towers' lamp panels (the scene's batches of materials 18 and 83, found
 * by leaving them out of a frame), world centres and the way they face (their faces' normals, level). At night each
 * panel glows, seen from in front, and lights two wide pools on the ground ahead of its tower. */
static const struct { float centre[3], facing[2]; } floodlights[4] = {
    { { 29.75f, 27.0f, -214.5f }, { 0.43f, 0.90f } }, { { 19.75f, 27.0f, -210.0f }, { 0.43f, 0.90f } },
    { { 280.75f, 27.0f, -142.75f }, { -0.82f, 0.57f } }, { { 274.5f, 27.0f, -151.75f }, { -0.83f, 0.55f } },
};
#define FLOOD_GLOW 9.0f      /* a glow's radius: the panel (8.5 by 12) and a halo */
#define FLOOD_POOL 4.0f      /* a ground pool's scale: the lamp disc's radius 7 to 28 */

/* M = view after (scale, at world point w); 0 when it is behind the camera or beyond `depth`. */
static int world_pool(const float view[12], const float w[3], float scale, float depth, render_pool_t *out) {
    const float part[12] = { scale, 0, 0, 0, scale, 0, 0, 0, scale, w[0], w[1], w[2] };
    return nm_pose_compose(view, part, out->matrix) && out->matrix[11] > 0.0f && out->matrix[11] < depth;
}

static unsigned flood_pools(const float view[12], unsigned n) {
    if (race.course != 0) return n;
    float eye[3];
    for (int a = 0; a < 3; ++a) eye[a] = -(view[3 * a] * view[9] + view[3 * a + 1] * view[10] + view[3 * a + 2] * view[11]);
    for (unsigned i = 0; i < 4 && n + 3 <= RACE_POOLS; ++i) {
        const float *c = floodlights[i].centre, *d = floodlights[i].facing;
        /* the glow: from in front only, a billboard (the view's own axes) */
        if ((eye[0] - c[0]) * d[0] + (eye[2] - c[2]) * d[1] > 0.0f && world_pool(view, c, 1.0f, 900.0f, &pools[n])) {
            float *M = pools[n].matrix;
            M[0] = M[4] = M[8] = FLOOD_GLOW; M[1] = M[2] = M[3] = M[5] = M[6] = M[7] = 0.0f;
            pools[n++].kind = RENDER_POOL_GLOW;
        }
        if (i & 1) continue;   /* the ground: one pair of pools a tower */
        for (int k = 1; k <= 2; ++k) {
            const float g[3] = { c[0] + d[0] * 32.0f * (float)k, 0.0f, c[2] + d[1] * 32.0f * (float)k };
            if (world_pool(view, g, FLOOD_POOL, 900.0f, &pools[n])) pools[n++].kind = RENDER_POOL_LAMP;
        }
    }
    return n;
}

/* The ground's height at x, z: the contact pack's nearest to `expect`, or `expect` where it has none within `reach`. */
static float ground_height(float x, float z, float expect, float reach) {
    nm_contact_result_t at = { .height = expect };
    if (!nm_contact_query(&contact, math, x, z, &at) || at.mask == 1 || fabsf(at.height - expect) > reach) return expect;
    return at.height;
}

/* A car's headlight pool on its road: `frame`, level, from the car's ground frame `part` (its own pitch is the car's, its
 * suspension's too: over 20 units it dug the light into a slope or lifted it into the sky). 0: the car stands on end. */
static int headlight_frame(const float part[12], float frame[12]) {
    const float l = sqrtf(part[6] * part[6] + part[8] * part[8]);
    if (l < 0.3f) return 0;
    const float dx = part[6] / l, dz = part[8] / l;
    const float level[12] = { dz, 0, -dx, 0, 1, 0, dx, 0, dz, part[9], part[10], part[11] };
    memcpy(frame, level, sizeof level);
    return 1;
}

/* The pool's heights over the car from the road at the bend, left and right, and at the end. */
static void headlight_road(const float frame[12], render_pool_t *pool) {
    const float *p = frame + 9, dx = frame[6], dz = frame[8], side = 2.5f, on = RENDER_POOL_END / RENDER_POOL_BEND;
    const float x = p[0] + dx * RENDER_POOL_BEND, z = p[2] + dz * RENDER_POOL_BEND;
    /* the frame's +x is (dz, 0, -dx) */
    const float a = ground_height(x - dz * side, z + dx * side, p[1], 3.0f);
    const float b = ground_height(x + dz * side, z - dx * side, p[1], 3.0f);
    pool->bank = (b - a) / (2 * side);
    pool->bend = (a + b) * 0.5f - p[1];
    pool->end = ground_height(p[0] + dx * RENDER_POOL_END, p[2] + dz * RENDER_POOL_END, p[1] + pool->bend * on, 5.0f) - p[1];
}

/* Whether a headlight pool (view space, 20 units along its +z) can show: a ball of 12 about its middle against the view's
 * sides (the screen's half width, 248 of the arcade's pixels, at `focus`). */
static int pool_in_view(const float M[12], float focus) {
    const float side = 248.0f / focus, x = M[9] + 10.0f * M[6], z = M[11] + 10.0f * M[8];
    return z > -12.0f && fabsf(x) < z * side + 12.0f * sqrtf(1.0f + side * side);
}

static unsigned light_pools(const float view[12], float focus) {
    enum { ROADS = sizeof race.cars / sizeof *race.cars };
    static struct { float at[3], bank, bend, end; } roads[ROADS];   /* each car's road, as last looked up */
    static unsigned turn;
    ++turn;
    unsigned n = flood_pools(view, 0);
    const unsigned count = attract == 1 ? presentation.count : race.count;
    for (unsigned i = 0; i < count && n < RACE_POOLS; ++i) {
        if (i && ((nm_race_solo && !attract && i != nm_race_duo.car) || (i != nm_race_duo.car && !(watched ? watch.level : presentation.detail_level)[i]))) continue;
        const nm_player_t *car = attract == 1 ? &presentation.cars[i] : &race.cars[i].car;
        float part[12];
        if (!nm_intro_shadow_pose(math, car, part)) continue;   /* the player's too: its part 1 is not its shadow */
        const float depth = view[2] * part[9] + view[5] * part[10] + view[8] * part[11] + view[11];
        float frame[12];
        if (depth < -20.0f || depth > GAME_POOL_DEPTH || !headlight_frame(part, frame) ||
            !nm_pose_compose(view, frame, pools[n].matrix) || !pool_in_view(pools[n].matrix, focus)) continue;
        float body[12];
        if (!(i == 0 || i == nm_race_duo.car ? nm_player_part_pose(math, car, 0, body) : nm_intro_body_pose(math, car, body)) ||
            !nm_pose_compose(view, body, pools[n].car)) continue;
        /* The road's three heights: every time for the near cars, every third time for the far. */
        const float *p = frame + 9;
        const int same = i < ROADS && fabsf(p[0] - roads[i].at[0]) + fabsf(p[2] - roads[i].at[2]) < 15.0f;
        if (depth > 30.0f && same && (turn + i) % 3) {
            pools[n].bank = roads[i].bank; pools[n].bend = roads[i].bend; pools[n].end = roads[i].end;
        } else {
            headlight_road(frame, &pools[n]);
            if (i < ROADS) {
                memcpy(roads[i].at, p, sizeof roads[i].at);
                roads[i].bank = pools[n].bank; roads[i].bend = pools[n].bend; roads[i].end = pools[n].end;
            }
        }
        pools[n++].kind = RENDER_POOL_HEADLIGHTS;
    }
    return n;
}

void race_frame_lights(render_frame_t *f) {
    f->pools = pools;
    f->pool_count = !lights_on ? 0 : light_pools(f->view, nm_race_duo.car ? f->focus * RENDER_SPLIT_X : f->focus);
}

/* Rain: the road under the player's car, for the drops' splashes, and the spray behind each fast car near the camera. A
 * car's speed is what it moved since the last frame. */
static void frame_rain(render_frame_t *f) {
    enum { CARS = sizeof race.cars / sizeof *race.cars, SPRAYS = 8 };
    static struct { uint64_t at; struct { float x, z, speed; } car[CARS]; } seats[2];
    static render_spray_t sprays[2][SPRAYS];
    static struct { unsigned count; float ground[6]; } was_[2];
    if (!render_raining()) return;
    const unsigned seat = nm_race_duo.second ? 1 : 0;
    if (render_fall() == RENDER_FALL_HELD) {   /* the pause: as they were */
        f->sprays = sprays[seat]; f->spray_count = was_[seat].count;
        memcpy(f->ground, was_[seat].ground, sizeof was_[seat].ground);
        return;
    }
    const uint64_t now = get_ticks();
    const float dt = TIMER_MICROS_LL(now - seats[seat].at) * 1e-6f, *view = f->view;
    seats[seat].at = now;
    unsigned n = 0;
    const unsigned count = attract == 1 ? presentation.count : race.count;
    for (unsigned i = 0; i < count && i < CARS && n < SPRAYS; ++i) {
        if (i && ((nm_race_solo && !attract && i != nm_race_duo.car) || (i != nm_race_duo.car && !(watched ? watch.level : presentation.detail_level)[i]))) continue;
        const nm_player_t *car = attract == 1 ? &presentation.cars[i] : &race.cars[i].car;
        float part[12];
        if (!nm_intro_shadow_pose(math, car, part)) continue;
        if (i == watched) { memcpy(f->ground, part + 9, 3 * sizeof(float)); memcpy(f->ground + 3, part + 3, 3 * sizeof(float)); }
        typeof(seats[0].car[0]) *was = &seats[seat].car[i];
        const float dx = part[9] - was->x, dz = part[11] - was->z, moved = sqrtf(dx * dx + dz * dz);
        was->x = part[9]; was->z = part[11];
        if (dt < 0.5f && dt > 0.001f && moved < 400.0f * dt) was->speed += (moved / dt - was->speed) * 0.2f;
        const float strength = fminf(1.0f, (was->speed - 22.0f) * (1.0f / 45.0f)), l = sqrtf(part[6] * part[6] + part[8] * part[8]);
        const float depth = view[2] * part[9] + view[5] * part[10] + view[8] * part[11] + view[11];
        if (strength <= 0.05f || l < 0.5f || part[4] < 0.5f || depth < -2.0f || depth > 90.0f) continue;
        sprays[seat][n++] = (render_spray_t){ { part[9], part[10], part[11] }, { part[6] / l, 0, part[8] / l }, i == watched ? strength * 0.6f : strength };
    }
    f->sprays = sprays[seat]; f->spray_count = was_[seat].count = n;
    memcpy(was_[seat].ground, f->ground, sizeof was_[seat].ground);
}

/* The scenery cells of the view about a second on (NULL: not known), for the renderer to read before they are drawn: the
 * follow camera's own choice (nm_scenery_select) for the car moved and turned as the course's first driving line is over
 * its next AHEAD_ROWS rows (one a road profile, about 8 units; a car covers some 80 a second at speed). */
static const uint32_t *cells_ahead(void) {
    enum { AHEAD_ROWS = 12 };
    static uint32_t both[2][16];
    uint32_t *const bitmaps = both[nm_race_duo.second];
    const nm_path_pack_t *line = &paths[0];
    const nm_player_t *car = &race.cars[0].car;
    const unsigned at = (uint16_t)car->phase[0];
    if (!line->rows || at >= line->count) return NULL;
    const unsigned to = (at + (unsigned)(AHEAD_ROWS * nm_race_pace.player)) % line->count;
    const nm_path_row_t *a = &line->rows[at], *b = &line->rows[to];   /* the rows go on past the last: [1] is there */
    const float turn = atan2f(b[0].xyz[0] - b[1].xyz[0], b[1].xyz[2] - b[0].xyz[2]) -
                       atan2f(a[0].xyz[0] - a[1].xyz[0], a[1].xyz[2] - a[0].xyz[2]);
    const int16_t heading = (int16_t)(presentation.heading + (int)(turn * (32768.0f / (float)M_PI)));
    float from[2];
    uint16_t cell;
    nm_scenery_cells_t cells;
    if (!nm_follow_scenery_origin(math, car, heading, from, &cell)) return NULL;
    from[0] += b->xyz[0] - a->xyz[0]; from[1] += b->xyz[2] - a->xyz[2];
    if (!nm_contact_scenery_cell(from[0], from[1], &cell) ||
        !nm_scenery_select(&scenery, math, cell, to, from[0], from[1], heading, &cells) ||
        !nm_scenery_bitmaps(&cells, bitmaps)) return NULL;
    return bitmaps;
}

static void frame_list(render_frame_t *f, const uint16_t *catalog, unsigned catalog_count, render_object_t *objects,
                       unsigned room) {
    memcpy(f->view, presentation.view, sizeof f->view);
    const nm_race_view_frame_t *frame = &race.camera_frame;
    const int keyed = attract == 1 || race.cars[0].car.camera_mode == 1;   /* the attract's camera is keyed */
    /* practice.c nm_practice_render_projection: a keyed camera's focus eases an eighth of the way to the reset
     * camera's (difference, times 2^-3, sum: single precision, in that order). */
    const float key = presentation.camera.focus, reset = nm_force_float(math->camera_reset_words[5]);
    f->focus = keyed ? key + (reset - key) * 0.125f : frame->valid ? frame->focus : 210.0f;
    if (!(f->focus > 0)) f->focus = 210.0f;
    int32_t offset = 0;
    f->centre_y = attract != 1 && frame->valid && nm_drive_round_i32(frame->centre, &offset) && offset >= -200 &&
                  offset <= 200 ? 320.0f + offset : 270.0f;
    if (attract == 1) {   /* the cinematic's cells (501520), as its detail pass chose them */
        if (!nm_scenery_bitmaps(&presentation.cells, attract_cells)) memset(attract_cells, 0, sizeof attract_cells);
        f->cells = attract_cells;
    } else if (nm_race_duo.car) {   /* its own copy: the other driver is seated by the time it is drawn */
        memcpy(drivers[nm_race_duo.second].cells, race.shared.visible_cells, sizeof drivers[0].cells);
        f->cells = drivers[nm_race_duo.second].cells;
    } else f->cells = watched ? watch.cells : race.shared.visible_cells;
    f->ahead_cells = attract ? NULL : cells_ahead();
    f->all_depth = attract || (race.cars[0].car.camera_mode == 1 && race.shared.pit.camera && !nm_race_duo.car);   /* two drivers' halves share the cells */
    f->sky_heading5 = (uint16_t)presentation.heading >> 5;
    f->sky_scroll = presentation.sky_scroll & 1023;
    f->light = attract == 1 ? presentation.scene_light.light : race.scene_light.light;
    /* The speed's phase (reflection.h u_offset) moves the export's first texture coordinate, the heading's offset
     * (v_offset) the second: driving straight, the windows' reflection runs down (the author, 18 December; the other
     * way round it ran sideways). */
    f->glazing = road.slot == 0 ? glazing() : 0;
    f->reflection_s = presentation.reflection_u; f->reflection_t = presentation.reflection_v;
    f->objects = objects;
    f->object_count = car_parts(presentation.view, nm_race_duo.car ? f->focus * RENDER_SPLIT_Y : f->focus, catalog, catalog_count, objects, room);
    if (attract) {   /* the course's chosen objects and the moving scenery; no signal or crew */
        f->object_count = world_parts(f->cells, catalog, catalog_count, objects, f->object_count, room);
        f->object_count = clock_parts(catalog, catalog_count, objects, f->object_count, room);
        race_frame_lights(f);   /* none in the attract (race_set_lights 0): the victory lap's at night */
        if (render_weather == RENDER_RAIN) frame_rain(f);
        return;
    }
    f->object_count = signal_parts(f->focus, catalog, catalog_count, objects, f->object_count, room);
    f->object_count = world_parts(f->cells, catalog, catalog_count, objects, f->object_count, room);
    f->object_count = crew_parts(catalog, catalog_count, objects, f->object_count, room);
    f->object_count = clock_parts(catalog, catalog_count, objects, f->object_count, room);
    race_frame_lights(f);
    if (render_weather == RENDER_RAIN) frame_rain(f);
    if (!tornado.due && tornado.strength > 0) {
        static render_tornado_t funnel;
        memcpy(funnel.at, tornado.at, sizeof funnel.at);
        funnel.strength = tornado.strength; funnel.age = tornado.age;
        f->tornado = &funnel;
    }
}

/* Watching another car, the whole frame is made about its camera, which stands in for the race's while it is: the race
 * never sees it. */
void race_frame(render_frame_t *f, const uint16_t *catalog, unsigned catalog_count, render_object_t *objects,
                unsigned room) {
    if (!watched || !watch.set) { frame_list(f, catalog, catalog_count, objects, room); return; }
    float view[12];
    const int16_t heading = presentation.heading;
    const uint16_t scroll = presentation.sky_scroll;
    const nm_race_view_frame_t frame = race.camera_frame;
    const int8_t mode = race.cars[0].car.camera_mode;
    memcpy(view, presentation.view, sizeof view);
    memcpy(presentation.view, watch.view, sizeof view);
    presentation.heading = watch.heading; presentation.sky_scroll = watch.scroll;
    race.camera_frame.mode = 0; race.camera_frame.valid = 1; race.camera_frame.focus = 210.0f; race.camera_frame.centre = -50.0f;
    race.cars[0].car.camera_mode = 0;
    watch_frame();
    frame_list(f, catalog, catalog_count, objects, room);
    f->cells = watch.cells; f->ahead_cells = NULL;
    memcpy(presentation.view, view, sizeof view);
    presentation.heading = heading; presentation.sky_scroll = scroll;
    race.camera_frame = frame; race.cars[0].car.camera_mode = mode;
}

/* The player's car body's place in the world, or the watched car's (the free camera turns about it); 0 before a race. */
int race_player_point(float p[3]) {
    float body[12];
    if (watched && math && nm_intro_body_pose(math, &race.cars[watched].car, body)) {
        p[0] = body[9]; p[1] = body[10]; p[2] = body[11];
        return 1;
    }
    if (!math || !nm_player_part_pose(math, &race.cars[0].car, 0, body)) return 0;
    p[0] = body[9]; p[1] = body[10]; p[2] = body[11];
    return 1;
}

void race_status(race_status_t *s) {
    const nm_player_t *car = &race.cars[0].car;
    s->ticks = race.ticks;
    s->phase = race.phase;
    s->rank = race.cars[0].rank;
    s->lap = car->lap.lap;
    s->laps = road.total_laps;
    s->speed_index = car->speed_index;
    s->remaining = race.award.remaining;
    s->crash = race.cars[0].car.camera_mode == 1 && !race.cars[0].car.camera_transition;
}

void race_result(race_result_t *r) {
    if (nm_race_duo.car) { *r = drivers[nm_race_duo.second].result; return; }
    r->phase = race.phase;
    r->rank = race.cars[0].rank;
    r->course = race.course;
    r->clock = race.shared.clock;
    r->best = (int16_t)race.cars[0].car.lap.best_ticks;
}

/* The best-time tables, one per course (the arcade's 24 records), and the time trial's own, seeded from the arcade's
 * defaults at power-on; the EEPROM's over them (save.c). */
static nm_race_record_t records[2][3][24];   /* the races', the time trials' */
static uint8_t records_seeded[2][3];

static nm_race_record_t *records_of(unsigned kind, unsigned course) {
    if (course > 2) return NULL;
    if (!records_seeded[kind][course]) {
        nm_race_records_reset(records[kind][course], nm_race_record_seeds[course]);
        records_seeded[kind][course] = 1;
    }
    return records[kind][course];
}
nm_race_record_t *race_records(unsigned course) { return records_of(0, course); }
nm_race_record_t *race_trials(unsigned course) { return records_of(1, course); }

void race_records_reset(void) {
    memset(records, 0, sizeof records);
    memset(records_seeded, 0, sizeof records_seeded);
}

/* A time trial's place among its course's times (from 0), as nm_race_record_update gives it: RACE_TRIALS and on, none. */
static unsigned trial_place(void) {
    const nm_race_record_t *table = race_trials(race.course);
    if (superspeed != 1 || !table || !(race.cars[0].car.checkpoints.finish_flags & 2)) return RACE_TRIALS;
    unsigned place = 0;
    while (place < RACE_TRIALS && table[place].time < race.shared.clock) ++place;
    return place;
}

int race_record(race_record_result_t *out) {
    memset(out, 0, sizeof *out);
    out->best_lap = race.cars[0].car.lap.best_ticks;
    out->completed = race.cars[0].car.lap.completed;
    if (superspeed != 1) return 0;   /* Superspeed's times take no place among the course's */
    const int trial = nm_race_solo && !multiplayer;
    if (trial && trial_place() >= RACE_TRIALS) return 0;
    nm_race_record_t *table = trial ? race_trials(race.course) : race_records(race.course);
    if (!table) return 0;
    unsigned selected = 24;
    /* upstream nm_race_scene_record (the phase-25 hand-off, after the podium too): penalty 0. */
    const int result = nm_race_record_update(table, race.cars[0].car.checkpoints.finish_flags, race.shared.clock,
        race.view_ticks, trial /* the ranking's TA */, race.cars[0].car.checkpoints.reverse, &selected, &out->notification);
    out->record = result == 2 && selected < 24 ? table + selected : NULL;
    if (trial && out->record) out->notification = 1;   /* every place of a trial's table asks for initials */
    debugf("RACE record: result %d slot %u notification %lu\n", result, selected, (unsigned long)out->notification);
    return result != 0;
}

const nm_drive_params_t *race_math(void) { return math; }

int race_finish(float poses[4][12]) {
    if (!started || !race.finish_branch) return 0;
    if (nm_race_duo.car && (!drivers[nm_race_duo.second].goal || race.finish.timer <= 64)) return 0;   /* seen, then gone */
    for (unsigned part = 0; part < 4; ++part)
        if (!nm_finish_actor_pose(&race.finish_actor, part, race.finish_branch, poses[part])) return 0;
    return race.finish_branch;
}

void race_set_tunnel_twins(const uint16_t *pairs, unsigned count) {
    tunnel_twins = pairs;
    tunnel_twin_count = count;
}

void race_set_catalog(const uint32_t *addresses, unsigned count) {
    catalog_addresses = addresses;
    catalog_address_count = count;
    catalog_index();
    for (unsigned i = 0; i < INTRO_MODELS; ++i) intro_entries[i] = (uint16_t)catalog_entry(nm_intro_model_ids[i]);
}

unsigned race_sound_commands(uint32_t *out, unsigned room) {
    const unsigned n = command_count < room ? command_count : room;
    memcpy(out, commands, n * sizeof *out);
    command_count = 0;
    return n;
}

int race_engine(unsigned seat, unsigned *gear) {
    const nm_player_t *car = &race.cars[0].car;
    *gear = nm_race_duo.car ? drivers[seat].gear : car->gear;
    if (nm_race_duo.car ? drivers[seat].tossed : superspeed_tossed(car)) return 0;
    const int rpm = nm_race_duo.car ? drivers[seat].rpm : car->filtered_rpm;
    return rpm > 1 ? rpm : 1;
}

unsigned race_rumble_commands(unsigned seat, uint32_t out[8]) {
    const unsigned n = rumble_count[seat];
    memcpy(out, rumbles[seat], n * sizeof *out);
    rumble_count[seat] = 0;
    return n;
}
