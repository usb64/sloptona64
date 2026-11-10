/* sloptona64: Daytona USA on the N64.
 *
 * The game is upstream's native reimplementation of the arcade program
 * (platform/dreamcast-native, bit-exact to the arcade: see racetest/), its
 * assets converted from your ROM set; the renderer is src/render. For now: a
 * race on the Beginner course from the grid, automatic transmission.
 *
 * Controls: stick steers, A accelerates, B (or Z) brakes, START recovers;
 * C-left/up/right/down pick the views VR1..VR4.
 *
 * The arcade ticks its game at 57.5 Hz. Ticks follow real time here: a frame
 * that takes longer to draw is followed by several ticks (up to 4), as the
 * Dreamcast port does. GAME_DEMO drives with the throttle held, for emulator
 * runs without input. */
#include <libdragon.h>
#include <string.h>
#include "fpu_ieee.h"
#include "render.h"
#include "race.h"
#include "sound.h"
#include "hud_game.h"
#include "race_script_data.h"   /* generated: docs/building.md */
#ifdef GAME_SAMPLE
#include "sampler.h"
#endif

#define TICK_HZ 57.5242

static uint16_t *catalog;
static unsigned catalog_count;

static void load_catalog(const char *name) {
    int size;
    uint8_t *data = asset_load(name, &size);
    assertf(data && !memcmp(data, "CAT2", 4), "%s: not a model catalogue", name);
    catalog_count = (uint32_t)data[4] << 24 | data[5] << 16 | data[6] << 8 | data[7];
    /* Big-endian words and halfwords, as the CPU reads them. */
    race_set_catalog((const uint32_t *)(data + 8), catalog_count);
    catalog = (uint16_t *)(data + 8 + 4 * catalog_count);
}

static race_input_t read_pad(int *start_latch) {
    joypad_poll();
    const joypad_inputs_t in = joypad_get_inputs(JOYPAD_PORT_1);
    const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    race_input_t r = { 0 };
    /* The N64 stick reaches about +-80: full lock there. */
    int x = in.stick_x * 127 / 80;
    r.stick = (int8_t)(x > 127 ? 127 : x < -127 ? -127 : x);
    r.accel = in.btn.a ? 255 : 0;
    r.brake = (in.btn.b || in.btn.z) ? 255 : 0;
    if (pressed.start) *start_latch = 1;
    /* VR1..VR4: race_view.h's held-button bits 1..4. */
    r.views = (in.btn.c_left ? 2u : 0) | (in.btn.c_up ? 4u : 0) | (in.btn.c_right ? 8u : 0) | (in.btn.c_down ? 16u : 0);
#ifdef GAME_DEMO
    r.accel = 255;
#endif
    return r;
}

static void hud_overlay(void *arg) { (void)arg; hud_draw(); }

static void overlay(float fps) {
    char line[32];
    snprintf(line, sizeof line, "%.0f fps", fps);
    rdpq_text_print(NULL, 1, 260, 232, line);
}

/* A full-screen text page. */
static void page(const char *const *lines, unsigned count, int selected) {
    surface_t *fb = display_get();
    rdpq_attach_clear(fb, NULL);
    for (unsigned i = 0; i < count; ++i) {
        char line[64];
        snprintf(line, sizeof line, "%s%s", (int)i == selected ? "> " : "  ", lines[i]);
        rdpq_text_print(NULL, 1, 32, 40 + 14 * i, line);
    }
    rdpq_detach_show();
}

static void message(const char *text) {
    const char *lines[] = { text };
    for (;;) page(lines, 1, -1);
}

