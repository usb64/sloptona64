/* sloptona64: Daytona USA on the N64.
 *
 * The game is upstream's native reimplementation of the arcade program
 * (platform/dreamcast-native, bit-exact to the arcade: see racetest/), its
 * assets converted from your ROM set; the renderer is src/render. The
 * arcade's flow: the attract (cinematic, title), START, the course and
 * transmission select, the race, back to the attract.
 *
 * Controls: game/controls.c (the options menu's CHANGE CONTROLS).
 *
 * The arcade ticks its game at 57.5 Hz. Ticks follow real time here: a frame
 * that takes longer to draw is followed by several ticks (up to 4), as the
 * Dreamcast port does. The test switch throttle=1 (game/testopt.h; on in the
 * GAME_DEMO build) drives with the throttle held, for emulator runs without input. */
#include <libdragon.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "fpu_ieee.h"
#include "render.h"
#include "race.h"
#include "sound.h"
#include "reset.h"
#include "rumble.h"
#include "attract_layer.h"
#include "title_screen.h"
#include "select_screen.h"
#include "results_screen.h"
#include "name_screen.h"
#include "save.h"
#include "game_settings.h"
#include "controls.h"
#include "testopt.h"
#include "screen2d.h"
#include "quad3d.h"
#include "audio/music_select.h"
#include "hud_game.h"
#include "profile_dump.h"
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
    /* After the meshes: the windows' tunnel twins, pairs of mesh numbers (big-endian halfwords). */
    const uint8_t *twins = data + 8 + 6 * catalog_count;
    assertf(twins + 4 <= data + size, "%s: no tunnel twins (rebuild cars.act)", name);
    const uint32_t ntwins = (uint32_t)twins[0] << 24 | twins[1] << 16 | twins[2] << 8 | twins[3];
    race_set_tunnel_twins((const uint16_t *)(twins + 4), ntwins);
}

/* L: the report (overlay) on or off, for checks on a console
 * (docs/hardware.md). While it is up, the D-pad's left and right pick one of
 * the toggles and up or down change it: each leaves out or simplifies one
 * cost, so its effect on the frame time shows. */
static int report_on;
static int logging;   /* somebody reads the log: an emulator, or a computer by USB (the test switch usb=1) */
static int no_hud, toggle_at, report_dirty = 1;
static render_options_t options;
/* The picture by settings.resolution, stretched over the whole screen by the video hardware (plan row 81): every screen
 * but the settings', which stays at 320x240. The RDP sets the race's pace, by the pixel: low is 64% of them, high
 * 120%, the arcade's own 248% (an experiment: its speed does not matter). Potato is low, its races with the cuts below. */
static const uint16_t RESOLUTIONS[5][2] = { { 256, 192 }, { 320, 240 }, { 384, 240 }, { 496, 384 }, { 256, 192 } };
enum { POTATO = 4 };
static int potato;   /* this race is drawn as potato: with every cut the picture can take (the author, 23 December) */
static void resolution_room(void) {
    const uint16_t *r = RESOLUTIONS[settings.resolution];
    if (r[0] > 320) render_room(r[0], r[1]); else render_room(320, 240);
}
static void resolution_set(void) {
    resolution_room();
    render_resolution(RESOLUTIONS[settings.resolution][0], RESOLUTIONS[settings.resolution][1]);
}
/* Runtime test switches (game/testopt.h), read at boot: the throttle held (GAME_DEMO's default), the tick to
 * freeze at (0: none). */
static int throttle, freeze_at, test_flow, test_finish, test_pause, test_view;
static const float FAR_STEPS[] = { 0, 400, 250, 1600, 3200 }, NEAR_STEPS[] = { 0, 2, 4, 8 };
static const uint8_t GUARD_STEPS[] = { 0, 4, 8, 15 };
static unsigned far_step, near_step, guard_step;
/* The options, with the potato race's over them: one sky colour, everything fading into it by 300 units and nothing
 * drawn beyond, small faces and rear faces left out, no snowflakes or streaks. */
static void apply_options(void) {
    render_options_t o = options;
    if (settings.unfiltered) o.point_filter = 1;
    if (potato) {
        o.no_sky = o.cull = o.no_fall = 1;
        if (!o.small_tri) o.small_tri = 7;   /* under two of its larger pixels */
        o.fog_from = 110.0f; o.fog_to = 300.0f;
        if (!o.far) o.far = 300.0f;
        o.far_from = 70;
        o.rain_fog = 0;
    }
    render_set_options(&o);
}
enum { TOGGLES = 14 };
static int no_music;
static int no_pass_timing;   /* the passes' timing costs a full sync a pass: off, the frame time is the game's own */

static void toggle_change(int toggle, int delta) {
    switch (toggle) {
    case 0: options.no_scenery ^= 1; break;
    case 1: options.no_objects ^= 1; break;
    case 2: options.no_sky ^= 1; break;
    case 3: no_hud ^= 1; break;
    case 4: options.no_zbuf ^= 1; break;
    case 5: options.point_filter ^= 1; break;
    case 6: far_step = (far_step + 5 + delta) % 5; options.far = FAR_STEPS[far_step]; break;
    case 7: near_step = (near_step + 4 + delta) % 4; options.near = NEAR_STEPS[near_step]; break;
    case 8: options.no_textures ^= 1; break;
    case 9: options.half_screen ^= 1; break;
    case 10: no_music ^= 1; sound_music_enable(!no_music && settings.music < 2); break;
    case 11: guard_step = (guard_step + 4 + delta) % 4; options.guard_band = GUARD_STEPS[guard_step]; break;
    case 13: options.cull ^= 1; break;
    case 12: no_pass_timing ^= 1; options.pass_timing = (uint8_t)(report_on && !no_pass_timing); break;
    }
    apply_options();
    report_dirty = 1;
}

static void toggle_text(int toggle, char *out, size_t n) {
    static const char *const names[] = { "scenery", "cars", "sky", "HUD", "z-buffer", "filter", "far", "near",
                                         "textures", "half screen", "music", "guard band", "pass timing",
                                         "car culling" };
    const char *value;
    char number[16];
    switch (toggle) {
    case 0: value = options.no_scenery ? "OFF" : "on"; break;
    case 1: value = options.no_objects ? "OFF" : "on"; break;
    case 2: value = options.no_sky ? "OFF" : "on"; break;
    case 3: value = no_hud ? "OFF" : "on"; break;
    case 4: value = options.no_zbuf ? "OFF" : "on"; break;
    case 5: value = options.point_filter || settings.unfiltered ? "POINT" : "bilinear"; break;
    case 6: snprintf(number, sizeof number, "%s%.0f", far_step ? "" : "default ", far_step ? FAR_STEPS[far_step] : 800.0f); value = number; break;
    case 7: snprintf(number, sizeof number, "%s%.0f", near_step ? "" : "default ", near_step ? NEAR_STEPS[near_step] : 1.0f); value = number; break;
    case 8: value = options.no_textures ? "OFF" : "on"; break;
    case 9: value = options.half_screen ? "ON (left half)" : "off"; break;
    case 10: value = no_music ? "OFF" : "on"; break;
    case 11: snprintf(number, sizeof number, "%s%u", guard_step ? "" : "default ", guard_step ? GUARD_STEPS[guard_step] : 2u); value = number; break;
    case 12: value = no_pass_timing ? "OFF" : "on"; break;
    default: value = options.cull ? "ON" : "off"; break;
    }
    snprintf(out, n, "< %s: %s >  (D-pad)", names[toggle], value);
}

/* The free camera (R in a race): turned about the player's car from the arcade's own camera, which keeps
 * running under it, so R again returns to it exactly. Presentation only: the race never sees it. */
static struct { int on; float yaw, pitch, zoom; uint64_t last, note; } freecam;

/* racing: the race is under way (phase 22, not watched): the pad's actions (game/controls.h) are what the settings say, among
 * them the pause (*pause) and the arcade's START (the recovery after a crash, the slot machine's reels; held, the CONDITION
 * panel's zoom). Otherwise START is the arcade's, as on the cabinet. While the report is up it has the D-pad. */
static int spectating;   /* this race is spectator mode's */
static int two;          /* this race is multiplayer's: two drivers, a half of the picture each */
/* What a pad drives: the wheel, the pedals, the gears, the view buttons. */
static race_input_t read_driving(const controls_read_t *c) {
    race_input_t r = { 0 };
    r.stick = settings.mirror ? -c->steer : c->steer;   /* the wheel is not mirrored, the course is */
    r.accel = c->held & ACT(ACT_ACCEL) || throttle ? 255 : 0;
    r.brake = c->held & ACT(ACT_BRAKE) ? 255 : 0;
    r.shift = (int8_t)(c->pressed & ACT(ACT_GEAR_UP) ? 1 : c->pressed & ACT(ACT_GEAR_DOWN) ? -1 : 0);
    /* The view buttons as the arcade holds them (upstream include/race_view.h, 53e120): VR1..VR3 bits 5..7, VR4 bit
     * 16, START bit 4 (held: the views do not change, the CONDITION panel zooms). */
    r.views = (c->held & ACT(ACT_VIEW1) ? 1u << 5 : 0) | (c->held & ACT(ACT_VIEW2) ? 1u << 6 : 0) |
              (c->held & ACT(ACT_VIEW3) ? 1u << 7 : 0) | (c->held & ACT(ACT_VIEW4) ? 1u << 16 : 0);
    return r;
}
static race_input_t read_pad(int *start_latch, int racing, int *pause) {
    game_poll();
    const joypad_inputs_t in = joypad_get_inputs(JOYPAD_PORT_1);
    const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    const controls_read_t c = controls_read(0, report_on);
    race_input_t r = read_driving(&c);
    if (c.pressed & ACT(ACT_DEBUG) && settings.debug && !freecam.on) {   /* with the free camera on, held it is its zoom */
        report_on = !report_on; report_dirty = 1;
        options.pass_timing = (uint8_t)(report_on && !no_pass_timing);
        apply_options();
    }
    else if (!racing && pressed.start) *start_latch = 1;
    if (racing && c.pressed & ACT(ACT_PAUSE)) *pause = 1;
    if (racing && c.pressed & ACT(ACT_START)) *start_latch = 1;
    const int arcade_start_held = racing ? (c.held & ACT(ACT_START)) != 0 : in.btn.start;
    if (report_on) {
        if (pressed.d_left) { toggle_at = (toggle_at + TOGGLES - 1) % TOGGLES; report_dirty = 1; }
        if (pressed.d_right) { toggle_at = (toggle_at + 1) % TOGGLES; report_dirty = 1; }
        if (pressed.d_up) toggle_change(toggle_at, 1);
        if (pressed.d_down) toggle_change(toggle_at, -1);
    }
    /* The free camera on or off. While on, the view buttons (the C ones) are its own: VIEW1 and VIEW3 turn it about the car,
     * VIEW2 and VIEW4 tilt it, and with DEBUG held zoom. */
    const uint64_t now = get_ticks();
    const float dt = freecam.last ? fminf(TIMER_MICROS_LL(now - freecam.last) / 1e6f, 0.1f) : 0.0f;
    freecam.last = now;
    if (c.pressed & ACT(ACT_FREECAM) && !two) freecam = (typeof(freecam)){ .on = !freecam.on, .last = now, .note = now };   /* note: shown 1.5 s */
    if (freecam.on) {
        const float turn = (settings.mirror ? -1.8f : 1.8f) * dt, tilt = 1.0f * dt, zoom = 30.0f * dt;   /* radians and units a second */
        if (c.held & ACT(ACT_VIEW1)) freecam.yaw -= turn;
        if (c.held & ACT(ACT_VIEW3)) freecam.yaw += turn;
        const int by = (c.held & ACT(ACT_VIEW2) ? 1 : 0) - (c.held & ACT(ACT_VIEW4) ? 1 : 0);
        if (c.held & ACT(ACT_DEBUG)) freecam.zoom -= by * zoom;
        else freecam.pitch += by * tilt;
        freecam.pitch = fminf(fmaxf(freecam.pitch, -0.1f), 0.9f);   /* from just under the arcade's height to high above */
        freecam.zoom = fminf(freecam.zoom, 60.0f);
    }
    if (freecam.on) r.views = 0;
    r.views |= arcade_start_held ? 1u << 4 : 0;
    if (spectating) {
        /* Spectator mode: the D-pad's left and right to the car behind or ahead of the one shown; another than the player's
         * with the free camera only (it has no views of its own: R sets the camera back behind it). */
        const int by = !racing || report_on ? 0 : pressed.d_right ? 1 : pressed.d_left ? -1 : 0;
        const unsigned from = race_watched();
        if (by) race_watch(by);
        const unsigned to = race_watched();
        if (to != from || (to && !freecam.on)) freecam = (typeof(freecam)){ .on = to != 0, .last = now, .note = by ? now : 0 };
        r.views &= ~(1u << 4);
        *start_latch = 0;
    }
    if (test_view) r.views |= test_view < 32 ? 1u << test_view : (unsigned)test_view;   /* checks without a pad: that view button held (5..7: VR1..VR3, 16: VR4), or a mask */
    return r;
}
/* The second driver's: the pause and the arcade's START are the first's or theirs. */
static race_input_t read_second_pad(int *start_latch, int racing, int *pause) {
    const controls_read_t c = controls_read(1, 0);
    if (!racing && joypad_get_buttons_pressed(JOYPAD_PORT_2).start) *start_latch = 1;
    if (racing && c.pressed & ACT(ACT_PAUSE)) *pause = 1;
    if (racing && c.pressed & ACT(ACT_START)) *start_latch = 1;
    return read_driving(&c);
}

