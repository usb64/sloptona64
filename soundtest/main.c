/* sloptona64 sound test: every music piece and every sound the game plays,
 * at the player's control. The recordings are the arcade's own output,
 * rendered at build time from your ROM set (tools/render_audio,
 * tools/soundtest_assets.py; docs/audio.md). Built locally: the ROM contains
 * ROM-derived audio and must not be distributed.
 *
 * Controls
 *   D-pad up/down     move (hold to repeat)      D-pad left/right  page
 *   L, R or Z         switch Music / Effects      A                 play
 *   B                 stop everything             Start             stop the music
 *   C-up / C-down     volume */
#include <libdragon.h>
#include <string.h>

#define MAX_ENTRIES 256
#define ROWS 15
#define FONT 1
#define MUSIC_CH 0          /* stereo: channels 0 and 1 */
#define FX_PAIRS 7          /* effects on channel pairs 2..15 */

typedef struct { char kind; char path[40]; int loops; char title[48]; } entry_t;

static entry_t entries[MAX_ENTRIES];
static int count, lists[2][MAX_ENTRIES], list_len[2];
static int tab, cursor[2], top[2];
static float volume = 0.8f;

static wav64_t *music;
static int music_entry = -1;
static wav64_t *fx[FX_PAIRS];
static int fx_entry[FX_PAIRS] = { -1, -1, -1, -1, -1, -1, -1 };
static uint32_t fx_started[FX_PAIRS];
static uint32_t frame;

static void load_index(void) {
    FILE *f = fopen("rom:/index.txt", "r");
    assertf(f, "rom:/index.txt missing: build with make soundtest (docs/building.md)");
    char line[160];
    while (count < MAX_ENTRIES && fgets(line, sizeof line, f)) {
        entry_t *e = &entries[count];
        char *kind = strtok(line, "\t"), *path = strtok(NULL, "\t"), *loops = strtok(NULL, "\t"), *title = strtok(NULL, "\t\n");
        if (!kind || !path || !loops || !title) continue;
        e->kind = kind[0];
        snprintf(e->path, sizeof e->path, "rom:/%s", path);
        e->loops = atoi(loops);
        snprintf(e->title, sizeof e->title, "%s", title);
        const int t = e->kind == 'M' ? 0 : 1;
        lists[t][list_len[t]++] = count++;
    }
    fclose(f);
}

static void stop_music(void) {
    if (!music) return;
    mixer_ch_stop(MUSIC_CH);
    wav64_close(music);
    music = NULL;
    music_entry = -1;
}

static void stop_all(void) {
    stop_music();
    for (int i = 0; i < FX_PAIRS; ++i) {
        if (!fx[i]) continue;
        mixer_ch_stop(2 + 2 * i);
        wav64_close(fx[i]);
        fx[i] = NULL;
        fx_entry[i] = -1;
    }
}

static void play(int index) {
    const entry_t *e = &entries[index];
    if (e->kind == 'M') {
        stop_music();
        music = wav64_load(e->path, NULL);
        wav64_set_loop(music, e->loops != 0);
        wav64_play(music, MUSIC_CH);
        music_entry = index;
        return;
    }
    /* A free pair, else the one playing longest. */
    int slot = -1;
    for (int i = 0; i < FX_PAIRS && slot < 0; ++i)
        if (!fx[i] || !mixer_ch_playing(2 + 2 * i)) slot = i;
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < FX_PAIRS; ++i)
            if (fx_started[i] < fx_started[slot]) slot = i;
    }
    if (fx[slot]) { mixer_ch_stop(2 + 2 * slot); wav64_close(fx[slot]); }
    fx[slot] = wav64_load(e->path, NULL);
    wav64_play(fx[slot], 2 + 2 * slot);
    fx_entry[slot] = index;
    fx_started[slot] = frame;
}

static void move(int delta) {
    const int n = list_len[tab];
    if (!n) return;
    cursor[tab] += delta;
    if (cursor[tab] < 0) cursor[tab] = 0;
    if (cursor[tab] >= n) cursor[tab] = n - 1;
    if (cursor[tab] < top[tab]) top[tab] = cursor[tab];
    if (cursor[tab] >= top[tab] + ROWS) top[tab] = cursor[tab] - ROWS + 1;
}

static void text(float x, float y, const char *format, ...) {
    char line[96];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    rdpq_text_print(NULL, FONT, x, y, line);
}