/* The boot menu: course, and whether to drive or to watch the arcade's own run. */
static void menu(int *course, int *watch) {
    static const struct { const char *label; int course, watch, ready; } items[] = {
        { "BEGINNER  - drive", 0, 0, 1 },
        { "BEGINNER  - watch the arcade's run", 0, 1, 1 },
        { "ADVANCED  - drive", 2, 0, 1 },
        { "EXPERT    - not ready yet (memory)", 1, 0, 0 },
    };
    const unsigned n = sizeof items / sizeof items[0];
    int at = 0;
    for (;;) {
        joypad_poll();
        const joypad_buttons_t p = joypad_get_buttons_pressed(JOYPAD_PORT_1);
        const joypad_axis_t dir = joypad_get_axis_pressed(JOYPAD_PORT_1, JOYPAD_AXIS_STICK_Y);
        if (p.d_down || dir < 0) at = (at + 1) % n;
        if (p.d_up || dir > 0) at = (at + n - 1) % n;
        if ((p.a || p.start) && items[at].ready) { *course = items[at].course; *watch = items[at].watch; break; }
        const char *lines[16];
        lines[0] = "DAYTONA USA 64  (sloptona64)";
        lines[1] = "";
        for (unsigned i = 0; i < n; ++i) lines[2 + i] = items[i].label;
        lines[2 + n] = "";
        lines[3 + n] = "A: start   Stick: steer   A: gas   B/Z: brake";
        lines[4 + n] = "C buttons: views   START: recover";
        page(lines, 5 + n, at + 2);
    }
    const char *loading[] = { "Loading..." };
    page(loading, 1, -1);
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    fpu_ieee_init();
    joypad_init();
    render_init("rom:/cars.act");
    rdpq_text_register_font(1, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));
#ifdef GAME_COURSE
    const int course = GAME_COURSE;
#ifdef GAME_SCRIPT
    const int watch = 1;
#else
    const int watch = 0;
#endif
#else
    int course, watch;
    menu(&course, &watch);