/* The finish's GOAL (the arcade's four letters, game/quad3d.c), over the HUD, about the race view's centre. */
static screen2d_t finish_art;
static void hud_overlay(void *arg) {
    const render_frame_t *f = arg;
    hud_draw(f->half);   /* the HUD, the GOAL: at the picture's size */
    float poses[4][12];
    if (f->half == 2) race_seat(1);
    const int goal = finish_art.file && race_finish(poses);
    if (f->half == 2) race_seat(0);
    if (goal) {
        quad3d_mode();
        for (unsigned part = 0; part < 4; ++part) {
            const screen2d_part_t *letter = screen2d_part(&finish_art, part);
            if (letter) quad3d_draw(&letter->image, poses[part], 248.0f, 512.0f - f->centre_y, 255, f->half);
        }
    }
    if (freecam.note && TIMER_MICROS_LL(get_ticks() - freecam.note) < 1500000)
        attract_layer_text(freecam.on ? "FREE CAMERA ON" : "FREE CAMERA OFF", 16);   /* under the HUD, clear of the car */
}

/* The frame's numbers, averaged over the last two seconds (main). */
typedef struct {
    float fps, frame_ms, worst_ms, dropped_per_s;
    float sim_ms, draw_ms, wait_ms;             /* CPU: simulation, render submission, waiting for the RCP */
    float sound_ms, report_ms, flip_ms;         /* CPU: sound, this report, showing the frame */
    unsigned sound_gap_ms;                      /* the longest time between the sound's refills (sound_gap_ms) */
    float list_ms, part_ms[4];                  /* draw's parts: the frame's objects listed (race_frame); render_counts */
    float rdp_clock_ms, rdp_busy_ms, rdp_pipe_ms, rdp_tmem_ms;
    float pass_ms[RENDER_PASSES];               /* the RDP per pass (render_pass_times) */
    unsigned chunks, static_tris, objects, cells_drawn, cell_loads;
    uint32_t heap_free;                         /* sys_get_heap_stats walks the heap: once per report */
    uint32_t heap_low, heap_block;              /* the least heap_free seen; the largest block malloc gives now */
    unsigned skipped;                           /* cells and objects left out for lack of memory, since the last report */
} report_t;

/* The stack's high-water mark: the part of it not in use at the start is painted, and how far the paint has been
 * overwritten is read for the report. libdragon's stack is the top 64 KiB of RAM (STACK_SIZE, system.c), which the
 * heap never reaches. */
enum { STACK_BYTES = 0x10000, STACK_PAINT = 0x5ac0ffee };
static uint32_t *stack_floor(void) { return (uint32_t *)(0x80000000u + (uint32_t)get_memory_size() - STACK_BYTES); }
static void stack_paint(void) {
    uint32_t *const base = stack_floor(), *const sp = __builtin_frame_address(0);
    if (sp < base || sp > base + STACK_BYTES / 4) return;   /* not where expected: nothing painted, reads as all used */
    for (uint32_t *p = base; p < sp - 64; ++p) *p = STACK_PAINT;
}
static unsigned stack_used(void) {
    const uint32_t *const base = stack_floor();
    unsigned clean = 0;
    while (clean < STACK_BYTES / 4 && base[clean] == STACK_PAINT) ++clean;
    return STACK_BYTES - clean * 4;
}

/* The RDP's own counters (DPC_CLOCK, DPC_BUFBUSY, DPC_PIPEBUSY, DPC_TMEM:
 * 24-bit cycle counts at 62.5 MHz), read and cleared once a frame. */
#define DPC_COUNTERS ((volatile uint32_t *)0xA4100010)
#define DPC_STATUS_REG (*(volatile uint32_t *)0xA410000C)
static void rdp_counters(uint32_t out[4]) {
    for (int i = 0; i < 4; ++i) out[i] = DPC_COUNTERS[i] & 0xFFFFFF;
    DPC_STATUS_REG = 0x40 | 0x80 | 0x100 | 0x200;   /* clear the TMEM, pipe, command and clock counters */
}

/* The report, inside the title-safe area (16 pixels from the sides, 12 from
 * top and bottom). Printing it costs the CPU some 18 ms, so it is printed
 * into its own surface when its numbers change (report_print, before the
 * frame) and only copied onto each frame (overlay). */
enum { REPORT_X = 16, REPORT_Y = 88, REPORT_W = 288, REPORT_H = 140 };
static surface_t report_surface;

static void report_print(const report_t *r) {
    if (!report_surface.buffer) report_surface = surface_alloc(FMT_RGBA16, REPORT_W, REPORT_H);
    uint32_t cell_bytes;
    const unsigned resident = render_cells_resident(&cell_bytes);
    const fpu_ieee_stats_t fpu = fpu_ieee_stats();
    rdpq_attach_clear(&report_surface, NULL);
    char line[64];
    int y = 10;
#ifdef GAME_SAMPLE
    {   /* once the profile is taken it is the report */
        char lines[12][SAMPLER_LINE];
        const unsigned n = sampler_lines(lines, 12);
        for (unsigned i = 0; i < n; ++i, y += 11) rdpq_text_print(NULL, 1, 4, y, lines[i]);
        if (n) { rdpq_detach(); report_dirty = 0; return; }
    }
#endif
#define LINE(...) do { snprintf(line, sizeof line, __VA_ARGS__); rdpq_text_print(NULL, 1, 4, y, line); y += 11; } while (0)
    LINE("frame %.1f ms (worst %.1f), %.0f fps", r->frame_ms, r->worst_ms, r->fps);
    LINE("CPU: sim %.1f, draw %.1f, waiting %.1f ms", r->sim_ms, r->draw_ms, r->wait_ms);
    LINE("CPU: snd %.1f dry %u gap %u, rep %.1f, flip %.1f ms", r->sound_ms, sound_underruns, r->sound_gap_ms,
         r->report_ms, r->flip_ms);   /* gap: the longest ms between the sound's refills (dry past about 160) */
    LINE("draw: list %.1f sky %.1f scn %.1f car %.1f HUD %.1f", r->list_ms, r->part_ms[0], r->part_ms[1],
         r->part_ms[2], r->part_ms[3]);
    LINE("RDP: busy %.1f pipe %.1f tmem %.1f / %.1f ms", r->rdp_busy_ms, r->rdp_pipe_ms, r->rdp_tmem_ms,
         r->rdp_clock_ms);
    LINE("RDP passes: sky %.1f, scenery %.1f, cars %.1f,", r->pass_ms[0], r->pass_ms[1], r->pass_ms[2]);
    LINE("  HUD/specular %.1f, end %.1f ms", r->pass_ms[3], r->pass_ms[4]);
    LINE("tris %u in %u chunks, %u objects", r->static_tris, r->chunks, r->objects);
    LINE("ticks dropped %.1f/s, FPU emulated %lu", r->dropped_per_s, (unsigned long)fpu.emulated);
    LINE("heap free %lu KiB, cells %u kept %lu KiB, %u loads", (unsigned long)(r->heap_free / 1024), resident,
         (unsigned long)(cell_bytes / 1024), r->cell_loads);
    LINE("low %lu block %lu KiB, stack %u, skipped %u", (unsigned long)(r->heap_low / 1024),
         (unsigned long)(r->heap_block / 1024), stack_used(), r->skipped);
    toggle_text(toggle_at, line, sizeof line);
    rdpq_text_print(NULL, 1, 4, y + 4, line);
#undef LINE
    rdpq_detach();
    report_dirty = 0;
}

static void overlay(const report_t *r) {
    (void)r;
    if (report_on) {
        screen2d_mode(0);
        screen2d_blit(&report_surface, REPORT_X, REPORT_Y, 0, 0, REPORT_W, REPORT_H);
    }
    /* Without the report nothing: the fps is in its first line (L). */
}

/* The benchmark's recorder (run_benchmark): each course's report windows, two seconds each, from the green light on. */
enum { RECORDER_WINDOWS = 90 };
static const uint8_t RECORDER_LAPS[3] = { 3, 1, 1 };   /* Beginner's are short */
static struct {
    int on;
    unsigned course, count[3], skipped;
    uint32_t lap_at, heap_low;
    race_status_t now;
    struct { float frame, rdp, cpu, sim, sound, dropped; uint16_t objects; uint8_t lap, second; } (*w)[RECORDER_WINDOWS];   /* a course each */
} recorder;
static int recorder_done(void) {
    const race_status_t *s = &recorder.now;
    const int seconds = testopt("benchmark", 0);
    if (seconds > 1) return s->ticks > seconds * TICK_HZ;
    return s->phase == 22 && s->lap < 100 && s->lap >= RECORDER_LAPS[recorder.course];   /* 255: not over the line yet */
}
static void recorder_note(const report_t *r) {
    const unsigned c = recorder.course, n = recorder.count[c];
    recorder.skipped += r->skipped;
    if (!recorder.heap_low || r->heap_low < recorder.heap_low) recorder.heap_low = r->heap_low;
    if (recorder.now.phase != 22 || n >= RECORDER_WINDOWS) return;
    recorder.w[c][n] = (typeof(recorder.w[c][n])){ r->frame_ms, r->rdp_busy_ms, r->sim_ms + r->draw_ms + r->sound_ms, r->sim_ms,
        r->sound_ms, r->dropped_per_s, (uint16_t)r->objects, (uint8_t)(recorder.now.lap < 100 ? recorder.now.lap + 1 : 1),
        (uint8_t)((recorder.now.ticks - recorder.lap_at) / TICK_HZ) };
    recorder.count[c] = n + 1;
}
#ifndef GAME_BUILD
#define GAME_BUILD "?"
#endif
static void recorder_draw(unsigned dry) {
    static const char *const names[3] = { "Beginner", "Expert", "Advanced" }, *const weathers[] = { "clear", "night", "snow", "rain", "autumn" };
    static const uint8_t order[3] = { 0, 2, 1 };
    char line[64];
    int y = 20;
#define LINE(...) do { snprintf(line, sizeof line, __VA_ARGS__); rdpq_text_print(NULL, 1, 18, y, line); y += 10; } while (0)
    rdpq_set_mode_fill(RGBA32(0, 0, 32, 255));
    rdpq_fill_rectangle(0, 0, 320, 240);
    LINE("BENCHMARK %s  %ux%u %s%s%s", GAME_BUILD, RESOLUTIONS[settings.resolution][0], RESOLUTIONS[settings.resolution][1],
         weathers[settings.weather], settings.resolution == POTATO ? " potato" : "", settings.superspeed ? " superspeed" : "");
    LINE("ms a frame  fps  low  RDP  CPU  sim  snd obj");
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned c = order[i], n = recorder.count[c];
        float s[6] = { 0 }, worst = 0, frames = 0;
        for (unsigned k = 0; k < n; ++k) {
            const typeof(recorder.w[0][0]) *w = &recorder.w[c][k];
            const float f = 1.0f / w->frame;   /* a window's frames, up to its length: the same for all */
            frames += f;
            s[0] += w->rdp * f; s[1] += w->cpu * f; s[2] += w->sim * f; s[3] += w->sound * f; s[4] += w->objects * f;
            if (w->frame > worst) worst = w->frame;
        }
        if (!n) { LINE("%-10s -", names[c]); continue; }
        LINE("%-10s %4.1f %4.1f %4.1f %4.1f %4.1f %4.1f %3.0f", names[c], 1000 * frames / n, 1000 / worst, s[0] / frames, s[1] / frames,
             s[2] / frames, s[3] / frames, s[4] / frames);
    }
    LINE("Slowest two seconds:");
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned c = order[i], n = recorder.count[c];
        int first = -1;
        for (int pick = 0; pick < 2; ++pick) {   /* the second at least ten seconds from the first */
            int at = -1;
            for (int k = 0; k < (int)n; ++k)
                if ((first < 0 || k < first - 4 || k > first + 4) && (at < 0 || recorder.w[c][k].frame > recorder.w[c][at].frame)) at = k;
            if (at < 0) break;
            const typeof(recorder.w[0][0]) *w = &recorder.w[c][at];
            LINE("%-8s lap %u, %3u s: %4.1f R%4.1f C%4.1f o%u", names[c], w->lap, w->second, 1000 / w->frame, w->rdp, w->cpu, w->objects);
            first = at;
        }
    }
    float dropped = 0;
    for (unsigned c = 0; c < 3; ++c) for (unsigned k = 0; k < recorder.count[c]; ++k) dropped += recorder.w[c][k].dropped * 2;
    LINE("mem low %lu KB, skipped %u, dry %u, dropped %.0f", (unsigned long)(recorder.heap_low / 1024), recorder.skipped, dry, dropped);
    /* fps, a bar a window: blue where the RDP takes longer than the CPU, orange where the CPU does; lines at 20 and 30. */
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned c = order[i];
        const int base = 168 + 26 * (int)i;
        rdpq_text_printn(NULL, 1, 18, base - 6, names[c], 1);
        rdpq_set_mode_fill(RGBA32(255, 255, 255, 255));
        for (unsigned k = 0; k < recorder.count[c]; ++k) {
            const typeof(recorder.w[0][0]) *w = &recorder.w[c][k];
            const float fps = fminf(1000 / w->frame, 48);
            rdpq_set_fill_color(w->rdp > w->cpu ? RGBA32(80, 150, 255, 255) : RGBA32(255, 150, 40, 255));
            rdpq_fill_rectangle(30 + 3 * k, base - (int)(fps / 2), 32 + 3 * k, base);
        }
        rdpq_set_fill_color(RGBA32(160, 160, 160, 255));
        rdpq_fill_rectangle(30, base - 10, 300, base - 9);
        rdpq_fill_rectangle(30, base - 15, 300, base - 14);
    }
    y = 230;
    LINE("fps: blue RDP, orange CPU is the limit.  START");
