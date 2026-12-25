/* The game's own race (game/race.c with upstream's simulation) on a PC, driven at random, to find what stops or breaks it: every
 * course, gearbox and mode, one driver, two or the computer, the finish, the victory lap and the attract. Built with the compiler's
 * checks of memory and arithmetic. Needs the race's data (docs/building.md, "Native gameplay") and `make game`'s files.
 *
 *   sh tools/native/fuzz_race.sh [FIRST_SEED [RACES]]        (100 races: some minutes); one seed again: SEED 1
 *
 * Stops at the first seed that breaks a check; a race the simulation refuses to go on with is said ("REFUSED"): in the game the
 * picture would go on without the race. */
#include "../../game/race.c"

enum { ROOM = RENDER_MAX_OBJECTS };
uint64_t host_ticks;
int render_weather;
game_settings_t settings;
static uint8_t raining, fall;
void render_idle(void) {}
int render_fall(void) { return fall; }
int render_raining(void) { return raining; }
void hud_seat(unsigned driver) { (void)driver; }
void hud_race_start(const nm_race_scene_t *r, const nm_drive_params_t *m, unsigned c, unsigned g) { (void)r; (void)m; (void)c; (void)g; }
void hud_race_tick(const nm_race_scene_t *r, uint32_t v, unsigned w) { (void)r; (void)v; (void)w; }

static uint32_t state;
static unsigned rnd(unsigned n) { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return (state >> 4) % n; }
static uint8_t *read_all(const char *path, int *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *size = (int)ftell(f); rewind(f);
    uint8_t *b = malloc((size_t)*size);
    if (fread(b, 1, (size_t)*size, f) != (size_t)*size) abort();
    fclose(f);
    return b;
}
static void turn(uint8_t *p, unsigned width, unsigned count) {   /* the console's byte order to the PC's */
    for (; count--; p += width) for (unsigned i = 0; i < width / 2; ++i) { const uint8_t t = p[i]; p[i] = p[width - 1 - i]; p[width - 1 - i] = t; }
}
void *asset_load(const char *name, int *size) {
    char path[96];
    snprintf(path, sizeof path, "build/game/filesystem/%s", strrchr(name, '/') + 1);
    uint8_t *b = read_all(path, size);
    if (!b) return NULL;
    if (!memcmp(b, "WOB1", 4)) {
        turn(b + 4, 4, 1);
        uint32_t rows; memcpy(&rows, b + 4, 4);
        for (uint8_t *p = b + 8; rows--; ) {
            turn(p + 2, 2, 3);
            uint16_t flags; memcpy(&flags, p + 2, 2);
            p += 12;
            if (flags & WORLD_PLACED) { turn(p, 4, 12); p += 48; }
        }
    } else if (!memcmp(b, "CLK3", 4)) {
        turn(b + 4, 4, 1);
        uint32_t rows; memcpy(&rows, b + 4, 4);
        for (unsigned i = 0; i < rows; ++i) { turn(b + 8 + CLOCK_ROW * i + 8, 2, 4); turn(b + 8 + CLOCK_ROW * i + 16, 4, 1); }
    } else if (!memcmp(b, "SIG1", 4)) {
        turn(b + 8, 4, 5);
        const unsigned frames = (unsigned)(b[6] << 8 | b[7]);
        uint8_t *p = b + 28;
        for (unsigned i = 0; i < frames; ++i) for (unsigned c = *p++; c--; p += 49) turn(p + 1, 4, 12);
    }
    return b;
}

static uint16_t *catalog;
static uint32_t catalog_count;
static void read_catalog(void) {   /* OUT.cat of tools/scene/convert_actors.py */
    int size;
    uint8_t *b = read_all("build/game/filesystem/cars.cat", &size);
    if (!b || memcmp(b, "CAT2", 4)) { fprintf(stderr, "build/game/filesystem/cars.cat: make game first\n"); exit(2); }
    turn(b + 4, 4, 1);
    memcpy(&catalog_count, b + 4, 4);
    turn(b + 8, 4, catalog_count);
    catalog = (uint16_t *)(b + 8 + 4 * catalog_count);
    turn((uint8_t *)catalog, 2, catalog_count);
    race_set_catalog((const uint32_t *)(b + 8), catalog_count);
}