#endif
    {
        char scene[32], sky[32];
        snprintf(scene, sizeof scene, "rom:/course%d.scn", course);
        snprintf(sky, sizeof sky, "rom:/sky%d.sky", course);
        render_course(scene, sky);
    }
    load_catalog("rom:/cars.cat");
    sound_init();
    if (!hud_load("rom:/")) debugf("GAME no HUD art\n");
    {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("GAME sound and HUD: heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
    }
    if (!race_start("rom:", course, 0)) {
        debugf("GAME race start failed\n");
        message("The race could not start (see the debug log).");
    }
    {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("GAME race started; heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
    }

    static render_object_t objects[RENDER_MAX_OBJECTS];
#ifdef GAME_SAMPLE
    sampler_start();
#endif
    const uint64_t start = get_ticks();
    uint64_t ticks_done = 0, window_start = start;
    unsigned frames __attribute__((unused)) = 0, window_frames = 0;
    float fps = 0;
    int start_latch = 0, finished = 0;
    uint32_t simulated = 0;   /* ticks simulated (ticks_done also counts those dropped behind real time) */
    for (;; ++frames) {
        race_input_t input = read_pad(&start_latch);
        /* The ticks due by now, at most 4 a frame. */
        uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
#ifdef GAME_FREEZE
        /* Comparisons: exactly GAME_FREEZE ticks simulated (up to 4 a frame, whatever the time), then the
         * frame keeps being drawn. */
        due = ticks_done + 4 > GAME_FREEZE ? GAME_FREEZE : ticks_done + 4;
        if (ticks_done >= GAME_FREEZE) {
            static int said;
            if (!said++) debugf("GAME FROZEN at tick %d\n", GAME_FREEZE);
        }
#endif
#ifdef GAME_PROFILE
        const uint64_t p0 = get_ticks();
        unsigned ticked = 0;
#endif
        for (unsigned k = 0; k < 4 && ticks_done < due && !finished; ++k, ++ticks_done) {
#ifdef GAME_PROFILE
            ++ticked;
#endif
            input.start = (uint8_t)start_latch; start_latch = 0;
            /* Watching: the arcade's own run of the Beginner race (recipes/inputs/inputs-finish-fast.txt), tick by
             * tick, which upstream's native race reproduces exactly. */
            if (watch && simulated < NM_RACE_SCRIPT_TICKS) {
                const nm_race_script_tick_t *t = &nm_race_script[simulated];
                input.scripted = 1; input.decoded_steer = t->steer; input.accel = t->accel; input.brake = t->brake;
                input.edges = t->edges; input.start = (uint8_t)(t->edges >> 2 & 1);
            }
#ifdef GAME_SAMPLE
            sampler_active = 1;
#endif
            const int r = race_tick(&input);
            ++simulated;
#ifdef GAME_SAMPLE
            sampler_active = 0;
#endif
            if (r == 2) { finished = 1; debugf("GAME finish handoff at tick %llu\n", (unsigned long long)ticks_done); }
            else if (!r) { finished = 1; debugf("GAME simulation stopped at tick %llu\n", (unsigned long long)ticks_done); }
        }
        if (ticks_done < due) ticks_done = due;   /* behind by more than 4: drop the rest */
        {
            uint32_t commands[48];
            for (unsigned i = 0, n = race_sound_commands(commands, 48); i < n; ++i) sound_command(commands[i]);
            sound_update();
        }

#ifdef GAME_PROFILE
        const uint64_t p1 = get_ticks();
#endif
        render_frame_t f;
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        f.overlay = hud_overlay;
#ifdef GAME_NO_HUD
        f.overlay = NULL;
#endif
        f.overlay_arg = NULL;
#ifdef GAME_PROFILE
        const uint64_t p2 = get_ticks();
#endif
        render_begin(&f);
#ifdef GAME_PROFILE
        const uint64_t p3 = get_ticks();
        rspq_wait();
        const uint64_t p4 = get_ticks();
        extern uint64_t race_prof[4];

        if (frames % 20 == 0) {
            debugf("PROFILE race step %lu us, events..pit %lu us, camera pass %lu us (sums since last)\n",
                   (unsigned long)TIMER_MICROS(race_prof[0]), (unsigned long)TIMER_MICROS(race_prof[1]),
                   (unsigned long)TIMER_MICROS(race_prof[2]));
            race_prof[0] = race_prof[1] = race_prof[2] = 0;
        }
        if (frames % 20 == 0)
            debugf("PROFILE %u ticks %lu us (%lu a tick), frame %lu us, submit %lu us, RSP/RDP after %lu us\n", ticked,
                   (unsigned long)TIMER_MICROS(p1 - p0), (unsigned long)(ticked ? TIMER_MICROS(p1 - p0) / ticked : 0),
                   (unsigned long)TIMER_MICROS(p2 - p1), (unsigned long)TIMER_MICROS(p3 - p2),
                   (unsigned long)TIMER_MICROS(p4 - p3));
#endif
        race_status_t s;
        race_status(&s);
        overlay(fps);
        sound_update();
        render_end();

        ++window_frames;
#ifdef GAME_SAMPLE
        if (ticks_done >= GAME_SAMPLE) { static int dumped; if (!dumped++) { sampler_dump(); debugf("SAMPLER END\n"); } }
#endif
        if (TIMER_MICROS(get_ticks() - window_start) >= 2000000) {
            fps = window_frames / (TIMER_MICROS(get_ticks() - window_start) / 1e6f);
#ifdef RENDER_STATS
            {
                extern uint64_t render_stat_time[4];
                debugf("STATS per frame: actors light %lu, colour %lu, submit %lu, waits (display, RSP) %lu us\n",
                       (unsigned long)(TIMER_MICROS(render_stat_time[0]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[1]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[2]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[3]) / window_frames));
                render_stat_time[0] = render_stat_time[1] = render_stat_time[2] = render_stat_time[3] = 0;
            }
#endif
            heap_stats_t heap;
            sys_get_heap_stats(&heap);
            debugf("GAME heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
            debugf("GAME tick %lu: %.1f fps, phase %u, lap %u, rank %u, speed %ld, %u objects, %u cells\n",
                   (unsigned long)s.ticks, fps, s.phase, s.lap, s.rank + 1, (long)s.speed_index, f.object_count,
                   render_cells_drawn());
            window_frames = 0; window_start = get_ticks();
        }
    }
}