#undef LINE
}

/* The setting FPS COUNTER: over the frame just begun, the frames of the last second (none after a load, until known). */
static void fps_draw(void) {
    static uint64_t since, last;
    static unsigned frames;
    static char text[12];
    if (!settings.fps || !attract_layer_load()) return;
    const uint64_t now = get_ticks();
    if (now - last > TICKS_PER_SECOND / 2) { since = now; frames = 0; text[0] = 0; }
    else if (++frames, now - since >= TICKS_PER_SECOND) {
        snprintf(text, sizeof text, "%.0f FPS", frames * (double)TICKS_PER_SECOND / (now - since));
        since = now; frames = 0;
    }
    last = now;
    attract_layer_corner(text, two);   /* multiplayer: the speed is on the left */
}

static render_object_t objects[RENDER_MAX_OBJECTS];

/* The rain's loop for the frame just drawn: quiet under cover, none where the rain is off (the results). */
static void rain_sound(void) {
    static int was = -1;
    const int how = render_fall() == RENDER_FALL_OFF ? SOUND_RAIN_OFF : render_sheltered() ? SOUND_RAIN_COVERED : SOUND_RAIN_OPEN;
    if (how != was) debugf("GAME rain %s\n", (was = how) == SOUND_RAIN_OPEN ? "open" : how ? "under cover" : "off");
    sound_rain(how);
}

static results_t race_results[2];   /* each driver's, over the race */
static void results_overlay(void *arg) {
    const unsigned half = ((const render_frame_t *)arg)->half;
    results_draw(&race_results[half == 2], half);
}

/* The victory lap, before that screen (upstream's phase 28 up to its photo): the field on the course raced, under the
 * arcade's cameras, with the banner; START skips it. On the race's packs, cells and cars. */
static void run_victory(void) {
    uint32_t commands[2];
    race_podium_commands(commands);
    for (unsigned i = 0; i < 2; ++i) sound_command(commands[i]);
    if (!race_victory_start()) { debugf("GAME victory lap refused\n"); return; }
    podium_banner_load();
    render_set_fall(RENDER_FALL);
    debugf("GAME victory lap\n");
    const uint64_t start = get_ticks();
    uint64_t ticked = 0;
    int on = 1;
    while (on) {
        game_poll();
        if (joypad_get_buttons_pressed(JOYPAD_PORT_1).start) break;
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        for (unsigned k = 0; on && k < 4 && ticked < due; ++k, ++ticked) {
            if (ticked >= VICTORY_TICKS) on = 0;
            else if (!race_victory_tick()) { debugf("GAME victory lap rejected at tick %lu\n", (unsigned long)ticked); on = 0; }
        }
        if (on && ticked < due) ticked = due;   /* behind by more than 4: the rest dropped, as the race's */
        render_frame_t f = { 0 };
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        sound_update();
        render_begin(&f);
        if (settings.weather == RENDER_RAIN) rain_sound();
        podium_banner_draw((int32_t)ticked);   /* direct, as the attract's layer */
        fps_draw();
        render_end();
        sound_update();
    }
    podium_banner_free();
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("GAME victory lap over at tick %lu; heap %d KiB used of %d\n", (unsigned long)ticked, heap.used / 1024, heap.total / 1024);
}

/* The results' art (about 1 MB: not held through the race), into what the cells and cars out of view leave. */
static int load_results_art(void) {
    render_trim(0);
    if (results_art_load()) return 1;
    /* Expert's heap can be too full and broken up for it (ares, 18 December): everything the scene holds freed, the art
     * read first, the scene behind it read again into what is left. */
    render_trim(1);
    return results_art_load();
}

/* After a top-three finish: the podium's screen, then the results on its background (2D frames). */
static void run_podium(const race_result_t *rr) {
    podium_screen_t podium;
    results_t res;
    podium_screen_start(&podium);
    debugf("GAME podium\n");
    uint64_t start = get_ticks(), done = 0;
    int results = 0;
    for (;;) {
        game_poll();
        const int start_held = joypad_get_buttons_held(JOYPAD_PORT_1).start;
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        for (unsigned k = 0; k < 4 && done < due; ++k, ++done) {
            if (!results && !podium_screen_tick(&podium)) {
                results = 1;
                results_start(&res, rr->rank, rr->clock, rr->best, 1);
            } else if (results && !results_tick(&res, start_held)) {
                return;
            }
        }
        if (done < due) done = due;
        render_begin_2d();
        if (results) results_draw(&res, 0); else podium_screen_draw(&podium);
        render_end();
        sound_update();
    }
}

/* One race on `course` (watch: the arcade's own run, replayed), from its start to a few seconds after
 * its finish handoff (the finish, or the time running out). */
#define RACE_TAIL_US 6000000

/* The free camera over a race frame: D, the turn (yaw about the view's vertical, then pitch about its
 * horizontal) about the car's point in view space q, then the zoom along the view axis, applied to the view and
 * to every object (their matrices are already in view space). Every cell is named; the renderer loads only
 * those in view. shortcut: the sky turns with the yaw but not the pitch, so it is off at steep tilts; upgrade
 * by shifting its vertical scroll with the pitch. */
/* D(x) = R x + t applied to the view and every object (their matrices are in view space), the sky turned by yaw (the
 * turn about the world's vertical), every cell named: the renderer loads only those in view. */
static void rigid_apply(render_frame_t *f, const float R[3][3], const float t[3], float yaw) {
    static const uint32_t all_cells[8] = { ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u };
    float *mats[RENDER_MAX_OBJECTS + 1];
    unsigned n = 0;
    mats[n++] = f->view;
    for (unsigned i = 0; i < f->object_count && n < RENDER_MAX_OBJECTS + 1; ++i) mats[n++] = objects[i].matrix;
    for (unsigned i = 0; i < n; ++i) {
        float *M = mats[i], out[12];
        for (int j = 0; j < 4; ++j)
            for (int a = 0; a < 3; ++a)
                out[3 * j + a] = R[a][0] * M[3 * j] + R[a][1] * M[3 * j + 1] + R[a][2] * M[3 * j + 2] + (j == 3 ? t[a] : 0.0f);
        memcpy(M, out, sizeof out);
    }
    if (f->pool_count) race_frame_lights(f);   /* night's lights, from the new view */
    f->sky_heading5 = (uint16_t)((f->sky_heading5 + (int)(yaw * 2048.0f / 6.2831853f)) & 2047);
    f->far_cells = f->cells;    /* the race's own view, as far as ever; the rest near (it lagged: the author, 21 December) */
    f->cells = all_cells;
    f->ahead_cells = NULL;
    f->frustum_cells = f->all_depth = 1;
}

static void orbit_apply(render_frame_t *f, float yaw, float pitch, float zoom_to) {
    float p[3];
    if (!race_player_point(p)) return;
    const float *V = f->view;
    float q[3];
    for (int a = 0; a < 3; ++a) q[a] = V[a] * p[0] + V[3 + a] * p[1] + V[6 + a] * p[2] + V[9 + a];
    const float zoom = fmaxf(zoom_to, 3.0f - q[2]);   /* never inside the car */
    /* The turn is about the world's vertical, not the view's (the arcade's camera looks down at the car: turning
     * about its own y would roll the horizon): the world axis nearest the view's y, in view space. */
    int up = 0;
    for (int j = 1; j < 3; ++j) if (fabsf(V[3 * j + 1]) > fabsf(V[3 * up + 1])) up = j;
    float u[3] = { V[3 * up], V[3 * up + 1], V[3 * up + 2] };
    const float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int a = 0; a < 3; ++a) u[a] /= ul;
    const float c = cosf(yaw), s = sinf(yaw), k = 1.0f - c;
    const float Y[3][3] = {   /* Rodrigues: the turn by yaw about u */
        { c + u[0] * u[0] * k, u[0] * u[1] * k - u[2] * s, u[0] * u[2] * k + u[1] * s },
        { u[1] * u[0] * k + u[2] * s, c + u[1] * u[1] * k, u[1] * u[2] * k - u[0] * s },
        { u[2] * u[0] * k - u[1] * s, u[2] * u[1] * k + u[0] * s, c + u[2] * u[2] * k } };
    /* Then the tilt about the view's x. Its y points down the screen: a positive pitch (the camera raised)
     * turns the scene the other way. */
    const float cp = cosf(-pitch), sp = sinf(-pitch);
    const float X[3][3] = { { 1, 0, 0 }, { 0, cp, -sp }, { 0, sp, cp } };
    float R[3][3];
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) R[a][b] = X[a][0] * Y[0][b] + X[a][1] * Y[1][b] + X[a][2] * Y[2][b];
    float t[3];   /* D(x) = R x + t */
    for (int a = 0; a < 3; ++a) t[a] = q[a] - (R[a][0] * q[0] + R[a][1] * q[1] + R[a][2] * q[2]) + (a == 2 ? zoom : 0.0f);
    rigid_apply(f, R, t, yaw);
}
static void freecam_apply(render_frame_t *f) {
    if (freecam.on) orbit_apply(f, freecam.yaw, freecam.pitch, freecam.zoom);
}

/* The pause (START during the race): the last tick's frame drawn again, dimmed, with PAUSE in the arcade's
 * characters; no ticks, the race's sound held under a drum loop, the rumble off. START again resumes (L still shows the report,
 * which reads only on the next race frame). Returns the time paused, in ticks of get_ticks(). */
/* The race as it stands, into a new frame (render_end follows): the picture, or each driver's half. */
static uint64_t draw_race(void (*overlay)(void *)) {
    uint64_t listing = 0;
    for (int seat = 0; seat <= two; ++seat) {
        const uint64_t t0 = get_ticks();
        render_frame_t f = { 0 };
        if (seat) race_seat(1);
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        if (seat) race_seat(0);   /* before render_begin: its waits run ticks */
        freecam_apply(&f);
        listing += get_ticks() - t0;
        if (two) f.half = (uint8_t)(seat + 1);
        f.overlay = overlay; f.overlay_arg = &f;
        render_begin(&f);
    }
    if (two) {   /* a line between the halves */
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
        rdpq_fill_rectangle(0, screen2d_y(119), display_get_width(), screen2d_y(121));
    }
    return listing;
}

/* The CPU at work while the RDP draws: render_begin's waits (for the RDP to finish an older frame, for a free
 * framebuffer) run the race's ticks already due through overlap_tick, by the loop's own tick code, at most 4 a frame
 * with the loop's. A tick that ends the race is left (pending) for the loop, which handles the finish. Off where
 * a test build counts the ticks itself. */
