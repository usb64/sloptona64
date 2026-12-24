#ifndef SLOPTONA64_TORNADO_H
#define SLOPTONA64_TORNADO_H
/* The rain weather's tornado: in one race of TORNADO_ONE_IN it forms some time after the start, wanders along the course from
 * side to side of the road, throws every car it touches (race.c), and dies away. Where the road is covered (tunnels) it
 * lifts and hurries on. Plain C on upstream's types. */
#include <math.h>
#include "path.h"
#include "road.h"

enum { TORNADO_ONE_IN = 5, TORNADO_HZ = 57 };
#define TORNADO_REACH 5.0f      /* a car's centre this near its foot is thrown */
#define TORNADO_HEARD 170.0f    /* its sound's reach */
typedef struct {
    int32_t due, left;          /* ticks until it forms (-1: none this race), ticks it then has */
    float row, pace;            /* where it is along the line, in the line's rows; rows a tick, against the cars or with them */
    float age;                  /* seconds since it formed */
    float at[3], strength;      /* its foot; 0 none, 1 whole */
} tornado_t;

/* A race's: always (the test switch) soon and close. */
static inline void tornado_plan(tornado_t *t, uint32_t seed, int always) {
    seed = seed * 2654435761u ^ seed >> 13;
    *t = (tornado_t){ .due = -1 };
    if (!always && seed % TORNADO_ONE_IN) return;
    seed = seed * 1664525u + 1013904223u;
    t->due = always ? 2 * TORNADO_HZ : (int32_t)(10 + (seed >> 8) % 35) * TORNADO_HZ;
    t->left = (int32_t)(75 + (seed >> 16) % 45) * TORNADO_HZ;
    t->pace = (seed >> 27 & 1 ? 1.0f : -1.0f) * (0.02f + 0.02f * (float)(seed >> 20 & 15) / 15.0f);   /* 9 to 18 units a second */
    t->row = always ? 25.0f : 0.25f + 0.5f * (float)(seed >> 4 & 255) / 255.0f;   /* ahead of the player: rows, or of a lap */
}

/* A tick while the race is under way: 1 while it is there. from: the player's row. The foot's height is the caller's. */
static inline int tornado_step(tornado_t *t, const nm_path_pack_t *line, const nm_road_pack_t *road, unsigned from) {
    if (t->due < 0 || !line->rows || line->count < 2) return 0;
    const float rows = (float)line->count;
    if (t->due > 0) {
        if (--t->due) return 0;
        t->row = (float)from + (t->row < 1.0f ? t->row * rows : t->row);
        t->due = 0;
    }
    while (t->row >= rows) t->row -= rows;
    while (t->row < 0) t->row += rows;
    const unsigned i = (unsigned)t->row < line->count ? (unsigned)t->row : line->count - 1;
    const nm_path_row_t *a = &line->rows[i], *b = &line->rows[(i + 1) % line->count];
    const int covered = a->road < road->map_count && road->mapping[a->road].flags & 256;
    t->age += 1.0f / TORNADO_HZ;
    if (t->left > 0) --t->left;
    const float to = covered || !t->left ? 0.0f : 1.0f, step = 1.0f / (3 * TORNADO_HZ);
    t->strength = t->strength < to ? fminf(to, t->strength + step) : fmaxf(to, t->strength - 2 * step);
    if (!t->left && t->strength <= 0) { t->due = -1; return 0; }
    const float f = t->row - (float)i;
    float dx = b->xyz[0] - a->xyz[0], dz = b->xyz[2] - a->xyz[2];
    const float l = sqrtf(dx * dx + dz * dz), side = 9.0f * sinf(0.45f * t->age) + 6.0f * sinf(1.13f * t->age + 1.0f);
    if (l > 0.01f) { dx /= l; dz /= l; }
    t->at[0] = a->xyz[0] + f * (b->xyz[0] - a->xyz[0]) + side * dz;
    t->at[1] = a->xyz[1] + f * (b->xyz[1] - a->xyz[1]);
    t->at[2] = a->xyz[2] + f * (b->xyz[2] - a->xyz[2]) - side * dx;
    t->row += t->pace * (covered ? 8.0f : 1.0f);
    return 1;
}

static inline float tornado_distance2(const tornado_t *t, const float p[3]) {
    const float dx = p[0] - t->at[0], dz = p[2] - t->at[2];
    return dx * dx + dz * dz;
}
static inline int tornado_touches(const tornado_t *t, const float p[3]) {
    return t->strength > 0.6f && fabsf(p[1] - t->at[1]) < 8.0f && tornado_distance2(t, p) < TORNADO_REACH * TORNADO_REACH;
}
#endif