/* A driver's hands: a style for a while, then another. */
typedef struct { unsigned style, left, hold; int stick, want; uint8_t accel, brake; } hands_t;
static race_input_t drive(hands_t *h, unsigned gears) {
    race_input_t in = { 0 };
    if (!h->left) { h->style = rnd(7); h->left = 60 + rnd(900); h->hold = 0; }
    --h->left;
    if (!h->hold) {
        h->hold = 1 + rnd(h->style == 6 ? 4 : 50);
        h->want = rnd(3) ? (int)rnd(255) - 127 : 0;
        h->accel = rnd(6) ? 255 : (uint8_t)rnd(256);
        h->brake = rnd(8) ? 0 : (uint8_t)rnd(256);
    }
    --h->hold;
    switch (h->style) {
    case 0: h->want = 0; h->accel = 255; h->brake = 0; break;               /* straight on into whatever is there */
    case 1: h->want = 127; h->accel = 255; break;                           /* round and round */
    case 2: h->want = -127; h->accel = 255; break;
    case 3: h->accel = 0; if (!rnd(200)) h->brake = 255; break;             /* let it roll, stop */
    default: break;                                                         /* at random */
    }
    h->stick += h->want > h->stick ? (h->want - h->stick < 12 ? h->want - h->stick : 12) : (h->stick - h->want < 12 ? h->want - h->stick : -12);
    in.stick = (int8_t)h->stick; in.accel = h->accel; in.brake = h->brake;
    in.start = !rnd(120);
    if (gears && !rnd(25)) in.shift = rnd(4) ? 1 : -1;
    if (!rnd(90)) in.views = 1u << rnd(20);
    in.unseen = !rnd(3);
    return in;
}

static unsigned most_objects;
static void check_frame(const char *when) {
    static render_object_t objects[ROOM];
    render_frame_t f = { 0 };
    memset(objects, 0x5a, sizeof objects);
    race_frame(&f, catalog, catalog_count, objects, ROOM);
    if (f.object_count > ROOM || f.pool_count > RACE_POOLS) { fprintf(stderr, "%s: %u objects, %u pools\n", when, f.object_count, f.pool_count); abort(); }
    if (f.object_count > most_objects) most_objects = f.object_count;
    for (unsigned i = 0; i < 12; ++i) if (!isfinite(f.view[i])) { fprintf(stderr, "%s: the view is not a number\n", when); abort(); }
    for (unsigned n = 0; n < f.object_count; ++n)
        for (unsigned i = 0; i < 12; ++i)
            if (!isfinite(objects[n].matrix[i])) { fprintf(stderr, "%s: object %u of %u (mesh %u) is not a number\n", when, n, f.object_count, objects[n].mesh); abort(); }
}
static void check_cars(void) {
    for (unsigned i = 0; i < race.count; ++i)
        for (unsigned a = 0; a < 3; ++a)
            if (!isfinite(race.cars[i].car.boundary.ground.position[a])) { fprintf(stderr, "tick %u: car %u is nowhere\n", (unsigned)race.ticks, i); abort(); }
    race_status_t s;
    race_status(&s);
    if (race.count && s.rank >= race.count && !(nm_race_solo && s.rank <= RACE_TRIALS)) {   /* alone: the trials' table */ fprintf(stderr, "tick %u: place %u of %u\n", (unsigned)race.ticks, s.rank, race.count); abort(); }
}

