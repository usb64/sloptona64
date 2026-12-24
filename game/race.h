#ifndef SLOPTONA64_RACE_H
#define SLOPTONA64_RACE_H
/* The race (game/race.c): upstream's native simulation ticked with the pad. */
#include <stdint.h>
#include "render.h"

typedef struct {
    int8_t stick;           /* steering, -127..127 */
    uint8_t accel, brake;   /* pedals, 0..255 */
    uint8_t start;          /* START pressed this tick (recover; the slot machine) */
    uint8_t unseen;         /* no frame shows this tick: the picture's part of it left out */
    int8_t shift;           /* manual: +1 one gear up, -1 one down (this tick) */
    uint32_t views;         /* the view buttons held (race_view.h layout) */
    /* Scripted: controls already decoded (steer, pedals, edges as upstream's race scripts hold them). */
    uint8_t scripted, edges;
    int8_t decoded_steer;
} race_input_t;

typedef struct {
    uint32_t ticks, remaining;
    int32_t speed_index;
    unsigned phase, rank, lap, laps;
    int crash;              /* the player's crash camera (5c14: a crash that flips the car), as long as it shows */
} race_status_t;

/* Load course `course`'s packs from `root` and start a race (0: automatic), stopping any race before. */
int race_start(const char *root, unsigned course, unsigned transmission);
/* The music of the races started from now on (upstream audio/music_select.h: 0 The King of Speed, 1 Sky High, 2 Let's Go
 * Away, 3 Pounding Pavement), with its finish and podium pieces; the podium's two sound commands. */
void race_set_music(unsigned choice);
void race_podium_commands(uint32_t out[2]);
/* The victory lap after a top-three finish, in place of the race on its loaded course (before race_free_contact):
 * race_frame then draws it. A tick of it: 1 on, 0 rejected. It lasts VICTORY_TICKS; race_stop ends it. */
enum { VICTORY_TICKS = 1598 - 384 };
int race_victory_start(void);
int race_victory_tick(void);
/* The race's course packs out of memory (the drive pack stays: every course shares it). */
void race_stop(void);
/* The course's collision data out of memory, after the last tick (race_frame needs none of it). */
void race_free_contact(void);
/* The attract, live (upstream practice.c): course's cinematic and ranking (1922 ticks), then its V.R. demo (834),
 * from the course's packs and the race's catalogue. race_frame draws it (race_status and race_tick do not apply);
 * race_stop ends it. race_attract_tick: one tick, 1 on, 2 over (the demo's end), 0 rejected. Its phase (3 to 7) and
 * 5010b0 for the attract's 2D layer. */
int race_attract_start(const char *root, unsigned course, unsigned pace);   /* pace: as race_set_superspeed's */
/* The drive table, kept from boot (loaded first: a block loaded later and never freed broke up the heap). */
int race_load_drive(const char *root);
int race_attract_tick(void);
unsigned race_attract_phase(int *last);
uint32_t race_attract_counter(void);
uint32_t race_attract_crashes(void);
/* One gameplay tick: 1, 2 at the finish handoff, 0 if the simulation refused. */
int race_tick(const race_input_t *in);
/* Night's lights for f->view, once the frame's camera has been moved (the free camera): race_frame makes them itself. */
void race_frame_lights(render_frame_t *f);
/* The frame to draw after the last tick; the cars' parts go into objects. */
void race_frame(render_frame_t *f, const uint16_t *catalog, unsigned catalog_count, render_object_t *objects,
                unsigned room);
void race_status(race_status_t *s);
/* The player's car body's place in the world (the free camera's pivot); 0 if none. */
int race_player_point(float p[3]);
/* At the finish handoff: what the results show. phase 27: a top-three finish (the podium first), 25: the
 * results straight away. rank from 0 (1st), clock the race's time in ticks, best the best lap's. */
typedef struct {
    unsigned phase, rank, course;
    uint32_t clock;
    int16_t best;
} race_result_t;
void race_result(race_result_t *r);
/* The best-time records: the race's time goes into its course's table at the results' hand-off (upstream
 * nm_race_scene_record). notification bit 0: a place in the top 6, the name entry asks for initials. */
#include "race_records.h"
typedef struct {
    nm_race_record_t *record;   /* the slot taken, or NULL */
    uint32_t notification;
    uint16_t best_lap;
    unsigned completed;
} race_record_result_t;
int race_record(race_record_result_t *out);
nm_race_record_t *race_records(unsigned course);
/* The time trial's own tables: the first RACE_TRIALS places count and are saved. race_record puts a trial's time here. */
enum { RACE_TRIALS = 16 };
nm_race_record_t *race_trials(unsigned course);
/* Every table back to the arcade's defaults. */
void race_records_reset(void);
/* The finish's GOAL letters (upstream's finish actor, phases 23/24): their four poses in view space and the
 * branch (1 flying in, 2 settled), or 0 when they are not shown. */
