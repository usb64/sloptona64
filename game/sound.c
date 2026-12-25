/* The game's sound: the arcade's sound board commands (the 24-bit words the
 * native game sends, as the arcade's program sends them to its sound CPU)
 * played from recordings of the board's own output, rendered from your ROM
 * set at build time (tools/render_audio, tools/soundtest_assets.py;
 * docs/audio.md):
 *  - a music start (ae10xx, upstream's include/audio/music_map.h) streams its
 *    recording on channels 0-1, looping when the piece loops;
 *  - an effect, announcer phrase or kit note with a recording plays it on a
 *    free channel (the oldest one when all are busy);
 *  - the engine controllers (be17 rpm, be19 slip, be37 skid, be34/be35 the
 *    nearest opponents' levels) drive ten looping layers, as the board's
 *    update_engines does (engine.eng: tools/render_audio/engine_layers.cpp).
 * All of it is mono, the same from both speakers (the author, 24 December 2026). */
#include <libdragon.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "sound.h"
#include "audio/music_map.h"
#include "room_reverb.h"

#define MUSIC_CH 0
#define FX_CH 1
#define FX_VOICES 8
#define ENGINE_CH (FX_CH + FX_VOICES)
#define ENGINE_LAYERS 10
#define RAIN_CH (ENGINE_CH + ENGINE_LAYERS)   /* the rain weather's loop (sound_rain) */
#define TORNADO_CH (RAIN_CH + 1)              /* and its tornado's (sound_tornado) */
/* Night's room (sound_music_echo, game/room_reverb.c): the music decoded again on the CPU through a reverb. */
#define ECHO_CH (TORNADO_CH + 1)

/* The engine (engine.eng): per layer its sample in the cartridge and its rows of rate and gains. */
typedef struct { float hz, level; } engine_row_t;
static struct {
    waveform_t wave[ENGINE_LAYERS];
    uint8_t *data;                        /* engine.eng whole (its samples, about 130 KB) */
    uint32_t at[ENGINE_LAYERS];           /* each layer's sample in it */
    engine_row_t *row[ENGINE_LAYERS];
    unsigned rows[ENGINE_LAYERS];
    uint8_t controls[0x40], playing[ENGINE_LAYERS];
    int up;
} engine;

static wav64_t *music;
static int echo_on;
static wav64_t *fx[FX_VOICES];
static uint32_t fx_started[FX_VOICES], fx_file[FX_VOICES], play_clock;
/* The commands with a recording, sorted, and whose it is (sfx/eCCCCCC.wav64): a sound that the arcade plays on the left
 * and on the right is one file. `also`: a second one with it (the two sides of the crowd). */
static struct effect { uint32_t command, file, also; } *effects;
static unsigned effect_count;
/* The race's most frequent effects, kept in RAM (plan row 41): the arcade's sound log of the scripted Beginner race,
 * kit notes played 3 to 34 times (tyre skids, scrapes, bumps), about 155 KB. Loaded resident (WAV64_STREAMING_NONE:
 * VADPCM stays compressed, the mixer decodes it in place), so playing them streams nothing; the mixer keeps each
 * channel's decoder state, so one file plays on several channels at once. The console's race spent 8.7 ms a frame
 * on the effects, streamed. By their files: 0b is 0c too, 10 is 19, 17 is 1f, 18 is 20. */
static const uint32_t resident_keys[] = { 0x9e247f, 0x9e0b7f, 0x9e257f, 0x9e077f, 0x9e107f, 0x9e137f, 0x9e187f, 0x9e127f,
                                          0x9e177f, 0x9e067f };
#define RESIDENT (sizeof resident_keys / sizeof resident_keys[0])
static wav64_t *resident[RESIDENT];
static int saturn;   /* sound_saturn */