#if defined(GAME_SIM_BENCH) || defined(GAME_SAMPLE)
#define RACE_OVERLAP 0
#else
#define RACE_OVERLAP 1
#endif
static struct {
    int on, watch, pending;    /* pending: a tick's result other than 1 (0 as -1), for the loop */
    race_input_t input[2];     /* the frame's pads, their START and shift already taken by the loop's ticks */
    const uint64_t *start;
    uint64_t *ticks_done;
    uint32_t *simulated;
    unsigned frame_ticks;      /* ticks this frame, the loop's and the waits' */
    uint64_t work;             /* the waits' time spent ticking, this frame */
} overlap;

/* Watching: the recorded Beginner race (tools/native/watch_race.txt), read when it is asked for. edges: the accelerator's and the
 * brake's first tick down (nm_controls_t), 4 START. */
typedef struct { int8_t steer; uint8_t accel, brake, edges; } script_tick_t;
static script_tick_t *script;
static uint32_t script_ticks;
static void script_load(void) {
    int size;
    if (script) return;
    script = asset_load("rom:/watch.scr", &size);
    script_ticks = (uint32_t)size / sizeof *script;
}

/* One race tick (the loop's and the waits'): watching, the arcade's own inputs for it. */
static uint64_t tick_sound, idle_sound;   /* the sound's part of the ticks and of the waits (the benchmark's) */
static int race_loop_tick(race_input_t *input, int watch, uint32_t *simulated) {
    if (watch && *simulated < script_ticks) {
        const script_tick_t *t = &script[*simulated];
        input->scripted = 1; input->decoded_steer = t->steer; input->accel = t->accel; input->brake = t->brake;
        input->edges = t->edges; input->start = (uint8_t)(t->edges >> 2 & 1);
    }
    const int r = race_tick(input);
    const uint64_t t0 = get_ticks();
    sound_top_up();   /* a busy stretch's ticks are up to 10 ms each: the music kept fed between them */
    tick_sound += get_ticks() - t0;
    input[0].shift = input[1].shift = 0;   /* a press shifts once, on the frame's first tick */
    ++*simulated;
    return r;
}

static void overlap_idle(void) {
    const uint64_t t0 = get_ticks();
    sound_idle();
    idle_sound += get_ticks() - t0;
}

static void overlap_tick(void) {
#ifdef GAME_TRACE
    overlap_idle(); return;
#endif
    if (!overlap.on || overlap.pending || overlap.frame_ticks >= 4) { overlap_idle(); return; }
    uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - *overlap.start) * TICK_HZ / 1e6);
    if (freeze_at && due > (uint64_t)freeze_at) due = (uint64_t)freeze_at;
    if (*overlap.ticks_done >= due) { overlap_idle(); return; }
    const uint64_t t0 = get_ticks();
    const int r = race_loop_tick(overlap.input, overlap.watch, overlap.simulated);
    ++*overlap.ticks_done; ++overlap.frame_ticks;
    if (r != 1) { overlap.pending = r ? r : -1; overlap.on = 0; }
    overlap.work += get_ticks() - t0;
}

static void pause_overlay(void *arg) {
    (void)arg;
    screen2d_darken(144);
}
static uint64_t run_pause(int course) {
    const uint64_t t0 = get_ticks();
    debugf("GAME paused\n");
    game_rumble_stop();
    sound_pause(1);
    const int fall = render_fall(), ticks_on = overlap.on;
    overlap.on = 0;   /* no tick in the renderer's waits: the picture stands still */
    if (fall == RENDER_FALL) render_set_fall(RENDER_FALL_HELD);
    if (test_pause) attract_layer_load();   /* settings=0 skips the screen that loads PAUSE's characters */
    for (;;) {
        game_poll();
        if (joypad_get_buttons_pressed(JOYPAD_PORT_1).start || (two && joypad_get_buttons_pressed(JOYPAD_PORT_2).start) ||
            controls_read(0, 0).pressed & ACT(ACT_PAUSE) || (two && controls_read(1, 0).pressed & ACT(ACT_PAUSE))) break;
        if (test_pause) {
            static unsigned shown;
            if (TIMER_MICROS(get_ticks() - t0) > 3000000) break;
            if (++shown == 10) debugf("GAME pause shown\n");
        }
        draw_race(pause_overlay);
        attract_layer_text("PAUSE", 22);   /* direct, as the attract's layer */
        render_end();
        sound_top_up();   /* the drum loop (sound_pause) */
    }
    sound_pause(0);
    render_set_fall(fall);
    overlap.on = ticks_on;
    debugf("GAME resumed\n");
    return get_ticks() - t0;
}
/* While a race loads (no frame, no game_poll): the pad at every vblank, so that a tap counts too. Any C button: Pounding
 * Pavement (from the transmission screen on, select_run); Z+START: the reset, at the load's next pause. */
static volatile int reset_wanted;
static int reset_test;   /* a check without a pad: Z+START after so many polls (reset=N), or as a race loads (-1) */
static void loading_pad(void *arg) {
    joypad_poll();
    const joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
    if (held.c_left || held.c_up || held.c_right || held.c_down) race_set_music(3);
    if (reset_test < 0 || (held.z && joypad_get_buttons_pressed(JOYPAD_PORT_1).start)) reset_wanted = 1;
}

/* The potato race's cuts on or off: before the course and the cars load, and after them. */
static void potato_set(int on) {
    potato = on;
    race_set_potato(on);
    render_set_small_textures(on || testopt("small_tex", 0));
    apply_options();
}

