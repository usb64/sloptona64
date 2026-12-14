/* The game's sound: the arcade's sound board commands (the 24-bit words the
 * native game sends, as the arcade's program sends them to its sound CPU)
 * played from recordings of the board's own output, rendered from your ROM
 * set at build time (tools/render_audio, tools/soundtest_assets.py;
 * docs/audio.md):
 *  - a music start (ae10xx, upstream's include/audio/music_map.h) streams its
 *    recording on channels 0-1, looping when the piece loops;
 *  - an effect, announcer phrase or kit note with a recording plays it on a
 *    free pair of channels 2..15 (the oldest one when all are busy);
 *  - commands without a recording do nothing yet: chiefly the engine and
 *    the tyre slip, which the board plays from its tables as continuous
 *    layers (the next audio step). */
#include <libdragon.h>
#include <string.h>
#include "sound.h"
#include "audio/music_map.h"

#define MUSIC_CH 0
#define FX_PAIRS 7

static wav64_t *music;
static wav64_t *fx[FX_PAIRS];
static uint32_t fx_started[FX_PAIRS], fx_command[FX_PAIRS], play_clock;
static uint32_t *effects;          /* commands with a recording, sorted */
static unsigned effect_count;

static int cmp_u32(const void *a, const void *b) {
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

void sound_init(void) {
#ifdef SOUND_OFF
    debugf("SOUND off\n"); return;   /* no audio at all: to measure what sound costs (GAMEFLAGS=-DSOUND_OFF) */
#endif
    audio_init(32000, 4);   /* a quarter less to mix than at 44.1 kHz */
    mixer_init(2 + 2 * FX_PAIRS);
    wav64_init_compression(2);
    /* The recordings are at this rate (tools/soundtest_assets.py resamples them): played as they are. */
    for (int ch = 0; ch < 2 + 2 * FX_PAIRS; ++ch) mixer_ch_set_limits(ch, 16, 32000, 0);
    mixer_set_vol(0.8f);
    /* The effects the index lists: sfx/eCCCCCC.wav64, CCCCCC the command. */
    FILE *f = fopen("rom:/index.txt", "r");
    if (!f) { debugf("SOUND no index: silent\n"); return; }
    char line[160];
    unsigned room = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = strstr(line, "sfx/e");
        if (line[0] != 'S' || !p) continue;
        if (effect_count == room) effects = realloc(effects, (room = room ? room * 2 : 128) * sizeof *effects);
        effects[effect_count++] = (uint32_t)strtoul(p + 5, NULL, 16);
    }
    fclose(f);
    qsort(effects, effect_count, sizeof *effects, cmp_u32);
    debugf("SOUND %u effects\n", effect_count);
}

static int music_off;

void sound_music_enable(int on) {
    music_off = !on;
    if (music_off && music) { mixer_ch_stop(MUSIC_CH); wav64_close(music); music = NULL; }
}

static void play_music(unsigned track, int loops) {
    if (music_off) return;
#ifdef SOUND_NO_MUSIC
    (void)track; (void)loops; return;
#endif
    if (music) { mixer_ch_stop(MUSIC_CH); wav64_close(music); music = NULL; }
    char path[40];
    snprintf(path, sizeof path, "rom:/music/t%02u.wav64", track);
    music = wav64_load(path, NULL);
    if (!music) return;
    wav64_set_loop(music, loops);
    wav64_play(music, MUSIC_CH);
}

static void play_effect(uint32_t command) {
    unsigned slot = FX_PAIRS;
    /* A free pair that last played this effect has it open still: no file opened mid-race. */
    for (unsigned i = 0; i < FX_PAIRS; ++i)
        if (fx[i] && fx_command[i] == command && !mixer_ch_playing(2 + 2 * i)) {
            wav64_play(fx[i], 2 + 2 * i);
            fx_started[i] = ++play_clock;
            return;
        }
    for (unsigned i = 0; i < FX_PAIRS && slot == FX_PAIRS; ++i)
        if (!fx[i] || !mixer_ch_playing(2 + 2 * i)) slot = i;
    if (slot == FX_PAIRS) {
        slot = 0;
        for (unsigned i = 1; i < FX_PAIRS; ++i) if (fx_started[i] < fx_started[slot]) slot = i;
    }
    if (fx[slot]) { mixer_ch_stop(2 + 2 * slot); wav64_close(fx[slot]); fx[slot] = NULL; }
    char path[40];
    snprintf(path, sizeof path, "rom:/sfx/e%06lx.wav64", (unsigned long)command);
    fx[slot] = wav64_load(path, NULL);
    if (!fx[slot]) return;
    wav64_play(fx[slot], 2 + 2 * slot);
    fx_command[slot] = command;
    fx_started[slot] = ++play_clock;
}

void sound_command(uint32_t command) {
#ifdef SOUND_OFF
    (void)command; return;
#endif
    for (unsigned i = 0; i < sizeof nm_music_map / sizeof nm_music_map[0]; ++i)
        if (nm_music_map[i].command == command) {
            debugf("SOUND %06lx: music t%02u\n", (unsigned long)command, nm_music_map[i].track);
            play_music(nm_music_map[i].track, nm_music_map[i].loops);
            return;
        }
    /* Kit notes come as 9exx at velocity 127 (the index's 9exx7f). */
    const uint32_t key = command <= 0xffff ? command << 8 | 0x7f : command;
    if (bsearch(&key, effects, effect_count, sizeof *effects, cmp_u32)) {
        static unsigned logged;
        if (logged++ < 16) debugf("SOUND %06lx: effect\n", (unsigned long)key);
        play_effect(key);
    }
}

void sound_update(void) {
#ifndef SOUND_OFF
    mixer_try_play();
#endif
}