int main(int argc, char **argv) {
    const char *root = "build/romdata/native/packs";
    const unsigned first = argc > 1 ? (unsigned)atoi(argv[1]) : 1, races = argc > 2 ? (unsigned)atoi(argv[2]) : 100;
    unsigned refused = 0, finished = 0, podiums = 0, records = 0;
    read_catalog();
    race_set_native_math(1);
    race_records_reset();
    if (!race_load_drive(root)) { fprintf(stderr, "%s: no packs\n", root); return 2; }
    for (unsigned seed = first; seed < first + races; ++seed) {
        state = seed * 2654435761u + 1; for (unsigned i = 0; i < 8; ++i) rnd(2);
        host_ticks += rnd(100000);
        const unsigned course = rnd(3), gears = rnd(2), players = rnd(4) ? 1 : 2, solo = !rnd(4), watch = players == 1 && !rnd(3), superspeed = rnd(2) ? 0 : rnd(5);
        const unsigned rain = !rnd(3), night = !rnd(3), show = !rnd(8), helper = !watch && rnd(3);
        raining = (uint8_t)rain; render_weather = rain ? RENDER_RAIN : night ? RENDER_NIGHT : RENDER_CLEAR;
        race_set_lights((int)night); race_set_tornado(rain ? (rnd(2) ? 2 + (int)rnd(9) : 1) : 0);
        race_set_coasting(players == 2 ? 1 : (int)rnd(2) - 1); race_set_superspeed(superspeed);
        race_set_solo((int)solo); race_set_spectator((int)watch); race_set_multiplayer(players == 2, rnd(2));
        race_set_potato(!rnd(6)); race_set_music(rnd(4)); race_set_native_math(rnd(8) != 0); race_set_near_cars(rnd(7));
        fprintf(stderr, "seed %u: course %u%s%s%s%s%s%s%s superspeed %u: ", seed, course, gears ? " manual" : "", players == 2 ? " two" : "", solo ? " alone" : "",
                watch ? " watching" : "", helper ? " helped" : "", rain ? " rain" : night ? " night" : "", show ? " attract" : "", superspeed);
        if (show) {
            int r = race_attract_start(root, course, superspeed), last;
            for (unsigned t = 0; r == 1 && t < 4000; ++t) { r = race_attract_tick(); race_attract_phase(&last); if (t % 7 == 0) check_frame("attract"); }
            fprintf(stderr, "attract %d\n", r);
            if (r != 2) ++refused;
            race_stop();
            continue;
        }
        if (!race_start(root, course, gears)) { fprintf(stderr, "REFUSED at the start\n"); ++refused; continue; }
        hands_t hands[2] = { { 0 } };
        int r = 1;
        unsigned t = 0;
        const unsigned stop = rnd(4) ? 40000 : rnd(4000);     /* or left in the middle, as by Z+START */
        for (; r == 1 && t < stop; ++t) {
            /* Now and then the computer takes the wheel, or a race of random driving would never leave the first bends. */
            if (helper && t % 256 == 0) race_set_spectator(rnd(4) != 0);
            race_input_t in[2] = { drive(&hands[0], gears), drive(&hands[1], 1) };
            host_ticks += 1500000 + rnd(400000);
            fall = (uint8_t)(rnd(500) ? RENDER_FALL : RENDER_FALL_HELD);
            r = race_tick(in);
            check_cars();
            uint32_t out[48]; race_sound_commands(out, 48); race_rumble_commands(0, out); if (players == 2) race_rumble_commands(1, out);
            if (watch && !rnd(200)) race_watch((int)rnd(3) - 1);
            if (t % (1 + rnd(4)) == 0) {
                for (unsigned seat = players; seat--; ) {
                    if (players == 2) race_seat(seat);
                    check_frame("race");
                    float p[12], poses[4][12];
                    race_player_point(p); race_finish(poses); race_tornado_near();
                    unsigned gear; race_engine(seat, &gear);
                }
            }
        }
        race_set_spectator((int)watch);
        if (!r) {
            const nm_player_t *p = &race.cars[0].car;
            fprintf(stderr, "REFUSED at tick %u phase %u, driver %u: speed index %ld, profile %u, path flags %x, light range %u, at %g %g %g\n", (unsigned)race.ticks,
                    race.phase, nm_race_duo.second, (long)p->speed_index, (unsigned)p->phase[0] & 0xffff, (unsigned)p->path_flags, race.scene_light.index,
                    (double)p->boundary.ground.position[0], (double)p->boundary.ground.position[1], (double)p->boundary.ground.position[2]);
            ++refused; race_stop(); continue;
        }
        if (r == 2) {
            ++finished;
            race_result_t e; race_result(&e);
            const unsigned end = race.ticks;
            race_record_result_t rec = { 0 };
            if (players == 1 && !watch && race_record(&rec) && rec.record) ++records;
            fprintf(stderr, "over at %u, place %u, clock %u%s\n", t, e.rank + 1, (unsigned)e.clock, e.phase == 27 ? ", podium" : "");
            if (e.phase == 27 && players == 1) {
                ++podiums;
                if (!race_victory_start()) { fprintf(stderr, "REFUSED: the victory lap\n"); ++refused; }
                else {
                    for (unsigned v = 0; v < VICTORY_TICKS; ++v) { if (race_victory_tick() != 1) { fprintf(stderr, "REFUSED: the victory lap at %u (the race at %u)\n", v, end); ++refused; break; } check_frame("victory"); }
                }
            }
        } else fprintf(stderr, "left at %u, phase %u, lap %u\n", t, race.phase, (unsigned)race.cars[0].car.lap.completed);
        race_stop();
    }
    fprintf(stderr, "%u races: %u over, %u podiums, %u records, %u REFUSED; at most %u objects of %u\n", races, finished, podiums, records, refused, most_objects, ROOM);
    return refused != 0;
}