static void run_race(int course, int watch, const unsigned transmission[2], unsigned music) {
    const unsigned weather = settings.weather;
    race_set_music(music);
    vi_install_vblank_handler(loading_pad, NULL);
    /* The last course out first: the cars' faces (470 KiB) and tables need large blocks, which the old course's
     * cells, still loaded while the old cars were freed, left too fragmented (ares: the third race in a row
     * crashed in load_actors on a failed malloc in four runs of five; five in a row since). */
    render_course(NULL, NULL);
    render_actors(NULL);
    /* And what a race leaves in the middle of the heap, 800 KiB in small pieces (ares: Expert, whose largest file takes 598 KiB
     * in one, had no room after a race on Advanced). */
    sound_trim();
    two = !watch && settings.multiplayer;
    if (watch) script_load();
    hud_resolution(display_get_width(), display_get_height(), two);
    render_set_weather(weather);   /* before the cars and the course load: their colours are made then */
    render_set_mirror(settings.mirror);
    potato_set(settings.resolution == POTATO);
    race_set_lights(weather == RENDER_NIGHT && !potato);
    sound_music_echo(weather == RENDER_NIGHT && !potato);
    sound_rain(weather == RENDER_RAIN);
    render_actors("rom:/cars.act");
    {
        char scene[32], sky[32];
        snprintf(scene, sizeof scene, "rom:/course%d.scn", course);
        snprintf(sky, sizeof sky, "rom:/sky%d.sky", course);
        render_course(scene, sky);
        options.pass_timing = (uint8_t)(report_on && !no_pass_timing);
        apply_options();
    }
    race_set_multiplayer(two, transmission[1]);
    race_set_near_cars(two ? 3 : (unsigned)testopt("near_cars", 6));   /* a half's cars are smaller, and drawn twice */
    const int trial = !watch && settings.time_trial && !two;
    race_set_solo(!watch && settings.time_trial);   /* the arcade's own run (watch) keeps its field */
    /* 0 the arcade's steps, 1 the far cars coasting, 2 the near tier too (two players: the author, 24 December); the
     * recorded race's inputs need the first */
    race_set_coasting(watch ? -1 : potato ? 1 : testopt("coast", two ? 2 : 1) - 1);
    race_set_superspeed(watch ? 0 : settings.superspeed);
    race_set_tornado(weather == RENDER_RAIN && !watch && !recorder.on ? testopt("tornado", 1) : 0);
    spectating = !watch && settings.spectator;
    race_set_spectator(spectating || ((two || trial) && testopt("autopilot", 0)));
    const int loaded = race_start("rom:", course, transmission[0]);
    vi_uninstall_vblank_handler(loading_pad, NULL);
    if (!loaded) {
        debugf("GAME race start failed\n");
        if (potato) potato_set(0);
        return;
    }
    {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("GAME race started; heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
    }

#ifdef GAME_SAMPLE
    sampler_start();
#endif
    /* The start's picture before its first tick: reading its scenery and cars takes a good part of a second, and the
     * announcer's "Rolling start" and the race's music were heard over the screen before it (the author, 23 December). */
    {
        draw_race(NULL);
        render_end();
        rspq_wait();
        sound_top_up();
    }
    uint64_t start = get_ticks();
    uint64_t ticks_done = 0, window_start = start;
    unsigned frames __attribute__((unused)) = 0, window_frames = 0;
    report_t report = { 0 };
    uint64_t frame_start = get_ticks(), worst_frame = 0, dropped = 0;
    uint64_t sum_sim = 0, sum_draw = 0, sum_wait = 0, sum_sound = 0, sum_report = 0, sum_flip = 0, sum_rdp[4] = { 0 };
    uint64_t sum_list = 0, sum_part[4] = { 0 };
    uint32_t rdp_now[4];
    unsigned sum_skipped = 0;
    rdp_counters(rdp_now);
    const int watch_test = testopt("watch", 0);
    if (testopt("orbit", -1) >= 0)   /* the free camera without a pad: so many degrees round the car */
        freecam = (typeof(freecam)){ .on = 1, .last = get_ticks(), .yaw = testopt("orbit", 0) * (float)(M_PI / 180), .pitch = testopt("tilt", 5) * 0.01f };
    int start_latch = 0, finished = 0, pause = 0;
    unsigned phase_now = 0;   /* the race's phase after the last frame: 22 while it is under way */
    uint64_t finished_at = 0;
    /* After the finish: the podium (after this loop) or the results over the race (in it). */
    race_result_t result = { 0 };
    race_record_result_t record = { 0 };
    int results = 0, podium = 0;
    uint64_t results_done = 0;
    uint32_t simulated = 0;   /* ticks simulated (ticks_done also counts those dropped behind real time) */
    overlap = (typeof(overlap)){ .on = RACE_OVERLAP, .watch = watch, .start = &start, .ticks_done = &ticks_done,
                                 .simulated = &simulated };
    for (;; ++frames) {
        profile_watch(simulated);
        if (recorder.on && (finished || recorder_done())) break;
        if (finished && (podium || (testopt("course", -1) < 0 && !results && TIMER_MICROS(get_ticks() - finished_at) > RACE_TAIL_US))) break;
        if (test_flow > 1 && simulated >= (uint32_t)test_flow) break;   /* flow=N: a short race, then the attract again */
        const int racing = !watch && !finished && phase_now >= 22 && (two || phase_now == 22);   /* one may have finished */
        race_input_t input[2] = { { 0 } };
        if (recorder.on) game_poll();
        else input[0] = read_pad(&start_latch, racing, &pause);
        if (two) input[1] = read_second_pad(&start_latch, racing, &pause);
        /* Checks without a pad: a pause at tick pause=N of the race under way, 3 s long (run_pause). */
        { static int done; if (test_pause && !done && !watch && !finished && phase_now == 22 && simulated >= (uint32_t)test_pause) done = pause = 1; }
        if (spectating && watch_test && phase_now == 22 && !race_watched()) {   /* watch=N: a check without a pad */
            for (int i = 0; i < watch_test; ++i) race_watch(1);
            freecam = (typeof(freecam)){ .on = 1, .last = get_ticks() };
        }
        if (pause) {
            pause = 0;
            const uint64_t paused = run_pause(course);
            start += paused; window_start += paused; frame_start += paused;   /* no ticks due for the pause */
            continue;
        }
        const uint64_t c0 = get_ticks();
        /* The ticks due by now, at most 4 a frame. */
        uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
#ifdef GAME_TRACE
        due = ticks_done + 2;   /* the same frames whatever they take */
#endif
        if (freeze_at) {
            /* Comparisons: exactly freeze_at ticks simulated (up to 4 a frame, whatever the time), then the
             * frame keeps being drawn. */
            due = ticks_done + 4 > (uint64_t)freeze_at ? (uint64_t)freeze_at : ticks_done + 4;
            if (ticks_done >= (uint64_t)freeze_at) {
                static int said;
                if (!said++) debugf("GAME FROZEN at tick %d\n", freeze_at);
#ifdef RENDER_RDPLOG
                static int frozen_frames;
                if (++frozen_frames == 8) { extern void render_log_next_frame(void); render_log_next_frame(); }
#endif
            }
        }
#ifdef GAME_PROFILE
        const uint64_t p0 = get_ticks();
        unsigned ticked = 0;
#endif
        overlap.frame_ticks = 0;
        while ((overlap.pending || (overlap.frame_ticks < 4 && ticks_done < due)) && !finished) {
#ifdef GAME_PROFILE
            ++ticked;
#endif
            int r;
            if (overlap.pending) { r = overlap.pending < 0 ? 0 : overlap.pending; overlap.pending = 0; }   /* a wait's tick */
            else {
            input[0].start = input[1].start = (uint8_t)start_latch; start_latch = 0;
            input[0].unseen = input[1].unseen = overlap.frame_ticks < 3 && ticks_done + 1 < due;
#if defined(GAME_SAMPLE) && !defined(GAME_SAMPLE_ALL)
            sampler_active = 1;   /* the simulation alone (GAME_SAMPLE_ALL: the whole race from the green light) */
#endif
#ifdef GAME_SIM_BENCH
            static uint64_t sim_ticks;   /* the simulation alone: GAME_SIM_BENCH ticks of the script, timed */
            const uint64_t sim_t0 = get_ticks();
#endif
            r = race_loop_tick(input, watch, &simulated);
            ++ticks_done; ++overlap.frame_ticks;
#ifdef GAME_SIM_BENCH
            sim_ticks += get_ticks() - sim_t0;
            if (simulated == GAME_SIM_BENCH)
                debugf("SIMBENCH %.3f ms a tick over %u ticks\n", TIMER_MICROS(sim_ticks) / 1000.0 / GAME_SIM_BENCH, GAME_SIM_BENCH);
#endif
#if defined(GAME_SAMPLE) && !defined(GAME_SAMPLE_ALL)
            sampler_active = 0;
#endif
            }
            if (r == 2) { finished = 1; debugf("GAME finish handoff at tick %llu\n", (unsigned long long)ticks_done); }
            else if (!r) { finished = 1; debugf("GAME simulation stopped at tick %llu\n", (unsigned long long)ticks_done); }
            /* The results without a race to the end: a finish faked at tick 300, in place finish=N. */
            const int faked = test_finish && !watch && simulated >= 300;
            if (faked) { finished = 2; debugf("GAME results test: finish faked\n"); }
            if (finished) {
                finished_at = get_ticks();
                race_result(&result);
                debugf("GAME result: %lu ticks simulated, clock %lu, rank %u, best lap %d\n", (unsigned long)simulated,
                       (unsigned long)result.clock, result.rank + 1, result.best);
                if (!spectating && !two && (result.phase == 25 || result.phase == 27)) race_record(&record);
                if (faked) {
                    result.rank = (uint8_t)(test_finish - 1); result.phase = test_finish < 4 ? 27 : 25; result.clock = 9252; result.best = 1003;
                    /* and a record: the course's best time, its initials asked for */
                    record.record = race_records(result.course); record.notification = 1; record.best_lap = 1003; record.completed = 1;
                }
                finished = 1;
                if (result.phase == 27) podium = 1;   /* the victory lap next, on all the race holds */
                else {
                    /* The collision data (no tick runs after this: without its room Expert's results showed the sky with
                     * no course under it), then the results' art. */
                    race_free_contact();
                    if (load_results_art() && result.phase == 25) {
                        results = 1;
                        if (trial && !record.record) results_game_over(&race_results[0]);   /* no place in the table */
                        else results_start(&race_results[0], result.rank, result.clock, result.best, 0);
                        if (two) {   /* no announcer over two results, and one GAME OVER tune */
                            race_seat(1);
                            race_result(&result);
                            race_seat(0);
                            results_start(&race_results[1], result.rank, result.clock, result.best, 0);
                            race_results[0].quiet = 1; race_results[1].quiet = 2;
                        }
                    }
                }
                if (results) render_set_fall(RENDER_FALL_OFF);
                if (results) sound_mute(SOUND_MUTE_ENGINE);   /* the results and GAME OVER without the engine */
            }
        }
        if (results) {
            /* The results' ticks, in time since the finish. */
            const uint64_t rdue = (uint64_t)(TIMER_MICROS(get_ticks() - finished_at) * TICK_HZ / 1e6);
            const int start_held = joypad_get_buttons_held(JOYPAD_PORT_1).start;
            for (unsigned k = 0; k < 4 && results_done < rdue; ++k, ++results_done) {
                if (two) results_tick(&race_results[1], start_held);   /* in step: over together */
                if (!results_tick(&race_results[0], start_held)) { results = 2; break; }
            }
            if (results_done < rdue) results_done = rdue;
            if (results == 2) break;
        }
        if (ticks_done < due) { dropped += due - ticks_done; ticks_done = due; }   /* behind by more than 4: drop the rest */
        if (finished) overlap.on = 0;
        for (int i = 0; i < 2; ++i) {   /* the waits' ticks: the pads held */
            overlap.input[i] = input[i]; overlap.input[i].start = 0; overlap.input[i].shift = 0; overlap.input[i].unseen = 0;
        }
        sum_sim += get_ticks() - c0 + overlap.work;   /* and the ticks the last frame's waits ran */
        overlap.work = 0;
        {
            const uint64_t a0 = get_ticks();
            uint32_t commands[48];
            for (unsigned i = 0, n = race_sound_commands(commands, 48); i < n; ++i) {
                sound_command(commands[i]);
                if (!watch && !spectating && !two) game_rumble_command(0, commands[i]);   /* the player's hits (watching: nobody holds the pad) */
            }
            for (int seat = 0; two && seat < 2; ++seat)
                for (unsigned i = 0, n = race_rumble_commands((unsigned)seat, commands); i < n; ++i) game_rumble_command((unsigned)seat, commands[i]);
            for (unsigned seat = 0, gear; !watch && !spectating && !results && seat <= (unsigned)two; ++seat) {
                const int rpm = race_engine(seat, &gear);
                game_rumble_engine(seat, rpm, gear);
            }
            sound_update();
            sum_sound += get_ticks() - a0;
        }

#ifdef GAME_PROFILE
        const uint64_t p1 = get_ticks();
#endif
        if (report_on && report_dirty) {
            const uint64_t q0 = get_ticks();
            report_print(&report);
            sum_report += get_ticks() - q0;
        }
        const uint64_t c2 = get_ticks();
        const uint64_t listed = draw_race(results ? results_overlay : no_hud ? NULL : hud_overlay);   /* the HUD is off from the results on */
        sum_list += listed;
        if (weather == RENDER_RAIN) { rain_sound(); sound_tornado(results ? 0 : race_tornado_near()); }
        {
            render_counts_t rc;
            render_counts(&rc);
            sum_wait += rc.wait_ticks - overlap.work;   /* the ticks run in the waits are the sim's */
            sum_draw += get_ticks() - c2 - rc.wait_ticks;
            report.chunks = rc.chunks; report.static_tris = rc.static_tris; report.objects = rc.objects;
            sum_skipped += rc.skipped;
            for (int i = 0; i < 4; ++i) sum_part[i] += rc.cpu_ticks[i];
        }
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
                   (unsigned long)TIMER_MICROS(listed), (unsigned long)TIMER_MICROS(p3 - p1 - listed),
                   (unsigned long)TIMER_MICROS(p4 - p3));
#endif
        race_status_t s;
        race_status(&s);
        phase_now = s.phase;
        {   /* each lap's end, for the AI's fidelity checks (the arcade's replay: lap 1 at clock 1135) */
            static unsigned lap_seen;
            if (s.ticks < 2) lap_seen = s.lap;
            if (s.lap != lap_seen) { debugf("GAME lap %u at tick %lu\n", s.lap, (unsigned long)s.ticks); lap_seen = s.lap; recorder.lap_at = s.ticks; }
            recorder.now = s;
        }
        report.cells_drawn = render_cells_drawn();
        const uint64_t r0 = get_ticks();
        overlay(&report);
        fps_draw();
        const uint64_t r1 = get_ticks();
        /* Sound is mixed once a frame (after the ticks): each mixing round waits for the RSP
         * (rspq_highpri_sync), behind whatever it is drawing; four 40 ms buffers cover the
         * longest frames. */
        const uint64_t r2 = get_ticks();
        render_end();
        const uint64_t r3 = get_ticks();
        sound_update();   /* a second top-up: the mixer waits for the RSP only when its queue has run low */
        sum_report += r1 - r0; sum_sound += r2 - r1 + get_ticks() - r3; sum_flip += r3 - r2;
        rdp_counters(rdp_now);
        for (int i = 0; i < 4; ++i) sum_rdp[i] += rdp_now[i];

        ++window_frames;
        {
            const uint64_t now = get_ticks();
            if (now - frame_start > worst_frame) worst_frame = now - frame_start;
            frame_start = now;
        }
#ifdef GAME_SAMPLE
#ifdef GAME_SAMPLE_ALL
        { static int on; if (!on && phase_now == 22) on = sampler_active = 1; }
#endif
        if (ticks_done >= GAME_SAMPLE) { static int dumped; if (!dumped++) { sampler_dump(); debugf("SAMPLER END\n"); report_on = report_dirty = 1; } }
#endif
        if (TIMER_MICROS(get_ticks() - window_start) >= 2000000) {
            const float window_s = TIMER_MICROS(get_ticks() - window_start) / 1e6f;
            const float fps = window_frames / window_s;
            report.fps = fps;
            report.frame_ms = window_s * 1000.0f / window_frames;
            report.worst_ms = TIMER_MICROS(worst_frame) / 1000.0f;
            report.dropped_per_s = dropped / window_s;
            report.cell_loads = render_cell_loads();
            render_pass_times(report.pass_ms);
            const float per_frame_ms = 1000.0f / window_frames;
            report.sim_ms = TIMER_MICROS(sum_sim) / 1000.0f / window_frames;
            report.draw_ms = TIMER_MICROS(sum_draw) / 1000.0f / window_frames;
            report.wait_ms = TIMER_MICROS(sum_wait) / 1000.0f / window_frames;
            report.rdp_clock_ms = sum_rdp[0] / 62.5e6f * per_frame_ms;
            report.rdp_busy_ms = sum_rdp[1] / 62.5e6f * per_frame_ms;
            report.rdp_pipe_ms = sum_rdp[2] / 62.5e6f * per_frame_ms;
            report.rdp_tmem_ms = sum_rdp[3] / 62.5e6f * per_frame_ms;
            report.sound_ms = TIMER_MICROS(sum_sound) / 1000.0f / window_frames;
            report.sound_gap_ms = sound_gap_ms; sound_gap_ms = 0;
            report.report_ms = TIMER_MICROS(sum_report) / 1000.0f / window_frames;
            report.flip_ms = TIMER_MICROS(sum_flip) / 1000.0f / window_frames;
            report.list_ms = TIMER_MICROS(sum_list) / 1000.0f / window_frames;
            for (int i = 0; i < 4; ++i) { report.part_ms[i] = TIMER_MICROS(sum_part[i]) / 1000.0f / window_frames; sum_part[i] = 0; }
            sum_list = 0;
            sum_sim = sum_draw = sum_wait = sum_sound = sum_report = sum_flip = 0;
            for (int i = 0; i < 4; ++i) sum_rdp[i] = 0;
            worst_frame = 0; dropped = 0;
#ifdef RENDER_STATS
            {
                extern uint64_t render_stat_time[4];
                debugf("STATS per frame: actors light %lu, colour %lu, submit %lu, waits (display, RSP) %lu us\n",
                       (unsigned long)(TIMER_MICROS(render_stat_time[0]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[1]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[2]) / window_frames),
                       (unsigned long)(TIMER_MICROS(render_stat_time[3]) / window_frames));
                extern uint64_t render_stat_overlay;
                extern unsigned render_stat_batches, render_stat_tris;
                debugf("STATS per frame: overlay (HUD) %lu us, batches %u, triangles %u\n",
                       (unsigned long)(TIMER_MICROS(render_stat_overlay) / window_frames), render_stat_batches / window_frames,
                       render_stat_tris / window_frames);
                render_stat_overlay = 0; render_stat_batches = render_stat_tris = 0;
                render_stat_time[0] = render_stat_time[1] = render_stat_time[2] = render_stat_time[3] = 0;
            }
#endif
            report.skipped = sum_skipped; sum_skipped = 0;
            report_dirty = 1;
            if (logging || report_on || recorder.on) {   /* a walk through the heap and four lines written */
                heap_stats_t heap;
                sys_get_heap_stats(&heap);
                report.heap_free = (uint32_t)(heap.total - heap.used);
                if (!report.heap_low || report.heap_free < report.heap_low) report.heap_low = report.heap_free;
                report.heap_block = 0;
                for (uint32_t size = 4u << 20; size >= 16384 && !report.heap_block; size >>= 1) {
                    void *volatile probe = malloc(size);   /* volatile: GCC drops a malloc only freed (heap_has) */
                    if (probe) { free(probe); report.heap_block = size; }
                }
                debugf("GAME heap low %lu KiB, block %lu KiB, stack %u, skipped %u\n", (unsigned long)(report.heap_low / 1024),
                       (unsigned long)(report.heap_block / 1024), stack_used(), report.skipped);
                debugf("GAME heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
                debugf("GAME parts ms: sim %.1f draw %.1f sound %.1f; list %.1f sky %.1f scn %.1f car %.1f HUD %.1f\n",
                       report.sim_ms, report.draw_ms, report.sound_ms, report.list_ms, report.part_ms[0], report.part_ms[1],
                       report.part_ms[2], report.part_ms[3]);
                debugf("GAME tick %lu: %.1f fps, phase %u, lap %u, rank %u, speed %ld, %u objects, %u cells, %u tris, %u read "
                       "(%u ahead), %u skipped\n", (unsigned long)s.ticks, fps, s.phase, s.lap, s.rank + 1,
                       (long)s.speed_index, report.objects, render_cells_drawn(), report.static_tris, render_cell_loads(), render_ahead_loads(),
                       report.skipped);
            }
            if (recorder.on) recorder_note(&report);
            window_frames = 0; window_start = get_ticks();
        }
    }
    if (recorder.on) podium = results = 0;
    overlap.on = 0;
    sound_engine_off();
    sound_mute(0);   /* the engine back for the next race */
    game_rumble_stop();
    freecam.on = 0;
    if (potato) potato_set(0);
    if (podium) run_victory();
    race_stop();
    sound_rain(SOUND_RAIN_OFF);   /* with the course */
    sound_tornado(0);
    render_set_fall(RENDER_FALL);
    if (podium && (podium = load_results_art())) run_podium(&result);
    results_art_free();
    if ((podium || results) && !spectating && !two) {   /* spectator mode, multiplayer: no record, no initials */
        name_run(&record);   /* phases 29/30: the name entry, or straight to the attract */
        if (record.record) save_write(trial);   /* the time took a place in its course's table */
    }
}

/* The boot menu's BENCHMARK: a stretch of each course raced by the computer, as Spectator's, with the settings as they are, and
 * the numbers on one screen, to photograph, until START. */
static void settings_effects(void);
static void run_benchmark(void) {
    static const uint8_t order[3] = { 0, 2, 1 };
    settings_benchmark();   /* the same whatever is chosen: clear weather, the normal resolution (the author, 25 December) */
    settings_effects();
    resolution_set();
    report_on = 0;
    memset(&recorder, 0, sizeof recorder);
    recorder.on = 1;
    recorder.w = calloc(3, sizeof *recorder.w);
    assert(recorder.w);
    const unsigned dry = sound_underruns;
    for (unsigned i = 0; i < 3; ++i) {
        sound_effects_enable(0);   /* the last race's */
        sound_effects_enable(!settings.effects_off);
        recorder.course = order[i];
        recorder.now = (race_status_t){ 0 };
        recorder.lap_at = 0;
        run_race(order[i], 0, (const unsigned[2]){ 0, 0 }, order[i]);
    }
    recorder.on = 0;
    render_course(NULL, NULL);
    render_actors(NULL);
    render_resolution(320, 240);   /* small letters: not at the race's size */
    for (unsigned frame = 0; game_poll(), !joypad_get_buttons_pressed(JOYPAD_PORT_1).start; ++frame) {
        if (frame == 10) debugf("GAME benchmark shown\n");
        render_begin_2d();
        recorder_draw(sound_underruns - dry);
        render_end();
        sound_update();
    }
    free(recorder.w);
}

/* ---- The arcade's flow ------------------------------------------------------ */
/* Attract (a course cinematic) and title in turn, as the cabinet without a credit; START (the coin and
 * the start button at once, as there are no coins here) goes to the course choice and the race. */
static int start_pressed(void) {
    game_poll();
    const joypad_buttons_t pressed = joypad_get_buttons_pressed(JOYPAD_PORT_1);
    return pressed.start || pressed.a;
}

/* The attract as the arcade loops it, one course at a time in its order (Beginner, Advanced, Expert): the course's
 * cinematic, its ranking over the cinematic's last shot and its V.R. demo race, run live (race_attract_start), with the
 * 2D layer over them (game/attract_layer.c), in real time (the arcade's 57.5 Hz frames). The title follows (run_title).
 * After a game the loop goes on from the course raced, as the arcade's does. 1 when START ends it. */
static unsigned attract_course;
static const unsigned attract_next[3] = { 2, 0, 1 };   /* 0 -> 2 -> 1 -> 0 */

static int run_attract(void) {
    static int begun;
    if (!begun++) attract_course = (unsigned)testopt("attract", (int)attract_course) % 3;
    const unsigned course = attract_course;
    char scene[24], sky[24];
    snprintf(scene, sizeof scene, "rom:/course%u.scn", course);
    snprintf(sky, sizeof sky, "rom:/sky%u.sky", course);
    render_course(NULL, NULL);   /* the last course out before the cars load (run_race) */
    sound_trim();
    const unsigned weather = settings.weather;   /* the settings', as a race's */
    render_set_weather(weather);
    render_set_mirror(settings.mirror);
    race_set_lights(weather == RENDER_NIGHT);
    sound_music_echo(0);
    sound_rain(weather == RENDER_RAIN);
    /* The music first: its stream's buffers then come low in the heap, not between the course's blocks (left there,
     * they outlived the attract and broke up the heap for the next course: ares, 19 December). Heard from the first
     * picture on (the author, 23 December). */
    sound_command(NM_MUSIC_ADVERTISE);
    sound_music_hold();
    render_actors("rom:/cars.act");
    render_course(scene, sky);
    attract_course = attract_next[course];
    /* Live, as the arcade runs it (upstream practice.c): the course's cinematic and ranking, then its V.R. demo,
     * from the race's packs and cars (it was a recording of the arcade's: about 9 MB of the ROM). */
    if (!race_attract_start("rom:", course, settings.superspeed)) {
        debugf("GAME attract: course %u would not start\n", course);
        sound_rain(0);
        render_actors(NULL);
        render_course(NULL, NULL);
        return 0;
    }
    const int layer = attract_layer_load();
    const int trial = settings.time_trial && !settings.multiplayer;
    if (layer) attract_layer_begin(course, trial ? race_trials(course) : race_records(course), trial);
    debugf("GAME attract: course %u, live\n", course);
    {   /* the first picture, which reads its scenery and cars, before the clock and the music start */
        render_frame_t f = { 0 };
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        render_begin(&f);
        if (layer) attract_layer_draw();
        render_end();
        rspq_wait();
    }
    sound_music_release();
    const uint64_t start = get_ticks();
    uint64_t ticked = 0;
    uint32_t heap_at = 0, drawn = 0;
    int started = 0, over = 0;
    while (!over) {
        if (start_pressed()) { started = 1; break; }
        uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        if (freeze_at) {   /* as a race's: exactly this many ticks, then the frame held */
            due = ticked + 4 > (uint64_t)freeze_at ? (uint64_t)freeze_at : ticked + 4;
            static int said;
            if (ticked == due && !said++) debugf("GAME attract FROZEN\n");
        }
        for (unsigned k = 0; k < 4 && ticked < due && !over; ++k, ++ticked) {
            const int r = race_attract_tick();
            if (r != 1) { if (!r) debugf("GAME attract rejected at tick %lu\n", (unsigned long)ticked); over = 1; break; }
            int last;
            const unsigned phase = race_attract_phase(&last);
            static unsigned last_phase;
            if (phase != last_phase) { debugf("GAME attract phase %u\n", phase); last_phase = phase; }
            if (layer) attract_layer_tick(phase, race_attract_counter(), last);
        }
        if (ticked < due) ticked = due;   /* behind by more than 4: the rest dropped, as the race's */
        render_frame_t f = { 0 };
        race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
        sound_update();
        render_begin(&f);
        if (weather == RENDER_RAIN) rain_sound();
        if (layer) attract_layer_draw();   /* direct, not in the frame's recorded block (its memory) */
        fps_draw();
        render_end();
        sound_update();
        ++drawn;
        if (ticked / 115 != heap_at) {   /* about every 2 s: the frames drawn in that time, the heap */
            heap_at = (uint32_t)(ticked / 115);
            heap_stats_t heap;
            sys_get_heap_stats(&heap);
            debugf("GAME attract crashes %lu\n", (unsigned long)race_attract_crashes());
            debugf("GAME attract tick %lu: phase %u, %lu frames, heap %d KiB used of %d\n", (unsigned long)ticked,
                   race_attract_phase(NULL), (unsigned long)drawn, heap.used / 1024, heap.total / 1024);
            drawn = 0;
        }
    }
    race_stop();
    sound_rain(0);
    /* The course and the cars out before the next screen: Advanced's and Expert's leave too little of the heap
     * for the select screen's art (out of memory on a console). */
    render_actors(NULL);
    render_course(NULL, NULL);
    {
        heap_stats_t heap;
        sys_get_heap_stats(&heap);
        debugf("GAME attract over: heap %d KiB used\n", heap.used / 1024);   /* the same after every loop: no leak */
    }
    return started;
}

/* The flow test (no pad in an emulator run): START on the title after two seconds. */
static int flow_test_title_start(uint64_t tick) { return test_flow && tick > 115; }

/* The title, its 386 ticks (upstream's TITLE_TICKS): 1 when START ends it. */
static int run_title(void) {
    if (!title_load("rom:/title.t2d")) return 0;
    debugf("GAME title\n");
    const uint64_t start = get_ticks();
    int started = 0;
    for (;;) {
        if (start_pressed()) { started = 1; break; }
        const uint64_t tick = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        if (flow_test_title_start(tick)) { started = 1; break; }
        if (tick >= 386) break;
        render_begin_2d();
        title_draw(tick);
        render_end();
        sound_update();
    }
    title_unload();
    return started;
}

/* USA's warning after the title, as a USA board shows it (attract phase 11: 320 ticks; tools/scene/convert_warning.py):
 * 1 when START ends it. */
static int run_warning(void) {
    static screen2d_t warning;
    if (game_country() != 0) return 0;
    if (!screen2d_load(&warning, "rom:/warning.t2d")) return 0;
    debugf("GAME warning\n");
    const uint64_t start = get_ticks();
    int started = 0;
    for (;;) {
        if (start_pressed()) { started = 1; break; }
        if (TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6 >= 320) break;
        render_begin_2d();
        screen2d_mode(0);
        screen2d_draw(&warning, 0, 0, 0);
        render_end();
        sound_update();
    }
    screen2d_free(&warning);
    return started;
}

#ifdef GAME_BENCH
/* The benchmark (plan #23): the same frames under each speed option, one table, one photo. The race is stopped at
 * fixed ticks (Beginner: the arcade's own run replayed; Expert and Advanced: the player held still on the grid, or
 * accelerating straight on) and its frame drawn BENCH_FRAMES times per option, after BENCH_WARM unmeasured ones
 * (cells loaded, blocks recorded). frame: the time between frames; CPU: the frame's list and submission without
 * waits; RDP: busy (its counters, summed every frame: 24 bits at 62.5 MHz wrap after 268 ms); wait: the CPU's waits
 * for a framebuffer or for the RDP to finish a frame (#27). */
enum { BENCH_FRAMES = 30, BENCH_WARM = 8 };
static const struct { int course, script, accel; uint32_t tick; } bench_stops[] = {
    { 0, 1, 0, 120 }, { 0, 1, 0, 1500 }, { 1, 0, 0, 120 }, { 1, 0, 1, 700 }, { 2, 0, 0, 120 },
};
static const char *const bench_stop_names[] = { "Bgrd", "Blap", "Egrd", "E700", "Agrd" };
#define BENCH_STOPS (sizeof bench_stops / sizeof bench_stops[0])
static const char *const bench_names[] = { "base", "all depth", "cpu light", "all sky" };
#define BENCH_OPTS (sizeof bench_names / sizeof bench_names[0])
static render_options_t bench_option(unsigned i) {
    render_options_t o = { 0 };
    /* Answered on the console (§0, 18 December) and dropped, so the table fits the screen: "no submit" (row 45),
     * "old sky" (row 50), "all anim" (row 51), "tri list" (row 57: the strips 0.1 to 1.1 ms faster), "no objs" (24 December: 4 to 8 ms),
     * "no depth" (row 110; its race stage stays below) and "one pixel" (what no resolution changes). */
    if (i == 1) o.all_depth = 1;                     /* the scenery all with depth, as before plan row 117 */
    if (i == 2) o.cpu_light = 1;                     /* the cars' faces coloured by the CPU, as before plan row 133 */
    if (i == 3) o.whole_ground = 1;                  /* the panorama's ground drawn all the way down, as before plan row 134 */
    return o;
}
static float bench_ms[BENCH_STOPS][BENCH_OPTS][4];   /* frame, RDP, CPU, wait */

static void bench_measure(unsigned stop) {
    for (unsigned i = 0; i < BENCH_OPTS; ++i) {
        const render_options_t o = bench_option(i);
        render_set_options(&o);
        uint64_t t0 = 0, cpu = 0, rdp = 0, wait = 0;
        uint32_t c[4];
        for (unsigned n = 0; n < BENCH_WARM + BENCH_FRAMES; ++n) {
            const uint64_t a = get_ticks();
            render_frame_t f = { 0 };
            race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
            render_begin(&f);
            render_counts_t rc;
            render_counts(&rc);
            cpu += get_ticks() - a - rc.wait_ticks;
            wait += rc.wait_ticks;
            render_end();
            rdp_counters(c);
            rdp += c[1];
            if (n + 1 == BENCH_WARM) { t0 = get_ticks(); cpu = rdp = wait = 0; }
        }
        rspq_wait();
        bench_ms[stop][i][0] = TIMER_MICROS(get_ticks() - t0) / 1000.0f / BENCH_FRAMES;
        bench_ms[stop][i][1] = rdp / 62.5e3f / BENCH_FRAMES;
        bench_ms[stop][i][2] = TIMER_MICROS(cpu) / 1000.0f / BENCH_FRAMES;
        bench_ms[stop][i][3] = TIMER_MICROS(wait) / 1000.0f / BENCH_FRAMES;
        debugf("BENCH %s %s: frame %.1f ms, RDP %.1f, CPU %.1f, wait %.1f\n", bench_stop_names[stop], bench_names[i],
               bench_ms[stop][i][0], bench_ms[stop][i][1], bench_ms[stop][i][2], bench_ms[stop][i][3]);
    }
    race_set_clock(1);
    render_set_options(&options);
}

/* The race stage: the scripted Beginner race from its start, as the game runs it (ticks on real time, at most 4 a
 * frame, the rest dropped; its sound commands played; the HUD), for BENCH_RACE_TICKS ticks. What the stops cannot
 * show: the frame over a stretch of racing, the simulation's time a tick, the sound's, the times the audio ran dry
 * (sound_underruns: a click each), the ticks dropped. */
enum { BENCH_RACE_TICKS = 2300 };
/* [0] the game as built; then the sound split, the same race: [1] no music, [2] no effects, [3] no engine; a part's
 * cost is [0]'s sound time less its own (the first 600 ticks alone understated the music by half: ares). [4] the race
 * piece from its ULC copy instead of VADPCM (plan row 41; answered, the copy gone: now as [0]). [6] snow, [7] rain (plan row 43:
 * the flakes, the streaks and rain's fog sheets; their colours are made at load). [5] night (plan row 42:
 * its light pools and the music's echo stream; the colours are darkened at load, free a frame). obj: the objects' CPU ms a
 * frame (lighting, colouring, submission; render_counts). */
static struct { float frame_ms, sim_ms, sound_ms, obj_ms, rdp_ms, wait_ms; unsigned dry, dropped; } bench_race_result[32];
/* The ticks' own sound (sound_top_up) and the waits' (the night echo) are in sound_ms, not in sim_ms or wait_ms; the
 * ticks run in the waits are in sim_ms only. Before plan row 91 sim_ms held the first and wait_ms all of the waits.
 * [8] every opponent stepped every tick (the arcade's); [9] the near tier too (plan row 46). Their sim ms a tick against [0]'s. */
/* [10] the scenery's 64-wide textures halved across (plan row 47: no gain on the console, so the game keeps them whole). [11] the arcade's
 * TGP tables for divide, length and sine instead of the FPU (plan row 53): its sim ms a tick against [0]'s. [12] the
 * simulation built -Os (plan row 54): answered on the console (12% slower) and the build dropped. */
/* [13] rain with its fog as two sheets across the view, as before plan row 87; [14] rain without fog. */
/* 21 December, second table: [26] no depth buffer (row 110; it was the triangles under a pixel, row 102: 0.8 ms); [27] the free camera turned 60
 * degrees (row 78). 22 December: the race at other sizes (row 81): [18] the low setting's 256x192, [20] potato (row 103, at the low setting's since row 139; it was 288x216), [22] the
 * high setting's. ([18] to [23] were the 60 fps mode, removed that day: its numbers are in the plan's §0.) [19] and [21]: Superspeed (row 90), their sim ms a tick against [0]'s. */
/* Plan row 61, frame against [0]'s: [15] the nearest opponents as before plan row 79 (race_set_near_cars 0);
 * [16] the scenery's small faces left out from 120 units in place of 200 (far_from); [17] the race without its HUD.
 * [23] night without the music's echo: [5] less it is what the echo costs. [24] the loop as the 19 December ROM had it:
 * the frame's commands straight to the RSP's queue and no ticks in the waits; [25] the first of those alone (plan row
 * 70). [24] less [0] is what rows 68 and 70 give together, [25] less [0] row 70's share. [28] multiplayer, both cars the
 * computer's (plan row 116). [29] the scenery all with the depth buffer, as before plan row 117.
 * [30] two drivers with one player's AI (the far tier alone): its sim ms a tick against [28]'s (plan row 137).
 * [31] the cars' faces coloured by the CPU, as before plan row 133: its objects (o) and frame against [0]'s. */
static const char *const bench_race_names[32] = { "race", "no music", "no effects", "no engine", "ULC music", "night",
                                                   "snow", "rain", "exact AI", "near AI", "half tex", "tgp math",
                                                   "sim Os", "rain sheets", "rain nofog", "cars old", "far 120",
                                                   "no HUD", "low 256", "speed X1", "potato", "speed X2",
                                                   "high 384", "night dry",
                                                   "old loop", "no queue", "no depth", "freecam", "2 players", "all depth",
                                                   "2p old AI", "cpu light" };
static void bench_race(unsigned slot) {
    const uint32_t race_ticks = BENCH_RACE_TICKS;
    sound_music_enable(slot != 1);   /* every stage with its music: the last one's end switched it off */
    sound_mute(slot == 2 ? SOUND_MUTE_EFFECTS : slot == 3 ? SOUND_MUTE_ENGINE : 0);
    render_course(NULL, NULL);
    const int rain = slot == 7 || slot == 13 || slot == 14;
    render_set_weather(slot == 5 ? RENDER_NIGHT : slot == 23 ? RENDER_NIGHT : slot == 6 ? RENDER_SNOW : rain ? RENDER_RAIN : RENDER_CLEAR);   /* before the course loads */
    render_options_t o = options;
    o.rain_fog = slot == 13 ? 1 : slot == 14 ? 2 : 0;
    o.far_from = slot == 16 ? 120 : 0;
    o.direct = slot == 24 || slot == 25;
    o.no_zbuf = slot == 26;
    o.all_depth = slot == 29;
    o.cpu_light = slot == 31;
    render_set_options(&o);
    const unsigned w = slot == 18 || slot == 20 ? 256 : slot == 22 ? 384 : 320, h = w > 320 ? 240 : w * 3 / 4;
    render_resolution(w, h);
    two = slot == 28 || slot == 30;   /* both cars driven by the computer */
    race_set_multiplayer(two, 0);
    race_set_spectator(two);
    hud_resolution(w, h, two);
    race_set_near_cars(slot == 15 ? 0 : two ? 3 : 6);
    race_set_lights(slot == 5 || slot == 23);
    sound_music_echo(slot == 5);
    sound_rain(rain);
    race_set_coasting(slot == 9 || slot == 28 ? 1 : slot == 8 ? -1 : 0);
    race_set_superspeed(slot == 19 ? 2 : slot == 21 ? 3 : 0);
    render_set_small_textures(slot == 10);   /* before the course loads */
    race_set_native_math(slot != 11);
    if (slot == 20) { potato_set(1); race_set_coasting(1); }
    render_trim(1);   /* every car instance and strip out: the stages run back to back, the heap broken up (console,
                       * 19 December: two stages' race starts failed) */
    render_course("rom:/course0.scn", "rom:/sky0.sky");
    if (!race_start("rom:", 0, 0)) {
        debugf("BENCH race start failed\n");
        bench_race_result[slot].frame_ms = -1;   /* the table: "start failed" */
        if (slot == 20) potato_set(0);
        render_set_options(&options);
        return;
    }
    const unsigned dry0 = sound_underruns;
    const uint64_t start = get_ticks();
    uint64_t ticks_done = 0, sim = 0, snd = 0, dropped = 0, obj = 0, wait = 0, rdp_busy = 0;
    uint32_t simulated = 0, frames = 0, rdp_now[4];
    rdp_counters(rdp_now);
    tick_sound = idle_sound = 0;
    /* The game's loop: its ticks by race_loop_tick, those due while the renderer waits run there (overlap);
     * not in [24]. */
    overlap = (typeof(overlap)){ .on = RACE_OVERLAP && slot != 24, .watch = !two, .start = &start,
                                 .ticks_done = &ticks_done, .simulated = &simulated };
    race_input_t in[2] = { { 0 } };
    while (simulated < race_ticks) {
        const uint64_t due = (uint64_t)(TIMER_MICROS(get_ticks() - start) * TICK_HZ / 1e6);
        sim += overlap.work;
        overlap.work = 0;
        overlap.frame_ticks = 0;
        while (overlap.pending || (overlap.frame_ticks < 4 && ticks_done < due && simulated < race_ticks)) {
            int r;
            if (overlap.pending) { r = overlap.pending < 0 ? 0 : overlap.pending; overlap.pending = 0; }
            else {
                const uint64_t t0 = get_ticks();
                in[0].unseen = in[1].unseen = overlap.frame_ticks < 3 && ticks_done + 1 < due && simulated + 1 < race_ticks;
                r = race_loop_tick(in, !two, &simulated);
                sim += get_ticks() - t0;
                ++ticks_done; ++overlap.frame_ticks;
            }
            if (r != 1) { debugf("BENCH race ended at tick %lu\n", (unsigned long)simulated); simulated = race_ticks; overlap.on = 0; }
        }
        if (ticks_done < due) { dropped += due - ticks_done; ticks_done = due; }
        if (simulated >= race_ticks) overlap.on = 0;
        overlap.input[0] = in[0]; overlap.input[0].start = 0; overlap.input[0].unseen = 0;
        uint64_t a0 = get_ticks();
        uint32_t commands[48];
        for (unsigned i = 0, n = race_sound_commands(commands, 48); i < n; ++i) sound_command(commands[i]);
        sound_update();
        snd += get_ticks() - a0;
        const uint64_t idle0 = idle_sound;
        if (two) draw_race(hud_overlay);
        else {
            render_frame_t f = { 0 };
            race_frame(&f, catalog, catalog_count, objects, RENDER_MAX_OBJECTS);
            if (slot == 27) orbit_apply(&f, 1.05f, 0.0f, 0.0f);
            if (slot != 17) { f.overlay = hud_overlay; f.overlay_arg = &f; }
            render_begin(&f);
        }
        render_counts_t rc;
        render_counts(&rc);
        obj += rc.cpu_ticks[2];
        wait += rc.wait_ticks - overlap.work - (idle_sound - idle0);
        render_end();
        a0 = get_ticks();
        sound_update();
        snd += get_ticks() - a0;
        rdp_counters(rdp_now);
        rdp_busy += rdp_now[1];
        ++frames;
    }
    overlap.on = 0;
    rspq_wait();
    typeof(bench_race_result[0]) *r = &bench_race_result[slot];
    r->frame_ms = TIMER_MICROS(get_ticks() - start) / 1000.0f / frames;
    sim -= tick_sound;
    snd += tick_sound + idle_sound;
    r->sim_ms = TIMER_MICROS(sim) / 1000.0f / (simulated ? simulated : 1);
    r->sound_ms = TIMER_MICROS(snd) / 1000.0f / frames;
    r->obj_ms = TIMER_MICROS(obj) / 1000.0f / frames;
    r->rdp_ms = rdp_busy / 62.5e3f / frames;
    r->wait_ms = TIMER_MICROS(wait) / 1000.0f / frames;
    r->dry = sound_underruns - dry0;
    r->dropped = (unsigned)dropped;
    race_stop();
    two = 0; race_set_multiplayer(0, 0); race_set_spectator(0);
    if (slot == 20) potato_set(0);
    render_set_options(&options);
    race_set_near_cars(6);
    sound_engine_off();
    sound_music_enable(0);
    sound_mute(0);
    sound_music_echo(0);
    sound_rain(0);
    race_set_lights(0);
    debugf("BENCH race %s: frame %.1f ms, RDP %.1f, wait %.1f, sim %.2f ms a tick, sound %.1f ms, objects %.2f ms, dry %u, dropped %u "
           "(%lu frames)\n", bench_race_names[slot], r->frame_ms, r->rdp_ms, r->wait_ms, r->sim_ms, r->sound_ms, r->obj_ms, r->dry, r->dropped,
           (unsigned long)frames);
}

static void run_bench(void) {
    debugf("BENCH start\n");
    script_load();
    render_course(NULL, NULL);
    render_actors("rom:/cars.act");
    int course = -1;
    uint32_t ticked = 0;
    for (unsigned s = 0; s < BENCH_STOPS; ++s) {
        if (bench_stops[s].course != course) {
            course = bench_stops[s].course;
            char scene[32], sky[32];
            snprintf(scene, sizeof scene, "rom:/course%d.scn", course);
            snprintf(sky, sizeof sky, "rom:/sky%d.sky", course);
            render_course(scene, sky);
            if (!race_start("rom:", (unsigned)course, 0)) { debugf("BENCH race start failed\n"); return; }
            ticked = 0;
        }
        for (; ticked < bench_stops[s].tick; ++ticked) {
            race_input_t in = { .scripted = 1, .accel = bench_stops[s].accel ? 255 : 0 };
            if (bench_stops[s].script && ticked < script_ticks) {
                const script_tick_t *t = &script[ticked];
                in.decoded_steer = t->steer; in.accel = t->accel; in.brake = t->brake;
                in.edges = t->edges; in.start = (uint8_t)(t->edges >> 2 & 1);
            }
            race_tick(&in);
            uint32_t commands[48];
            while (race_sound_commands(commands, 48)) { }   /* no sound: only the drawing is measured */
        }
        bench_measure(s);
    }
    race_stop();
    /* The race stages still open: the rest were answered on the console (§0) and are not run. */
    static const uint8_t bench_race_open[] = { 0, 31, 29, 9, 5, 7, 27, 18, 22, 20, 28, 30 };
    for (unsigned k = 0; k < sizeof bench_race_open; ++k) bench_race(bench_race_open[k]);
    race_set_superspeed(0);
    race_set_coasting(0);
    race_set_native_math(1);
    render_set_small_textures(0);
    render_course(NULL, NULL);
    render_set_weather(RENDER_CLEAR);
    render_resolution(320, 240);
    debugf("BENCH done\n");
    /* The table, for one photo: per option and stop, frame / RDP busy / CPU, in ms. */
    for (;;) {
        render_begin_2d();
        rdpq_set_mode_fill(RGBA32(0, 0, 32, 255));
        rdpq_fill_rectangle(0, 0, 320, 240);
        rdpq_set_mode_standard();
        static const char *const what[3] = { "frame ms", "RDP busy ms", "CPU ms" };   /* the wait: in the log */
        char line[48];
        int y = 19;   /* baselines: inside the title-safe area (12..228) with the glyphs above them */
        for (int k = 0; k < 3; ++k) {
            int at = snprintf(line, sizeof line, "%-11s", what[k]);
            for (unsigned s = 0; s < BENCH_STOPS; ++s) at += snprintf(line + at, sizeof line - at, "%5s", bench_stop_names[s]);
            rdpq_text_print(NULL, 1, 24, y, line); y += 8;
            for (unsigned i = 0; i < BENCH_OPTS; ++i) {
                at = snprintf(line, sizeof line, "%-11s", bench_names[i]);
                for (unsigned s = 0; s < BENCH_STOPS; ++s) {
                    const float v = bench_ms[s][i][k];   /* 36 columns of the debug font's 6 pixels */
                    at += snprintf(line + at, sizeof line - at, v < 99.95f ? "%5.1f" : "%5.0f", v);
                }
                rdpq_text_print(NULL, 1, 24, y, line); y += 8;
            }
        }   /* 15 lines */
        /* the race stages: frame, RDP, wait, sim a tick, objects, sound, dropped: 47 columns at most, 24 to 306 */
        for (unsigned k = 0; k < sizeof bench_race_open; ++k) {
            const unsigned w = bench_race_open[k];
            const typeof(bench_race_result[0]) *b = &bench_race_result[w];
            if (b->frame_ms < 0) snprintf(line, sizeof line, "%s start failed", bench_race_names[w]);
            else snprintf(line, sizeof line, "%s fr%.1f r%.1f w%.1f t%.2f o%.1f s%.1f d%u", bench_race_names[w],
                          b->frame_ms, b->rdp_ms, b->wait_ms, b->sim_ms, b->obj_ms, b->sound_ms, b->dropped);
            rdpq_text_print(NULL, 1, 24, y, line); y += 8;
        }
        /* 27 lines, and no more fit: the last baseline at 227 */
        render_end();
    }
}
#endif

/* Z+START, anywhere: the full reset (reset.c), back to the boot menu. */
void game_poll(void) {
    joypad_poll();
    if (reset_test > 0 && --reset_test == 0) reset_wanted = 1;
    if (reset_wanted || (joypad_get_buttons_pressed(JOYPAD_PORT_1).start && joypad_get_buttons_held(JOYPAD_PORT_1).z)) game_reset(menu_piece);
}
/* The music fed while a busy frame loads cells and makes cars' instances, and while a race loads (loading_pad). */
static void load_pause(void) {
    sound_top_up();
    if (reset_wanted) game_reset(menu_piece);
}

/* What the settings change outside a race's set-up: the sound's volumes, the country's HUD, the picture's filtering. */
static void settings_effects(void) {
    sound_engine_volume(settings.engine);
    sound_effects_enable(!settings.effects_off);
    sound_music_enable(settings.music < 2);
    sound_saturn(settings.saturn);
    if (!hud_country()) debugf("GAME no HUD art\n");
    apply_options();
    render_sharp(settings.unfiltered);
}

/* Without the Expansion Pak: say so, in place of the error screen the renderer would stop at. */
static void need_expansion_pak(void) {
    static const char *const text[] = { "sloptona64 needs the Expansion Pak.", "Turn the console off, put it in", "and start the game again." };
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_DISABLED);
    rdpq_init();
    rdpq_text_register_font(1, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));
    rdpq_attach_clear(display_get(), NULL);
    for (int i = 0; i < 3; ++i) rdpq_text_print(&(rdpq_textparms_t){ .width = 320, .align = ALIGN_CENTER }, 1, 0, 108 + 16 * i, text[i]);
    rdpq_detach_show();
    for (;;) { }
}