static int cmp_u32(const void *a, const void *b) {   /* an effect by its command, its first member */
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* The mixer asks for a layer's samples (8-bit signed, looping: wpos is within it): from RAM, as its reads are a few
 * bytes each, thousands a second (a cartridge DMA each slowed the race to a crawl). Only for the check below: the
 * layers play resident (waveform_t.mem: the RSP reads engine.data itself, without the CPU's work per mixing round
 * that a streamed channel costs). */
static void engine_read(void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking) {
    (void)seeking;
    const unsigned l = (unsigned)(uintptr_t)ctx;
    memcpy(samplebuffer_append(sbuf, wlen), engine.data + engine.at[l] + wpos, (size_t)wlen);
}

static uint32_t be32p(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void engine_load(void) {
    int size = 0;
    engine.data = asset_load("rom:/engine.eng", &size);
    if (!engine.data) { debugf("SOUND no engine\n"); return; }
    FILE *f = fmemopen(engine.data, (size_t)size, "rb");
    uint8_t head[16];
    if (fread(head, 1, 8, f) != 8 || be32p(head) != 0x454e4731 || be32p(head + 4) != ENGINE_LAYERS) { fclose(f); return; }
    for (unsigned l = 0; l < ENGINE_LAYERS; ++l) {
        if (fread(head, 1, 16, f) != 16) { fclose(f); return; }
        const unsigned rows = (unsigned)head[0] << 8 | head[1];
        const uint32_t frames = be32p(head + 4), loop = be32p(head + 8);
        engine.at[l] = be32p(head + 12);
        engine.rows[l] = rows;
        engine.row[l] = malloc(rows * sizeof(engine_row_t));
        uint8_t r[8];
        float top = 0;
        for (unsigned i = 0; i < rows; ++i) {
            if (fread(r, 1, 8, f) != 8) { fclose(f); return; }
            const uint32_t bits = be32p(r);
            memcpy(&engine.row[l][i].hz, &bits, 4);
            engine.row[l][i].level = sqrtf((r[4] * r[4] + r[5] * r[5]) / 2.0f);   /* its two sides, as loud in one */
            if (engine.row[l][i].hz > top) top = engine.row[l][i].hz;
        }
        engine.wave[l] = (waveform_t){ .name = "engine", .bits = 8, .channels = 1, .frequency = engine.row[l][rows - 1].hz,
                                       .len = (int)frames, .loop_len = (int)(frames - loop), .read = engine_read,
                                       .ctx = (void *)(uintptr_t)l, .mem = engine.data + engine.at[l] };
        mixer_ch_set_limits(ENGINE_CH + l, 8, top, 0);
    }
    fclose(f);
    data_cache_hit_writeback(engine.data, (unsigned long)size);   /* the RSP reads the samples from RDRAM */
    engine.up = 1;
#ifdef SOUND_ENGINE_CHECK
    /* Each layer mixed streamed, then resident, from a fresh start at its middle row: the same samples. */
    static int16_t a[2 * 2048] __attribute__((aligned(16))), b[2 * 2048] __attribute__((aligned(16)));
    for (unsigned k = 0; k < 2 * ENGINE_LAYERS; ++k) {   /* twice: the mixer's first round after mixer_init differs */
        const unsigned l = k % ENGINE_LAYERS;
        int worst = 0;
        for (int pass = 0; pass < 2; ++pass) {
            waveform_t w = engine.wave[l];
            if (!pass) w.mem = NULL;
            mixer_ch_play(ENGINE_CH, &w);
            mixer_ch_set_freq(ENGINE_CH, engine.row[l][engine.rows[l] / 2].hz);
            mixer_ch_set_vol(ENGINE_CH, 1.0f, 1.0f);
            mixer_poll(pass ? b : a, 2048);
            mixer_ch_stop(ENGINE_CH);
        }
        for (unsigned i = 0; i < 2 * 2048; ++i) { const int d = abs(a[i] - b[i]); if (d > worst) worst = d; }
        debugf("SOUND engine check: layer %u at %.0f Hz, worst difference %d\n", l, (double)engine.row[l][engine.rows[l] / 2].hz, worst);
    }
#endif
    debugf("SOUND engine: %u layers\n", ENGINE_LAYERS);
}

static unsigned muted;   /* sound_mute */
static float engine_volume = 1.0f;
void sound_engine_volume(unsigned level) { engine_volume = level == 0 ? 1.0f : level == 1 ? 0.4f : 0.0f; }   /* low: 8 dB down */
/* The kit's notes (9exx) that a car makes, at the engines' volume: the rest are the course's, the signal's, the pit
 * crew's and the menus'. By the arcade's sound test (tools/sound_names.py): crashes 00 07 08 09 0a 15 16 1b 27, SPIN 06,
 * WALLRUB 0b 0c, SANDRUN 0f, PASS 10 14 17 18 1e 1f 20 26 28, TIRE SKID 13 24 25, PILON CRASH 1d; 19, a bump, has no
 * name there. */
#define NOTE(n) (UINT64_C(1) << (n))
static const uint64_t car_notes =
    NOTE(0x00) | NOTE(0x07) | NOTE(0x08) | NOTE(0x09) | NOTE(0x0a) | NOTE(0x15) | NOTE(0x16) | NOTE(0x1b) | NOTE(0x27) |
    NOTE(0x06) | NOTE(0x0b) | NOTE(0x0c) | NOTE(0x0f) | NOTE(0x10) | NOTE(0x14) | NOTE(0x17) | NOTE(0x18) | NOTE(0x1e) |
    NOTE(0x1f) | NOTE(0x20) | NOTE(0x26) | NOTE(0x28) | NOTE(0x13) | NOTE(0x24) | NOTE(0x25) | NOTE(0x1d) | NOTE(0x19);
static int effects_off, rain_on;   /* sound_effects_enable; sound_rain, whatever the first says */
void sound_mute(unsigned parts) {
    muted = parts;
    if (parts & SOUND_MUTE_ENGINE) sound_engine_off();
}

void sound_engine_off(void) {
    memset(engine.controls, 0, sizeof engine.controls);
    for (unsigned l = 0; l < ENGINE_LAYERS; ++l)
        if (engine.playing[l]) { mixer_ch_stop(ENGINE_CH + l); engine.playing[l] = 0; }
}

/* update_engines (upstream sfx.c engine_words): each layer's row from the controllers, once a frame. */
static void engine_update(void) {
    if (!engine.up || (muted & SOUND_MUTE_ENGINE) || effects_off) return;
    const unsigned rpm = engine.controls[0x17] & 127, slip = engine.controls[0x19] & 15, skid = engine.controls[0x37] & 15;
    for (unsigned l = 0; l < ENGINE_LAYERS; ++l) {
        unsigned row = rpm, level_row = rpm;
        if (l == 6) level_row = engine.controls[0x34] & 127;
        else if (l == 7) level_row = engine.controls[0x35] & 127;
        else if (l == 8) row = level_row = slip;
        else if (l == 9) row = level_row = skid;
        const int ch = ENGINE_CH + (int)l;
        const float volume = engine_volume * (0.501f / 255.0f);
        const float level = engine.row[l][level_row < engine.rows[l] ? level_row : 0].level;
        /* Off, or at most 1/255 (most rpm layers outside their band, the opponents' with none near):
         * not mixed at all, as mixing a channel costs the same at any volume. */
        if (!row || volume == 0.0f || row >= engine.rows[l] || level <= 1.0f) {
            if (engine.playing[l]) { mixer_ch_stop(ch); engine.playing[l] = 0; }
            continue;
        }
        if (!engine.playing[l] || !mixer_ch_playing(ch)) { mixer_ch_play(ch, &engine.wave[l]); engine.playing[l] = 1; }
        mixer_ch_set_freq(ch, engine.row[l][row].hz);
        /* 6 dB down: 3 for the recordings' 3 dB (tools/soundtest_assets.py, GAIN_DB), 3 more (the author, 18 December). */
        mixer_ch_set_vol(ch, level * volume, level * volume);
    }
}

/* The mixing rate, the recordings' (tools/soundtest_assets.py, RESAMPLE) and the engine layers' cut-off
 * (tools/render_audio/engine_layers.cpp keeps 22,050 Hz for the engine's fast layers): 32 kHz, up to 16 kHz.
 * 22,050 Hz was tried for speed and sounded dull on the console. */
#ifndef SOUND_RATE
#define SOUND_RATE 32000
#endif
#define SOUND_ASSET_RATE SOUND_RATE
void sound_init(void) {
#ifdef SOUND_OFF
    debugf("SOUND off\n"); return;   /* no audio at all: to measure what sound costs (GAMEFLAGS=-DSOUND_OFF) */
#endif
    audio_init(SOUND_RATE, 4);
    mixer_init(ECHO_CH + 1);
    wav64_init_compression(2);
    /* The recordings are at this rate (tools/soundtest_assets.py resamples them): played as they are. */
    for (int ch = 0; ch < ENGINE_CH; ++ch) mixer_ch_set_limits(ch, 16, SOUND_ASSET_RATE, 0);
    mixer_ch_set_limits(RAIN_CH, 16, SOUND_ASSET_RATE, 0);
    mixer_ch_set_limits(TORNADO_CH, 16, 11025, 0);
    room_reverb_init(ECHO_CH);
    mixer_set_vol(0.8f);
    engine_load();
    /* The effects the index lists: sfx/eCCCCCC.wav64, CCCCCC the command, unless one follows the title, with a second
     * recording perhaps (tools/soundtest_assets.py). */
    FILE *f = fopen("rom:/index.txt", "r");
    if (!f) { debugf("SOUND no index: silent\n"); return; }
    char line[160];
    unsigned room = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = strstr(line, "sfx/e");
        if (line[0] != 'S' || !p) continue;
        if (effect_count == room) effects = realloc(effects, (room = room ? room * 2 : 128) * sizeof *effects);
        struct effect *const e = &effects[effect_count++];
        e->command = e->file = (uint32_t)strtoul(p + 5, NULL, 16);
        e->also = 0;
        for (int k = 0; k < 3 && p; ++k) p = strchr(p + 1, '\t');   /* past the path, the loops and the title */
        if (p) { e->command = (uint32_t)strtoul(p + 1, &p, 16); e->also = (uint32_t)strtoul(p, NULL, 16); }
    }
    fclose(f);
    qsort(effects, effect_count, sizeof *effects, cmp_u32);
    for (unsigned i = 0; i < RESIDENT; ++i) {
        const struct effect *const e = bsearch(&resident_keys[i], effects, effect_count, sizeof *effects, cmp_u32);
        if (!e || e->file != resident_keys[i]) continue;
        char path[40];
        snprintf(path, sizeof path, "rom:/sfx/e%06lx.wav64", (unsigned long)resident_keys[i]);
        resident[i] = wav64_load(path, &(wav64_loadparms_t){ .streaming_mode = WAV64_STREAMING_NONE });
    }
    debugf("SOUND %u effects\n", effect_count);
}

static int music_off;

static void echo_stop(void) {
    room_reverb_stop();
    mixer_ch_set_vol(MUSIC_CH, 1, 1);
}

void sound_music_enable(int on) {
    music_off = !on;
    if (music_off && music) { mixer_ch_stop(MUSIC_CH); wav64_close(music); music = NULL; echo_stop(); }
}

void sound_music_echo(int on) {
    echo_on = on;
    if (!on) echo_stop();
}

/* The Saturn's soundtrack: its pieces under the numbers of the arcade's they stand for (tools/saturn_assets.py), in the
 * ROM that has it (Makefile game-saturn). The program is the same in both. */
int sound_saturn_there(void) {
    static int there = -1;
    if (there < 0) { FILE *f = fopen("rom:/saturn/t03.wav64", "rb"); there = f != NULL; if (f) fclose(f); }
    return there;
}
void sound_saturn(int on) { saturn = on && sound_saturn_there(); }

/* A race piece's repeats are stored once (tools/music_repeats.py, tNN.jmp beside it): the mixer sees the piece as it is
 * played, and its reads go where the jumps lead, the decoder running on (each jump lands on a skip point, after samples
 * like those before it). libdragon's reader finds its place by itself but where it is told that it seeks. */
static struct { WaveformRead read; music_jump_t jump[MUSIC_JUMPS]; unsigned count, next; int at; } cuts;
static void cut_read(void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking) {   /* in frames of 16 samples */
    if (seeking) { cuts.next = 0; cuts.at = wpos; }   /* the start, or the loop's: before every jump */
    do {
        if (cuts.next < cuts.count && cuts.at == cuts.jump[cuts.next].at / 16) {
            cuts.at = cuts.jump[cuts.next++].to / 16;
            seeking = true;
        }
        int n = wlen;
        if (cuts.next < cuts.count && n > cuts.jump[cuts.next].at / 16 - cuts.at) n = cuts.jump[cuts.next].at / 16 - cuts.at;
        cuts.read(ctx, sbuf, cuts.at, n, seeking);
        cuts.at += n; wlen -= n; seeking = false;
    } while (wlen > 0);
}
static void cuts_load(const char *piece, waveform_t *wave) {
    char path[40];
    cuts.count = 0;
    snprintf(path, sizeof path, "%.*s.jmp", (int)(strrchr(piece, '.') - piece), piece);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint32_t head[2];   /* big-endian, as the CPU reads it: the length as played, the jumps */
    if (fread(head, 4, 2, f) == 2 && head[1] <= MUSIC_JUMPS && fread(cuts.jump, sizeof *cuts.jump, head[1], f) == head[1] && head[1]) {
        cuts.count = head[1];
        cuts.read = wave->read;
        wave->read = cut_read;
        wave->loop_len = (int)head[0] - (wave->len - wave->loop_len);
        wave->len = (int)head[0];
    }
    fclose(f);
}

void sound_music_piece(unsigned track, int loops) {
    if (music_off) return;
#ifdef SOUND_NO_MUSIC
    (void)track; (void)loops; return;
#endif
    if (music) { mixer_ch_stop(MUSIC_CH); wav64_close(music); music = NULL; }
    echo_stop();
    /* The channel's ring freed for the new piece: the race pieces are VADPCM, the rest ULC, and libdragon's mixer
     * (39d0d60) kept a ULC ring big enough for VADPCM, then checked it with the old stream's whole-frame margin in
     * VADPCM's 9-byte units: "samplebuffer too small for margin" on the console, select to race. Changing the
     * channel's limits is the mixer's way to free its ring (reallocated on play, a few times a game). */
    mixer_ch_set_limits(MUSIC_CH, 16, SOUND_ASSET_RATE, 8);
    mixer_ch_set_limits(MUSIC_CH, 16, SOUND_ASSET_RATE, 0);
    char path[40];
    FILE *f = NULL;
    if (saturn) {   /* pieces it does not have: the arcade's */
        snprintf(path, sizeof path, "rom:/saturn/t%02u.wav64", track);
        if ((f = fopen(path, "rb"))) fclose(f);
    }
    if (!f) snprintf(path, sizeof path, "rom:/music/t%02u.wav64", track);
    debugf("SOUND %s\n", path);
    music = wav64_load(path, NULL);
    if (!music) return;
    cuts_load(path, &music->wave);
    /* A race piece's file has its own loop, after the intro: wav64_set_loop would make it the whole file. */
    if (!loops || !music->wave.loop_len) wav64_set_loop(music, loops);
    wav64_play(music, MUSIC_CH);
    /* in step: both from sample 0 (ULC pieces: none); the music itself softer, further away in the cave */
    if (echo_on && room_reverb_start(path, loops, cuts.jump, cuts.count)) mixer_ch_set_vol(MUSIC_CH, 0.7f, 0.7f);
}

/* The piece just started, silent until sound_music_release starts it again from its first sample: its buffers are
 * allocated already (the attract: its music starts with its first picture). */
void sound_music_hold(void) { if (music) mixer_ch_stop(MUSIC_CH); }
void sound_music_release(void) { if (music) wav64_play(music, MUSIC_CH); }

/* The tornado's roar by how near it is (race_tornado_near): its loop read when it first is, 25 KB, and kept till it goes. */
void sound_tornado(float near) {
#ifdef SOUND_OFF
    (void)near;
#else
    static wav64_t *roar;
    if (near <= 0 || effects_off) {
        if (roar) { mixer_ch_stop(TORNADO_CH); wav64_close(roar); roar = NULL; }
        return;
    }
    if (!roar && !(roar = wav64_load("rom:/tornado.wav64", &(wav64_loadparms_t){ .streaming_mode = WAV64_STREAMING_NONE }))) return;
    if (!mixer_ch_playing(TORNADO_CH)) { wav64_set_loop(roar, true); wav64_play(roar, TORNADO_CH); }
    const float vol = 0.9f * fminf(1, near * 1.5f);
    mixer_ch_set_vol(TORNADO_CH, vol, vol);
#endif
}

/* The rain weather's loop (tools/rain_sound.py: synthesized, about 72 KB), resident: VADPCM decoded in place by the
 * RSP, nothing streamed. Loaded as the rain is first heard; let go when it stops, so a dry race holds none of it. */
void sound_rain(int how) {
    rain_on = how;
#ifndef SOUND_OFF
    static wav64_t *rain;
    static float level;
    static uint64_t last;
    if (!how || effects_off) {
        if (rain) { mixer_ch_stop(RAIN_CH); wav64_close(rain); rain = NULL; }
        return;
    }
    if (!rain && !(rain = wav64_load("rom:/rain.wav64", &(wav64_loadparms_t){ .streaming_mode = WAV64_STREAMING_NONE })))
        return;
    wav64_set_loop(rain, true);
    const float to = how == SOUND_RAIN_COVERED ? 0.08f : 0.30f, step = TIMER_MICROS_LL(get_ticks() - last) * (0.22e-6f / 0.33f);
    last = get_ticks();
    if (!mixer_ch_playing(RAIN_CH)) { wav64_play(rain, RAIN_CH); level = to; }
    level = to > level ? fminf(to, level + step) : fmaxf(to, level - step);
    mixer_ch_set_vol(RAIN_CH, level, level);
#endif
}

static void fx_play(wav64_t *wave, unsigned slot, float volume) {
    wav64_play(wave, FX_CH + (int)slot);
    mixer_ch_set_vol(FX_CH + (int)slot, volume, volume);
}

/* A recording (sfx/eCCCCCC.wav64) on a free channel, else the one that started first. */
static void play_effect(uint32_t file, float volume) {
    if ((muted & SOUND_MUTE_EFFECTS) || effects_off) return;
    unsigned slot = FX_VOICES;
    const wav64_t *res = NULL;
    for (unsigned i = 0; i < RESIDENT && !res; ++i) if (resident_keys[i] == file) res = resident[i];
    /* A free channel that last played this effect has it open still: no file opened mid-race. */
    for (unsigned i = 0; i < FX_VOICES; ++i)
        if (fx[i] && fx_file[i] == file && !mixer_ch_playing(FX_CH + i)) {
            fx_play(fx[i], i, volume);
            fx_started[i] = ++play_clock;
            return;
        }
    for (unsigned i = 0; i < FX_VOICES && slot == FX_VOICES; ++i)
        if (!mixer_ch_playing(FX_CH + i)) slot = i;
    if (slot == FX_VOICES) {
        slot = 0;
        for (unsigned i = 1; i < FX_VOICES; ++i) if (fx_started[i] < fx_started[slot]) slot = i;
    }
    if (res) {   /* resident: the channel only; a file it holds open stays for its next play */
        fx_play((wav64_t *)res, slot, volume);
        fx_started[slot] = ++play_clock;
        return;
    }
    if (fx[slot]) { mixer_ch_stop(FX_CH + slot); wav64_close(fx[slot]); fx[slot] = NULL; }
    char path[40];
    snprintf(path, sizeof path, "rom:/sfx/e%06lx.wav64", (unsigned long)file);
    fx[slot] = wav64_load(path, NULL);
    if (!fx[slot]) return;
    fx_play(fx[slot], slot, volume);
    fx_file[slot] = file;
    fx_started[slot] = ++play_clock;
}

static void effects_stop(void) {
    for (unsigned i = 0; i < FX_VOICES; ++i) if (mixer_ch_playing(FX_CH + i)) mixer_ch_stop(FX_CH + i);
}

void sound_trim(void) {
#ifndef SOUND_OFF
    for (int i = 0; i < FX_VOICES; ++i) {
        if (mixer_ch_playing(FX_CH + i)) continue;
        if (fx[i]) { wav64_close(fx[i]); fx[i] = NULL; }
        mixer_ch_set_limits(FX_CH + i, 16, 0, 8);   /* another limit, then its own: its ring goes (sound_music_piece) */
        mixer_ch_set_limits(FX_CH + i, 16, 0, 0);
    }
#endif
}

void sound_effects_enable(int on) {
    effects_off = !on;
#ifndef SOUND_OFF
    if (!effects_off) { sound_rain(rain_on); return; }
    const int rain = rain_on;   /* kept: back with the effects */
    effects_stop();
    sound_engine_off();
    sound_rain(0);
    rain_on = rain;
#endif
}

void sound_stop(void) {
#ifndef SOUND_OFF
    if (music) { mixer_ch_stop(MUSIC_CH); wav64_close(music); music = NULL; }
    echo_stop();
    effects_stop();
    sound_engine_off();
    sound_rain(0);
#endif
}

void sound_command(uint32_t command) {
#ifdef SOUND_OFF
    (void)command; return;
#endif
    if ((command >> 16) == 0xbe) {   /* a controller: the engine's are read once a frame (engine_update) */
        const unsigned c = command >> 8 & 0xff;
        if (c < sizeof engine.controls) engine.controls[c] = command & 0xff;
        if (c == 0x50 && (command & 0xff) != 0x7d && (command & 0xff) != 0x7e) sound_engine_off();   /* be50xx: all, the engine too */
        if (c != 0x50) return;
    }
    for (unsigned i = 0; i < sizeof nm_music_map / sizeof nm_music_map[0]; ++i)
        if (nm_music_map[i].command == command) {
            debugf("SOUND %06lx: music t%02u\n", (unsigned long)command, nm_music_map[i].track);
            sound_music_piece(nm_music_map[i].track, nm_music_map[i].loops);
            return;
        }
    /* Kit notes come as 9exx (velocity 127) or 9exxvv: the index's 9exx7f at vv/127 (the tyre skid's 9e135f). */
    uint32_t key = command <= 0xffff ? command << 8 | 0x7f : command;
    float volume = 1.0f;
    if (key >> 16 == 0x9e) {
        volume = (key & 0x7f) / 127.0f; key |= 0x7f;
        if (car_notes >> (key >> 8 & 63) & 1) volume *= engine_volume;
        if (volume == 0.0f) return;   /* off: no channel taken */
    }
    const struct effect *const e = bsearch(&key, effects, effect_count, sizeof *effects, cmp_u32);
    if (e) {
        static unsigned logged;
        if (logged++ < 16 || key >> 16 == 0xae) debugf("SOUND %06lx: effect\n", (unsigned long)key);
        play_effect(e->file, volume);
        if (e->also) play_effect(e->also, volume);
    }
}

/* The pause: the mixer stands still with everything in it (the race's sound goes on from there), and the output gets
 * the drum loop straight from its file (pause.raw: 16-bit mono at SOUND_RATE, one bar), or silence without one. */
static int paused;
static FILE *pause_file;
void sound_pause(int on) {
    paused = on;
    if (on && music_off) return;   /* MUSIC OFF: the pause is silent too */
    if (on) pause_file = fopen("rom:/pause.raw", "rb");
    else if (pause_file) { fclose(pause_file); pause_file = NULL; }
}
static void pause_feed(void) {
    while (audio_can_write()) {
        short *out = audio_write_begin();
        const int n = audio_get_buffer_length();
        int16_t mono[256];
        for (int i = 0, got; i < n; i += got) {
            const int want = n - i < 256 ? n - i : 256;
            got = pause_file ? (int)fread(mono, 2, (size_t)want, pause_file) : 0;
            if (!got && pause_file) { rewind(pause_file); got = (int)fread(mono, 2, (size_t)want, pause_file); }
            if (!got) { memset(mono, 0, sizeof mono); got = want; }
            for (int k = 0; k < got; ++k) out[2 * (i + k)] = out[2 * (i + k) + 1] = mono[k];
        }
        audio_write_end();
    }
}

unsigned sound_underruns;
unsigned sound_gap_ms;

/* The output's buffers refilled: mixed ahead as far as they hold (about 160 ms in buffers of 16). Counts the times they
 * had all played (a click), and the longest wait between two refills (the report's `gap`).
 * libdragon's mixer_try_play stops after a buffer or two when the RSP has yet to finish the ones before: a screen that
 * drew a frame in 45 ms got 16 ms of sound for it, over and over (the settings screen's stutter, 23 December). So
 * while few are queued it is asked again, the RSP mixing meanwhile, for a few ms at most. */
enum { SOUND_LOW = 5, SOUND_WAIT_US = 4000 };
void sound_top_up(void) {
#ifndef SOUND_OFF
    static uint64_t last;
    static int started;
    const uint64_t now = get_ticks();
    if (paused) { last = now; pause_feed(); return; }
    if (started) {
        /* Dry: the audio interface idle. (The buffer played last still counts as queued: a queue of 0 is never seen.) */
        if (!(*(volatile uint32_t *)0xA450000C & 1u << 30)) ++sound_underruns;
        const unsigned gap = TIMER_MICROS(now - last) / 1000;
        if (gap > sound_gap_ms) sound_gap_ms = gap;
    }
    started = 1;
    last = now;
    if (echo_on) room_reverb_feed();
    do mixer_try_play();
    while (audio_get_queued_buffers() < SOUND_LOW && TIMER_MICROS(get_ticks() - now) < SOUND_WAIT_US);
#endif
}

void sound_idle(void) {
#ifndef SOUND_OFF
    if (echo_on && !paused) room_reverb_idle();
#endif
}

void sound_update(void) {
#ifndef SOUND_OFF
    engine_update();
    sound_top_up();
#endif
}
