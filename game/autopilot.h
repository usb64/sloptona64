#ifndef SLOPTONA64_AUTOPILOT_H
#define SLOPTONA64_AUTOPILOT_H
/* Spectator mode's driver, a tick at a time: it keeps the player's car on one of the course's eight driving lines (the
 * opponents' own), changes to another to pass, and works the pedals: the line's own speeds, braked for in time. The
 * engine, gears, grip on the brakes, laps, contacts and crashes stay the arcade's; only the car's place across the road
 * is set, so it cannot run wide (steering its real physics with the wheel lost whole races on Expert). Plain C on
 * upstream's types: tools/native/autopilot_race.c drives whole races with it on the PC. */
#include <math.h>
#include <stdint.h>
#include "race_scene.h"

typedef struct {
    uint8_t line, on;  /* the driving line; whether it held the car a tick ago */
    uint8_t held;      /* ticks before it may change line again */
    uint8_t start;     /* the tick's START press: the recovery after a crash */
    uint16_t stuck;
    float row;         /* its place along the line, in rows */
    float aside[2];    /* what is left of the way from where it was to the line, x and z */
    float to[2];       /* where the tick is to leave it */
    float across;      /* how fast it crosses to the line, units a tick */
    float turn;        /* how fast it turns: the wheel shown */
    float pace;        /* its speed over the opponents' lines' (AP_PACE_LOW to AP_PACE_HIGH: the race's own) */
} autopilot_t;

#ifndef AP_PACE
#define AP_PACE           /* 1.04 to 1.09: about 13th to 1st place; every course finished inside the clock */
#define AP_PACE_LOW 1.04f
#define AP_PACE_HIGH 1.09f
#define AP_BRAKE 0.0060f  /* what it counts on slowing by, units a tick a tick */
#define AP_LOOK 70.0f     /* it looks for another line when it would reach a car on its own within this many ticks */
#endif

/* A point of a line, `row` rows along (a smooth curve through them), and the way it goes there, a row's worth. */
static inline void ap_point(const nm_path_pack_t *line, float row, float at[2], float way[2]) {
    const unsigned n = line->count, i = (unsigned)row % n;
    const float t = row - floorf(row);
    const float *a = line->rows[(i + n - 1) % n].xyz, *b = line->rows[i].xyz, *c = line->rows[(i + 1) % n].xyz,
                *d = line->rows[(i + 2) % n].xyz;
    for (int k = 0; k < 2; ++k) {
        const float p = b[2 * k], m = (c[2 * k] - a[2 * k]) * 0.5f, q = c[2 * k], o = (d[2 * k] - b[2 * k]) * 0.5f;
        const float u = 2 * p - 2 * q + m + o, w = 3 * (q - p) - 2 * m - o;
        at[k] = ((u * t + w) * t + m) * t + p;
        way[k] = (3 * u * t + 2 * w) * t + m;
    }
}

/* The ticks until the car, on `line`, would reach another at speed `v`: at most 120. */
static inline float ap_room(const nm_race_scene_t *race, const nm_path_pack_t *line, float v) {
    const nm_player_t *car = &race->cars[0].car;
    const float *p = car->boundary.ground.position;
    float room = 120.0f;
    for (unsigned i = 1; i < race->count; ++i) {
        const nm_player_t *o = &race->cars[i].car;
        const float *q = o->boundary.ground.position;
        int ahead = (int)(uint16_t)o->phase[0] - (int)(uint16_t)car->phase[0];
        if (ahead < -(int)line->count / 2) ahead += (int)line->count;
        if (ahead < 0 || ahead > 14) continue;   /* rows: about 110 units */
        const float *r = line->rows[(uint16_t)o->phase[0] % line->count].xyz;
        const float yaw = (float)(int16_t)o->boundary.heading * ((float)M_PI / 32768.0f);
        if (fabsf((q[0] - r[0]) * cosf(yaw) + (q[2] - r[2]) * sinf(yaw)) > 2.8f) continue;   /* beside the line */
        const float gap = hypotf(q[0] - p[0], q[2] - p[2]) - 5.0f, closing = v - o->boundary.speed;
        const float ticks = gap < 0.5f ? 0.0f : closing > 0.02f ? gap / closing : 120.0f;
        if (ticks < room) room = ticks;
    }
    return room;
}

/* `out` holds the last tick's controls and takes this one's; the car is put on its line as it goes. Before a race:
 * { .line = the car's route, .pace }. */