int main(void) {
    stack_paint();
    logging = debug_init_isviewer();
    if (!is_memory_expanded()) need_expansion_pak();
    dfs_init(DFS_DEFAULT_LOCATION);
    testopt_load();
    /* Not unasked: on a flash cartridge without a computer at its USB port a line may take its driver's whole 100 ms to give up. */
    if (testopt("usb", 0)) logging |= debug_init_usblog();
#ifdef GAME_DEMO
    throttle = testopt("throttle", 1);
#else
    throttle = testopt("throttle", 0);
#endif
    freeze_at = testopt("freeze", 0);
    test_flow = testopt("flow", 0); test_finish = testopt("finish", 0);
    test_pause = testopt("pause", 0); test_view = testopt("view", 0);
    if (test_flow) throttle = 1;
    reset_test = testopt("reset", 0);
    report_on = testopt("report", 0);
    no_hud = testopt("no_hud", 0);
    if (testopt("no_anim", 0)) race_set_clock(0);   /* the moving scenery left out (as the benchmark's row) */
    race_set_native_math(!testopt("tgp_math", 0));
   /* the arcade's tables for divide, length, sine (plan row 53) */
    render_set_small_textures(testopt("small_tex", 0));   /* the scenery's textures halved across (plan row 47) */
    options.cull = (uint8_t)testopt("cull", 0);
    options.no_sky = (uint8_t)testopt("no_sky", 0);
    options.old_sky = (uint8_t)testopt("old_sky", 0);   /* the sky as before plan row 50 (checking the new path) */
    options.no_zbuf = (uint8_t)testopt("no_zbuf", 0);
    options.one_texture = (uint8_t)testopt("one_texture", 0);
    options.objects_last = (uint8_t)testopt("objects_last", 0);
    options.whole_chunks = (uint8_t)testopt("whole_chunks", 0);
    options.no_zones = (uint8_t)testopt("no_zones", 0);
    options.whole_ground = (uint8_t)testopt("whole_ground", 0);   /* the panorama's ground all the way down (row 134) */
    options.cpu_light = (uint8_t)testopt("cpu_light", 0);   /* the cars' faces lit by the CPU (plan row 133) */
    options.no_textures = (uint8_t)testopt("no_textures", 0);
    options.no_scenery = (uint8_t)testopt("no_scenery", 0);
    options.no_objects = (uint8_t)testopt("no_objects", 0);
    options.half_screen = (uint8_t)testopt("half_screen", 0);
    options.rain_fog = (uint8_t)testopt("rain_fog", 0);
    options.small_tri = (uint8_t)testopt("small_tri", 0);   /* triangles too small to see: 1 drawn (row 102) */
    options.far_from = (uint16_t)testopt("far_from", 0);   /* the scenery's small faces left out from this far (row 61) */
    race_set_near_cars((unsigned)testopt("near_cars", 6));   /* 0: the opponents' detail as before plan row 79 */
    fpu_ieee_init();
    joypad_init();
    settings_load();
    settings.time_trial = (uint8_t)testopt("time_trial", 0) & 1;
    settings.spectator = (uint8_t)testopt("spectator", 0) & 1;
    settings.multiplayer = (uint8_t)testopt("multiplayer", 0) & 1;
    settings.benchmark = testopt("benchmark", 0) != 0;
#ifdef GAME_BENCH
    render_room(384, 240);
#else
    resolution_room();
#endif
    render_init(NULL);
#ifdef GAME_VALIDATE
    rdpq_debug_start();   /* libdragon checks every command to the RDP, and says what a console would choke on (docs/testing.md) */
#endif
    render_set_idle(load_pause);
    rdpq_text_register_font(1, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));
    load_catalog("rom:/cars.cat");
    render_set_wait(overlap_tick);   /* the race's ticks in the renderer's waits (overlap.on gates them) */
    race_load_drive("rom:");   /* kept for good: below everything that comes and goes */
    sound_init();
    hud_country();   /* its sheets kept for good, low in the heap */
    save_load();
    if (!screen2d_load(&finish_art, "rom:/finish.t2d")) debugf("GAME no GOAL art\n");
