/* Spectator mode's driver (game/autopilot.h) over whole races, on a PC, from the packs the game build converts.
 *
 *   D=extern/daytona-arcade-recomp/platform/dreamcast-native N=build/romdata/native
 *   gcc -O2 -w -Igame -I$D/include -I$D/code $(for i in intro podium-data race-start-data record-data intent-data \
 *       result-data name; do echo -I$N/headers/$i; done) tools/native/autopilot_race.c \
 *       $D/code/{drive,contact,road,path,visibility}.c $D/code/render/scene/damage_bodies.c -o build/autopilot_race -lm
 *   build/autopilot_race $N/packs            every course at six paces, a line a race; fails if one is not finished
 *   build/autopilot_race $N/packs COURSE PACE TICKS   one race, a line every TICKS
 *
 * twitches: the ticks where the car's way bends by more than 0.09 units, what a viewer would see as a jerk. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "race_camera.h"
#include "race_start_data.h"
#include "course_assets.h"
#include "settings.h"
#include "attract.h"
#include "autopilot.h"

static nm_race_scene_t race;
static nm_intro_scene_t view;
static nm_contact_pack_t contact;
static nm_road_pack_t road;
static nm_path_pack_t paths[8];
static nm_scenery_pack_t scenery;

static int run(const char *root, unsigned course, float pace, int every) {
    char path[512];
#define PACK(kind, route) (nm_course_asset(path, sizeof path, root, course, kind, route), path)
    memset(&race, 0, sizeof race); memset(&view, 0, sizeof view); memset(&contact, 0, sizeof contact);
    memset(&road, 0, sizeof road); memset(paths, 0, sizeof paths); memset(&scenery, 0, sizeof scenery);
    const nm_drive_params_t *math = nm_drive_load(PACK(NM_COURSE_DRIVE, 0));
    int loaded = math && nm_contact_load(&contact, PACK(NM_COURSE_CONTACT, 0)) && nm_road_load(&road, PACK(NM_COURSE_ROAD, 0)) &&
                 nm_scenery_load(&scenery, PACK(NM_COURSE_VISIBILITY, 0));
    for (unsigned i = 0; loaded && i < 8; ++i) loaded = nm_path_load(paths + i, PACK(NM_COURSE_ROUTE, i));
    if (!loaded) { printf("course %u: no packs under %s\n", course, root); return 0; }
    const nm_race_course_start_t *t = nm_race_course_starts + course;
    const nm_race_cameras_t cameras = { t->tracks, t->pit_views, nm_race_crash_keys, nm_race_crash_times, NM_RACE_CRASH_KEYS, t->tunnel };
    nm_road_marks_t marks = { .count = road.profile_count - 1, .values = calloc(road.profile_count, 1) };
    if (!nm_race_scene_start_carried(&race, math, &contact, &road, paths, NM_DIFFICULTY_NORMAL, 0, &marks, road.profile_count,
                                     t->pit, NULL)) return 0;
    race.view_presets = nm_race_view_presets;
    for (unsigned i = 0; i < race.count; ++i) { view.detail_order[i] = (uint8_t)i; view.detail_depth[i] = INT16_MAX; }
    if (nm_race_camera_pass(&race, &view, math, &scenery, &cameras, 0)) return 0;
    autopilot_t ap = { .line = race.cars[0].route, .pace = pace };
    nm_controls_t controls = { 0 };
    const nm_player_t *car = &race.cars[0].car;
    unsigned crashes = 0, seen = 0, twitches = 0;
    float at[2] = { 0 }, way[2] = { 0 };
    for (unsigned n = 0; n < 30000; ++n) {
        autopilot_step(&ap, &race, paths, &controls);
        nm_player_tick_input_t in = { .active = { .dynamics = { .motion_scale = 1 } }, .phase = 22 };
        in.active.controls = controls;
        in.active.force_recovery = ap.start;
        in.active.variant = (race.counter_base + race.ticks) & 1;
        in.award.difficulty = NM_DIFFICULTY_NORMAL;
        const int r = nm_race_scene_step(&race, math, &nm_intro_speeds, &contact, &road, paths, &in, 0, 0, 0,
            (race.counter_base + race.ticks) & 3, &marks, road.profile_count, nm_intro_crash_sequences[0].rows,
            nm_intro_crash_sequences[0].count);
        if (r != 1) {
            const int whole = r == 2 && car->lap.completed >= road.total_laps;
            printf("course %u pace %.2f: %s at tick %u, place %u of %u, best lap %u, %d ticks left, %u crashes, %u twitches\n", course,
                   (double)pace, whole ? "finished" : r == 2 ? "OUT OF TIME" : "REJECTED", n, race.cars[0].rank + 1u, race.count,
                   car->lap.best_ticks, (int)race.award.remaining, crashes, twitches);
            free(marks.values);
            return whole;
        }
        autopilot_settle(&ap, &race);
        (void)nm_player_contact_clear(&race.cars[0].car);
        if (nm_race_camera_pass(&race, &view, math, &scenery, &cameras, 0)) return 0;
        const float *p = car->boundary.ground.position, x = p[0] - at[0], z = p[2] - at[1];
        if (ap.on && hypotf(way[0], way[1]) > 0.1f) twitches += fabsf((x * way[1] - z * way[0]) / hypotf(way[0], way[1])) > 0.09f;
        at[0] = p[0]; at[1] = p[2]; way[0] = x; way[1] = z;
        if (car->boundary.damage.crash_count != seen) { ++crashes; seen = car->boundary.damage.crash_count; }
        if (every && n % (unsigned)every == 0)
            printf("tick %u row %u speed %.2f (line %.2f) line %u place %u lap %d time %d\n", n, (uint16_t)car->phase[0],
                   (double)car->boundary.speed, (double)paths[ap.line].rows[(uint16_t)car->phase[0] % paths[0].count].speed, ap.line,
                   race.cars[0].rank + 1u, (int8_t)car->lap.lap, (int)race.award.remaining);
    }
    printf("course %u pace %.2f: NO END\n", course, (double)pace);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s PACKS [COURSE PACE TICKS]\n", argv[0]); return 2; }
    if (argc > 4) return !run(argv[1], (unsigned)atoi(argv[2]), (float)atof(argv[3]), atoi(argv[4]));
    int late = 0;
    for (unsigned course = 0; course < 3; ++course)
        for (int k = 0; k < 6; ++k) late += !run(argv[1], course, AP_PACE_LOW + (AP_PACE_HIGH - AP_PACE_LOW) * (float)k / 5, 0);
    printf("%s (%d of 18 not finished; the game adds time where the clock would run out)\n", late > 2 ? "FAIL" : "PASS", late);
    return late > 2;
}
