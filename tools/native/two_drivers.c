/* Two computer drivers (game/autopilot.h) in one race, as the game's multiplayer (race.c race_seat, race_tick), on a PC:
 * the opponents on the simpler steps against the arcade's (plan rows 46, 118, 137).
 *
 *   D=extern/daytona-arcade-recomp/platform/dreamcast-native N=build/romdata/native
 *   gcc -O2 -w -Igame -I$D/include -I$D/code $(for i in intro podium-data race-start-data record-data intent-data \
 *       result-data name; do echo -I$N/headers/$i; done) -DNM_FAR_OPPONENT_PERIOD=4 -DNM_FAR_OPPONENT_BEHIND=5 \
 *       -DNM_OPPONENT_TIERS_EXTERN -DNM_RACE_PACE_EXTERN -DNM_RACE_DUO_EXTERN -DNM_NATIVE_MATH tools/native/two_drivers.c \
 *       $D/code/{drive,contact,road,path,visibility}.c $D/code/render/scene/damage_bodies.c -o build/two_drivers -lm
 *   build/two_drivers $N/packs      a minute; 24 races a course and mode, half of them with one driver far behind
 *
 * Modes as race_set_coasting's: -1 the arcade's, 0 one player's, 1 two players'. A race has its luck: compare the means
 * with their spread. FAILs if a driver ever met a car that was coasting (every bump and pass is to be the arcade's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "race_camera.h"
#include "race_start_data.h"
#include "course_assets.h"
#include "settings.h"
#include "attract.h"
#include "autopilot.h"

nm_opponent_tier_t nm_opponent_tiers[2];
nm_race_duo_t nm_race_duo;
nm_race_pace_t nm_race_pace = { 1, 1, 1, 1, 1, 0 };
int nm_native_math = 1;
float nm_sine_nodes[1025];

static nm_race_scene_t race;
static nm_intro_scene_t view, away_view;
static uint8_t away[sizeof race - offsetof(nm_race_scene_t, shared)];
static nm_contact_pack_t contact;
static nm_road_pack_t road;
static nm_path_pack_t paths[8];
static nm_scenery_pack_t scenery;
static const nm_drive_params_t *math;

static void exchange(void *a, void *b, unsigned size) {
    for (uint8_t *p = a, *q = b; size--; ++p, ++q) { const uint8_t t = *p; *p = *q; *q = t; }
}
static void take_seat(unsigned seat) {   /* race.c race_seat */
    const unsigned duo = nm_race_duo.car;
    if (seat == nm_race_duo.second) return;
    nm_race_duo.second = (uint8_t)seat;
    const nm_race_order_t order = race.order;
    uint8_t rolling[sizeof race.rolling];
    memcpy(rolling, race.rolling, sizeof rolling);
    exchange(&race.cars[0], &race.cars[duo], sizeof race.cars[0]);
    exchange(&race.shared, away, sizeof away);
    race.order = order;
    memcpy(race.rolling + 1, rolling + 1, sizeof rolling - 1);
#define RENUMBER(id) do { if ((id) == 0) (id) = duo; else if ((id) == duo) (id) = 0; } while (0)
    for (unsigned i = 0; i < race.count; ++i) {
        nm_race_car_t *c = &race.cars[i];
        RENUMBER(c->next); RENUMBER(c->previous); RENUMBER(c->remembered);
        RENUMBER(race.order.rank[i]); RENUMBER(race.order.track[i]);
    }
    exchange(&view, &away_view, sizeof view);
}

static int second_car(void) {   /* race.c duo_start */
    unsigned duo = 1;
    float nearest = 1e30f;
    for (unsigned i = 1; i < race.count; ++i) {
        const float *p = race.cars[0].car.boundary.ground.position, *q = race.cars[i].car.boundary.ground.position;
        const float d = hypotf(p[0] - q[0], p[2] - q[2]);
        if (d < nearest) { nearest = d; duo = i; }
    }
    nm_race_car_t *car = &race.cars[duo];
    nm_player_t *c = &car->car;
    const uint16_t next = car->next, previous = car->previous;
    *car = race.cars[0];
    car->next = next; car->previous = previous;
    car->rank = (uint8_t)(race.count - 1 - duo);
    race.rolling[duo] = 0;
    float *height = &car->effects.height.reference_height;
    if (race.rolling[0]) {
        --c->phase[0];
        if (!nm_car_rolling_entry_pose(road.profiles + (uint16_t)c->phase[0], 1, c, height)) return 0;
    } else {
        c->lateral.current = c->lateral.target = c->lateral.current == 384 ? 1408 : 384;
        c->phase[0] = (int16_t)road.grid[0].profile; c->phase[1] = (int16_t)road.grid[0].previous;
        if (!nm_player_grid_pose(math, &contact, &road, paths + car->route, c, height)) return 0;
    }
    memcpy(away, &race.shared, sizeof away);
    nm_race_duo.car = (uint8_t)duo;
    return 1;
}

