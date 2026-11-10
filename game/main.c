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

static void hud(const race_status_t *s, float fps) {
    char line[96];
    snprintf(line, sizeof line, "LAP %u  POS %u  TIME %lu", s->lap, s->rank + 1,
             (unsigned long)(s->remaining / 58));
    rdpq_text_print(NULL, 1, 16, 20, line);
    snprintf(line, sizeof line, "%.0f fps", fps);
    rdpq_text_print(NULL, 1, 260, 228, line);
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    fpu_ieee_init();
    joypad_init();
    render_init("rom:/course0.scn", "rom:/sky0.sky", "rom:/cars.act");
    rdpq_text_register_font(1, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));
    load_catalog("rom:/cars.cat");
    sound_init();
    if (!race_start("rom:", 0, 0)) {
        debugf("GAME race start failed\n");
        for (;;) {}
    }
    debugf("GAME race started\n");

    static render_object_t objects[RENDER_MAX_OBJECTS];
    const uint64_t start = get_ticks();
    uint64_t ticks_done = 0, window_start = start;
    unsigned frames = 0, window_frames = 0;
    float fps = 0;
    int start_latch = 0, finished = 0;
    for (;; ++frames) {
        race_input_t input = read_pad(&start_latch);
        /* The ticks due by now, at most 4 a frame. */
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        for (unsigned k = 0; k < 4 && ticks_done < due && !finished; ++k, ++ticks_done) {
            input.start = (uint8_t)start_latch; start_latch = 0;
            const int r = race_tick(&input);
            if (r == 2) { finished = 1; debugf("GAME finish handoff at tick %llu\n", (unsigned long long)ticks_done); }
            else if (!r) { finished = 1; debugf("GAME simulation stopped at tick %llu\n", (unsigned long long)ticks_done); }
        }
        if (ticks_done < due) ticks_done = due;   /* behind by more than 4: drop the rest */
        {
            uint32_t commands[48];
            for (unsigned i = 0, n = race_sound_commands(commands, 48); i < n; ++i) sound_command(commands[i]);
            sound_update();
        }

        render_frame_t f;
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        render_begin(&f);
        race_status_t s;
        race_status(&s);
        hud(&s, fps);
        sound_update();
        render_end();

        ++window_frames;
        if (TIMER_MICROS(get_ticks() - window_start) >= 2000000) {
            fps = window_frames / (TIMER_MICROS(get_ticks() - window_start) / 1e6f);
            debugf("GAME tick %lu: %.1f fps, phase %u, lap %u, rank %u, speed %ld, %u objects, %u cells\n",
                   (unsigned long)s.ticks, fps, s.phase, s.lap, s.rank + 1, (long)s.speed_index, f.object_count,
                   render_cells_drawn());
            window_frames = 0; window_start = get_ticks();
        }
    }
}