static void draw(void) {
    surface_t *fb = display_get();
    rdpq_attach_clear(fb, NULL);
    text(16, 16, "DAYTONA USA  SOUND TEST");
    text(16, 30, tab == 0 ? "[MUSIC %d]   effects %d" : " music %d   [EFFECTS %d]", list_len[0], list_len[1]);
    for (int r = 0; r < ROWS; ++r) {
        const int i = top[tab] + r;
        if (i >= list_len[tab]) break;
        const entry_t *e = &entries[lists[tab][i]];
        const bool playing = lists[tab][i] == music_entry;
        text(16, 48 + r * 10, "%c%3d %s%s", i == cursor[tab] ? '>' : ' ', i + 1, e->title,
             playing ? "  <" : e->loops ? "  (loop)" : "");
    }
    if (music && mixer_ch_playing(MUSIC_CH)) {
        const float rate = music->wave.frequency;
        const double pos = mixer_ch_get_pos(MUSIC_CH) / rate, len = music->wave.len / rate;
        text(16, 206, "Music: %.30s", entries[music_entry].title);
        text(16, 216, "%d:%02d / %d:%02d%s", (int)pos / 60, (int)pos % 60, (int)len / 60, (int)len % 60,
             entries[music_entry].loops ? "  looping" : "");
    } else {
        text(16, 206, "Music: stopped");
    }
    int sounding = 0;
    for (int i = 0; i < FX_PAIRS; ++i) sounding += fx[i] && mixer_ch_playing(2 + 2 * i);
    text(200, 216, "fx %d  vol %d%%", sounding, (int)(volume * 100 + 0.5f));
    text(16, 228, "A play  B stop  START stop music  L/R/Z list");
    rdpq_detach_show();
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    rdpq_text_register_font(FONT, rdpq_font_load_builtin(FONT_BUILTIN_DEBUG_MONO));
    joypad_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    audio_init(44100, 4);
    mixer_init(2 + 2 * FX_PAIRS);
    wav64_init_compression(2);  /* ULC: the music */
    /* The recordings are at the MultiPCM's own rate (44,643 Hz): the mixer
     * resamples them to the output rate, with the limit raised for it. */
    for (int ch = 0; ch < 2 + 2 * FX_PAIRS; ++ch) mixer_ch_set_limits(ch, 16, 48000, 0);
    mixer_set_vol(volume);
    load_index();
    debugf("SOUNDTEST READY music=%d effects=%d\n", list_len[0], list_len[1]);

    int repeat = 0;
    for (;; ++frame) {
        joypad_poll();
        joypad_buttons_t press = joypad_get_buttons_pressed(JOYPAD_PORT_1);
#ifdef SOUNDTEST_DEMO
        /* Scripted presses, for emulator runs without input: a race piece,
         * then three effects at once, then a report. */
        static const struct { uint32_t frame; char button; } script[] = {
            { 30, 'v' }, { 31, 'v' }, { 32, 'v' }, { 40, 'a' },
            { 200, 'z' }, { 210, 'a' }, { 220, 'v' }, { 230, 'a' }, { 240, 'v' }, { 250, 'a' },
        };
        for (size_t i = 0; i < sizeof script / sizeof script[0]; ++i) {
            if (script[i].frame != frame) continue;
            if (script[i].button == 'v') press.d_down = 1;
            if (script[i].button == 'a') press.a = 1;
            if (script[i].button == 'z') press.z = 1;
        }
        if (frame == 400) {
            int sounding = 0;
            for (int i = 0; i < FX_PAIRS; ++i) sounding += fx[i] && mixer_ch_playing(2 + 2 * i);
            debugf("SOUNDTEST DEMO music=%s playing=%d pos=%.2fs effects_sounding=%d\n",
                   music_entry >= 0 ? entries[music_entry].title : "-", music && mixer_ch_playing(MUSIC_CH),
                   music ? mixer_ch_get_pos(MUSIC_CH) / music->wave.frequency : 0.0, sounding);
        }
#endif
        const joypad_buttons_t held = joypad_get_buttons_held(JOYPAD_PORT_1);
        if (press.d_up) { move(-1); repeat = 0; }
        if (press.d_down) { move(1); repeat = 0; }
        if (held.d_up || held.d_down) {
            if (++repeat > 18 && repeat % 3 == 0) move(held.d_up ? -1 : 1);
        } else {
            repeat = 0;
        }
        if (press.d_left) move(-ROWS);
        if (press.d_right) move(ROWS);
        if (press.l || press.r || press.z) tab ^= 1;
        if (press.a && list_len[tab]) play(lists[tab][cursor[tab]]);
        if (press.b) stop_all();
        if (press.start) stop_music();
        if (press.c_up && volume < 1.0f) mixer_set_vol(volume = fminf(1.0f, volume + 0.1f));
        if (press.c_down && volume > 0.0f) mixer_set_vol(volume = fmaxf(0.0f, volume - 0.1f));
        mixer_try_play();
        draw();
        mixer_try_play();
    }
}