static inline void autopilot_step(autopilot_t *ap, nm_race_scene_t *race, const nm_path_pack_t lines[8], nm_controls_t *out) {
    nm_player_t *car = &race->cars[0].car;
    float *p = car->boundary.ground.position, at[2], way[2];
    const float v = fmaxf(car->boundary.speed, 0.0f);
    const unsigned count = lines[0].count;
    const uint8_t accel = out->accel, brake = out->brake;
    const int driving = race->phase == 22 && !car->boundary.damage.remaining && !car->boundary.damage.spin_ticks &&
                        !car->input_inhibit && car->boundary.recovery_ticks <= 0;
    if (driving && !ap->on) {   /* onto the line from where it is */
        float best = 1e9f;
        const int near = (uint16_t)car->phase[0];
        for (int k = -6; k <= 6; ++k) {
            const unsigned i = (unsigned)(near + k + (int)count) % count;
            const float *a = lines[ap->line].rows[i].xyz, *b = lines[ap->line].rows[(i + 1) % count].xyz;
            const float x = b[0] - a[0], z = b[2] - a[2];
            const float t = fminf(0.99f, fmaxf(0, ((p[0] - a[0]) * x + (p[2] - a[2]) * z) / fmaxf(x * x + z * z, 0.01f)));
            const float d = hypotf(p[0] - a[0] - t * x, p[2] - a[2] - t * z);
            if (d < best) { best = d; ap->row = (float)i + t; }
        }
        ap_point(&lines[ap->line], ap->row, at, way);
        ap->aside[0] = p[0] - at[0]; ap->aside[1] = p[2] - at[1];
    }
    if (!driving) ap->across = 0;
    ap->on = (uint8_t)driving;
    float room = ap_room(race, &lines[ap->line], v);
    if (ap->held) --ap->held;
    if (driving && !ap->held && room < AP_LOOK) {
        float most = room + 10.0f, from[2];
        unsigned to = ap->line;
        ap_point(&lines[ap->line], ap->row, from, way);
        for (unsigned l = 0; l < 8; ++l) {
            if (l == ap->line) continue;
            ap_point(&lines[l], ap->row, at, way);
            const float free = ap_room(race, &lines[l], v) - 1.5f * hypotf(at[0] - from[0], at[1] - from[1]);
            if (free > most) { most = free; to = l; }
        }
        if (to != ap->line) {
            ap_point(&lines[to], ap->row, at, way);
            ap->aside[0] += from[0] - at[0]; ap->aside[1] += from[1] - at[1];
            ap->line = (uint8_t)to; ap->held = 50; room = 120.0f;
        }
    }
    /* The pedals. */
    float limit = 9.0f, run = 0;
    const unsigned here = driving ? (unsigned)ap->row : (uint16_t)car->phase[0];
    for (unsigned k = 0; k <= 30; k += 2, run += 16.0f) {   /* rows about 8 units apart */
        const float there = lines[ap->line].rows[(here + k) % count].speed * ap->pace;
        limit = fminf(limit, sqrtf(there * there + 2 * AP_BRAKE * run));
    }
    if (room < 12.0f) limit = fminf(limit, v * 0.98f);   /* no way past yet: behind it */
    out->accel = v < limit ? 255 : 0;
    out->brake = v > limit * 1.04f ? 160 : 0;
    /* Its place: on along the line, what is left aside fading out (no faster than the car could steer). */
    float wheel = 0;
    if (driving) {
        ap_point(&lines[ap->line], ap->row, at, way);
        ap->aside[0] = p[0] - at[0]; ap->aside[1] = p[2] - at[1];   /* a knock included */
        const float left = hypotf(ap->aside[0], ap->aside[1]), off = fminf(fminf(left * 0.03f, 0.09f * fminf(v, 1.0f)), ap->across + 0.003f);
        const float keep = left > 0.02f ? 1.0f - off / left : 0.0f;
        const float go = v * nm_race_pace.player;   /* Superspeed's cars go 2 or 4 times as far a tick */
        float step = go / fmaxf(hypotf(way[0], way[1]), 1.0f), mid[2];
        ap_point(&lines[ap->line], ap->row + step * 0.5f, mid, way);   /* the rows are not evenly spaced */
        step = go / fmaxf(hypotf(way[0], way[1]), 1.0f);
        ap->across = off;
        ap->row += step;
        if (ap->row >= (float)count) ap->row -= (float)count;
        ap->aside[0] *= keep; ap->aside[1] *= keep;
        ap_point(&lines[ap->line], ap->row, ap->to, way);
        ap->to[0] += ap->aside[0]; ap->to[1] += ap->aside[1];
        const float dx = ap->to[0] - p[0], dz = ap->to[1] - p[2];
        if (go > 0.02f) {
            const float to = atan2f(-dx, dz) * (32768.0f / (float)M_PI);
            const float turn = (float)(int16_t)(uint16_t)((int)to - car->boundary.heading) * 0.25f;
            car->boundary.heading = (int16_t)(uint16_t)(car->boundary.heading + (int)turn);
            ap->turn += (fminf(800.0f, fmaxf(-800.0f, turn)) - ap->turn) * 0.12f;
        }
        race->cars[0].route = ap->line;
        car->guided_ticks = 2;                       /* the arcade's guided mode (10ccc): the body leans and turns with the line */
        car->lateral.control = 0;
        car->boundary.damage.initial_inhibit = 0;
        car->force.inertial[0] = car->force.inertial[1] = 0;   /* no slide to lose its grip in */
        wheel = -0.6f * ap->turn;
    }
    out->steer = (int)(wheel > 127 ? 127 : wheel < -127 ? -127 : wheel);
    /* Stopped (a crash, a wall): START, the arcade's recovery. */
    ap->stuck = race->phase == 22 && v < 0.1f ? (uint16_t)(ap->stuck + 1) : 0;
    ap->start = ap->stuck > 90;
    if (ap->start) ap->stuck = 0;
    out->accel_high_edge = (out->accel & 128) && !(accel & 128);
    out->brake_high_edge = (out->brake & 128) && !(brake & 128);
}

/* After the tick: the car exactly on its way (the guidance's own steering is a few hundredths off it, a visible twitch). */
static inline void autopilot_settle(const autopilot_t *ap, nm_race_scene_t *race) {
    nm_player_t *car = &race->cars[0].car;
    if (!ap->on || race->phase != 22 || car->boundary.damage.remaining || car->boundary.damage.spin_ticks) return;
    car->boundary.ground.position[0] = ap->to[0]; car->boundary.ground.position[2] = ap->to[1];
}
#endif