int race_finish(float poses[4][12]);
/* The drive pack's parameters (upstream's pose helpers take them); NULL before a race. */
#include "drive.h"
const nm_drive_params_t *race_math(void);
/* The model address of each catalogue entry (for the player's parts, named by address). */
void race_set_catalog(const uint32_t *addresses, unsigned count);
/* The windows' twins with Advanced's tunnel texture: `count` pairs (mesh, twin), the catalogue's. */
void race_set_tunnel_twins(const uint16_t *pairs, unsigned count);
/* Whether race_frame draws the frame-counter animations (the moving scenery; 1 at start; the benchmark's
 * "no anim" row turns them off). */
void race_set_clock(int on);
/* Night: the cars' headlights on the road (race_frame's light pools); 0 at start. */
void race_set_lights(int on);
/* The opponents' steps (patch 0006): -1 every car every tick (the arcade's); 0 the far tier as built (15 profiles
 * ahead, 5 behind: one full step in 4); 1 also a near tier: from RACE_NEAR_AHEAD profiles ahead or RACE_NEAR_BEHIND
 * behind, one full step in 2, coasting between (plan row 46; not with Superspeed: too far between steps). Cars within
 * the arcade's reach of a driver (32 units) always step fully (plan row 137). Takes effect at once. */
#define RACE_NEAR_AHEAD 6
#define RACE_NEAR_BEHIND 3
void race_set_coasting(int mode);
/* 1 (the game's default): divide, length and sine on the FPU; 0: the arcade's TGP tables (patch 0008). At once. */
void race_set_native_math(int on);
/* How many of the nearest opponents keep the arcade's level of detail (car_parts, plan row 79): 6 as built, 0 as before
 * it (the benchmark's `cars old` row). */
void race_set_near_cars(unsigned count);
/* The potato picture (plan row 103): only the course and the cars drawn (no props, moving scenery or pit crew), the
 * nearest RACE_POTATO_CARS opponents in less detail. The race is the same. */
enum { RACE_POTATO_CARS = 14 };
void race_set_potato(int on);
/* The time trial: the player alone on the course (no opponents stepped, drawn or met; patch 0010). Before race_start. */
void race_set_solo(int on);
/* Spectator mode, before race_start: the computer drives the player's car (autopilot.h; of race_tick's input only the view
 * buttons count) and the clock never runs out. race_watch: the picture and the HUD's place to the car ahead (1) or behind
 * (-1), or back to the player's (0; the finish does it too), while the race is under way. race_watched: 0 the player's. */
void race_set_spectator(int on);
void race_watch(int by);
unsigned race_watched(void);
/* Multiplayer, before race_start: a second driver beside the player, in the nearest opponent's place, with the gearbox
 * given. race_tick then takes two inputs; the race ends (2) once both are over the line or out of time. race_seat: the
 * driver the functions here speak of from then on (race_frame, race_status, race_result, race_finish; the HUD's too): 0
 * the first, as race_start and race_tick leave it and race_tick needs it, 1 the second. */
void race_set_multiplayer(int on, unsigned gearbox);
void race_seat(unsigned seat);
/* A driver's own effects (the Rumble Pak's) of the ticks since the last call. */
unsigned race_rumble_commands(unsigned seat, uint32_t out[8]);
/* The revs of a driver's engine a minute, 0 while the car is thrown about by a crash; its gear. */
int race_engine(unsigned seat, unsigned *gear);
/* Superspeed, set before race_start (the attract and the victory lap turn it off): 0 off, 1 every car at twice the
 * arcade's top speed and acceleration, 2 at four times; crashes higher and wilder in both. The player's car flips on what
 * would flip it at the arcade's pace; 3 (Chaos): 2, but flipping as easily as that speed makes it. */
void race_set_superspeed(unsigned level);
/* The rain's tornado in the race started next: 0 never, 1 rarely, 2 and on always; and how near it is now (its sound): 0..1. */
void race_set_tornado(int mode);
float race_tornado_near(void);
/* The per-tick simulation's build (race_sim.c, plan row 54): 0 -O3, 1 -Os. Takes effect at once. */
/* The sound board commands of the ticks since the last call (the arcade's 24-bit commands). */
unsigned race_sound_commands(uint32_t *out, unsigned room);
#endif