/* A race's: the drivers' mean place and lap, the opponents' mean way (profiles) at tick 5000, how often they and the
 * drivers passed each other, the opponents' full steps a tick, and the most a car seen ahead turned aside from its way
 * between two pictures (4 ticks), degrees, 99 in 100 under it. */
enum { PLACE, LAP, WAY, PASSES, STEPS, TURN, NUMBERS };
static unsigned met;   /* ticks with a coasting car within 12 units of a driver */
static float turns[200000];
static int ascending(const void *a, const void *b) { return (*(float *)a > *(float *)b) - (*(float *)a < *(float *)b); }

static int run(const char *root, unsigned course, int mode, const float pace[2], double out[NUMBERS]) {
    char path[512];
#define PACK(kind, route) (nm_course_asset(path, sizeof path, root, course, kind, route), path)
    memset(&race, 0, sizeof race); memset(&view, 0, sizeof view); memset(&away_view, 0, sizeof away_view);
    memset(&contact, 0, sizeof contact); memset(&road, 0, sizeof road); memset(paths, 0, sizeof paths);
    memset(&scenery, 0, sizeof scenery); memset(&nm_race_duo, 0, sizeof nm_race_duo);
    nm_opponent_tiers[0] = (nm_opponent_tier_t){ NM_FAR_OPPONENT_PROFILES, NM_FAR_OPPONENT_BEHIND, mode < 0 ? 1 : NM_FAR_OPPONENT_PERIOD };
    nm_opponent_tiers[1] = mode > 0 ? (nm_opponent_tier_t){ 6, 3, 2 } : (nm_opponent_tier_t){ 0, 0, 1 };   /* game/race.h RACE_NEAR_* */
    math = nm_drive_load(PACK(NM_COURSE_DRIVE, 0));
    int loaded = math && nm_contact_load(&contact, PACK(NM_COURSE_CONTACT, 0)) && nm_road_load(&road, PACK(NM_COURSE_ROAD, 0)) &&
                 nm_scenery_load(&scenery, PACK(NM_COURSE_VISIBILITY, 0));
    for (unsigned i = 0; loaded && i < 8; ++i) loaded = nm_path_load(paths + i, PACK(NM_COURSE_ROUTE, i));
    if (!loaded) { printf("course %u: no packs under %s\n", course, root); return 0; }
    nm_native_math_init(math);
    const nm_race_course_start_t *t = nm_race_course_starts + course;
    const nm_race_cameras_t cameras = { t->tracks, t->pit_views, nm_race_crash_keys, nm_race_crash_times, NM_RACE_CRASH_KEYS, t->tunnel };
    nm_road_marks_t marks = { .count = road.profile_count - 1, .values = calloc(road.profile_count, 1) };
    if (!nm_race_scene_start_carried(&race, math, &contact, &road, paths, NM_DIFFICULTY_NORMAL, 0, &marks, road.profile_count,
                                     t->pit, NULL) || !second_car()) return 0;
    race.view_presets = nm_race_view_presets;
    const unsigned duo = nm_race_duo.car;
    autopilot_t ap[2];
    nm_controls_t controls[2] = { 0 };
    uint32_t cells[2][16] = { 0 };
    int pit[2] = { 0 }, done[2] = { 0 };
    for (int s = 1; s >= 0; --s) {
        take_seat((unsigned)s);
        ap[s] = (autopilot_t){ .line = race.cars[0].route, .pace = pace[s] };
        race.passing = (nm_traffic_pass_t){ race.cars[0].next, race.cars[0].previous, 0 };
        for (unsigned i = 0; i < race.count; ++i) { view.detail_order[i] = (uint8_t)i; view.detail_depth[i] = INT16_MAX; }
        if (nm_race_camera_pass(&race, &view, math, &scenery, &cameras, 0)) return 0;
    }
    memset(out, 0, NUMBERS * sizeof *out);
    float heading[44], turn[44];
    int side[44][2] = { 0 }, seen[44] = { 0 };
    unsigned n = 0, count = 0;
    for (; n < 30000 && !(done[0] && done[1]); ++n) {
        for (unsigned s = 0; s < 2; ++s) {
            take_seat(s);
            if (!done[s]) {
                autopilot_step(&ap[s], &race, paths, &controls[s]);
                if (race.phase == 22 && race.award.remaining < 192) race.award.remaining += 640;
            }
            nm_player_tick_input_t in = { .active = { .dynamics = { .motion_scale = 1 } }, .phase = 22 };
            in.active.controls = controls[s];
            in.active.force_recovery = ap[s].start;
            in.active.variant = (race.counter_base + race.ticks) & 1;
            in.award.difficulty = NM_DIFFICULTY_NORMAL;
            for (unsigned i = 0; i < 16; ++i) race.shared.visible_cells[i] |= cells[!s][i];
            nm_race_duo.apart = pit[0] || pit[1];
            for (unsigned i = 1; !s && i < race.count; ++i) {   /* what the tick is about to do with each opponent */
                if (i == duo || race.rolling[i]) continue;
                const unsigned period = nm_race_opponent_period(race.cars, i, &road);
                out[STEPS] += (race.shared.tick + i) % period == 0;
                for (int k = 0; k < 2 && period > 1; ++k) {
                    const float *p = race.cars[i].car.boundary.ground.position, *q = race.cars[k ? duo : 0].car.boundary.ground.position;
                    met += hypotf(p[0] - q[0], p[2] - q[2]) < 12;
                }
            }
            const uint32_t marks_timer = marks.timer;
            const int r = nm_race_scene_step(&race, math, &nm_intro_speeds, &contact, &road, paths, &in, 0, 0, 0,
                (race.counter_base + race.ticks) & 3, &marks, road.profile_count, nm_intro_crash_sequences[0].rows,
                nm_intro_crash_sequences[0].count);
            if (s && marks.timer < marks_timer) marks.timer = marks_timer;
            if (r != 1 && r != 2) { printf("course %u mode %d: REJECTED at tick %u\n", course, mode, n); return 0; }
            if (!done[s]) autopilot_settle(&ap[s], &race);
            (void)nm_player_contact_clear(&race.cars[0].car);
            if (nm_race_camera_pass(&race, &view, math, &scenery, &cameras, 0)) return 0;
            memcpy(cells[s], race.shared.visible_cells, sizeof cells[s]);
            pit[s] = race.rolling[0] == 4 || race.rolling[0] == 5;
            if ((race.phase >= 23 || r == 2) && !done[s]) {
                done[s] = 1;
                out[PLACE] += (race.cars[0].rank + 1) / 2.0;
                out[LAP] += race.shared.clock / 2.0 / road.total_laps;
            }
        }
        take_seat(0);
        for (unsigned i = 1; race.active_phase == 22 && i < race.count; ++i) {
            const nm_player_t *c = &race.cars[i].car;
            if (i == duo || race.rolling[i]) continue;
            if (n == 5000) out[WAY] += c->rank_key / (race.count - 2.0);
            for (int k = 0; k < 2; ++k) {
                const int gap = c->rank_key - race.cars[k ? duo : 0].car.rank_key, now = (gap > 0) - (gap < 0);
                out[PASSES] += now && side[i][k] && now != side[i][k];
                if (now) side[i][k] = now;
            }
            if (n % 4) continue;
            if (c->input_inhibit || c->boundary.damage.spin_ticks || c->boundary.damage.remaining) { seen[i] = 0; continue; }
            const float degrees = (float)(int16_t)c->boundary.heading * (360.0f / 65536);
            const float turned = remainderf(degrees - heading[i], 360);
            const int gap = nm_race_gap(race.cars, i, nm_race_driver(race.cars, i, &road), &road);
            if (seen[i] > 1 && gap > 0 && gap <= 15 && count < sizeof turns / sizeof *turns) turns[count++] = fabsf(turned - turn[i]);
            heading[i] = degrees; turn[i] = turned;
            ++seen[i];
        }
    }
    free(marks.values);
    qsort(turns, count, sizeof *turns, ascending);
    out[TURN] = count ? turns[count * 99 / 100] : 0;
    out[STEPS] /= n;
    return done[0] && done[1];
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: %s PACKS\n", argv[0]); return 2; }
    int failed = 0;
    printf("course mode |  place      ticks a lap   way at 5000  passes      full steps   turn aside (each: mean, spread)\n");
    for (unsigned course = 0; course < 3; ++course) {
        for (int mode = -1; mode < 2; ++mode) {
            double sum[NUMBERS] = { 0 }, squares[NUMBERS] = { 0 }, one[NUMBERS];
            enum { RACES = 24 };
            for (int k = 0; k < RACES; ++k) {
                const float slow = k & 1 ? 0.88f + 0.004f * k : 1.04f + 0.0015f * k, pace[2] = { slow, 1.05f + 0.0015f * k };
                if (!run(argv[1], course, mode, pace, one)) { printf("course %u mode %d race %d not finished\n", course, mode, k); failed = 1; }
                for (int i = 0; i < NUMBERS; ++i) { sum[i] += one[i]; squares[i] += one[i] * one[i]; }
            }
            printf("%4u %5d  |", course, mode);
            for (int i = 0; i < NUMBERS; ++i) {
                const double mean = sum[i] / RACES;
                printf(" %7.1f %-5.1f", mean, sqrt(fmax(0, squares[i] / RACES - mean * mean)));
            }
            printf("\n");
        }
    }
    printf("%s: a coasting car within 12 units of a driver on %u ticks\n", failed || met ? "FAIL" : "PASS", met);
    return failed || met;
}