#ifdef GAME_BENCH
    run_bench();
#endif
    settings_effects();
    const int test_course = testopt("course", -1);
    if (test_course >= 0) {
        resolution_set();
        for (;;) run_race(test_course, testopt("script", 0), (const unsigned[2]){ 0, !testopt("autopilot", 0) }, (unsigned)testopt("music", test_course));
    }
    /* DIRECT BOOT: a cold start goes past the boot menu, to a solo game; Z+START comes back to it. settings=0: runs with
     * no pad (an emulator) go past it too. */
    const int again = game_was_reset(&menu_piece);
    if (again) { joypad_poll(); joypad_poll(); }   /* the START of Z+START, still held, is no push */
    if (testopt("settings", 1) && (again || !settings.direct_boot)) settings_run();
    settings_effects();
#ifdef GAME_ROOM_TEST
    settings.resolution = GAME_ROOM_TEST;   /* a check without a pad: the setting changed on the screen */
#endif
    resolution_set();
    if (settings.benchmark) {
        run_benchmark();
        game_reset(menu_piece);   /* back to the boot menu */
    }
    for (;;) {
        if (testopt("select", 0) || run_attract() || run_title() || run_warning()) {
            unsigned course = 0, transmission[2] = { 0 };
            static unsigned flows;
            select_autopilot = test_flow ? 1 + (int)(++flows % 3) : 0;   /* another course each time: Advanced, Expert, Beginner */
#ifdef GAME_SELECT_SPIN
            select_spin_override = GAME_SELECT_SPIN;
#endif
            results_hold = testopt("results_hold", 0);
            int pounding = 0;
            if (!select_run(&course, transmission, &pounding)) continue;
            run_race((int)course, 0, transmission, pounding ? 3 : course);   /* race_set_music's pieces */
            attract_course = course;   /* the attract goes on from the course raced, as the arcade's */
            heap_stats_t heap;
            sys_get_heap_stats(&heap);
            debugf("GAME back to the attract; heap %d KiB used of %d\n", heap.used / 1024, heap.total / 1024);
        }
    }
}
