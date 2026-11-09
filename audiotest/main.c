/* sloptona64 audio test ROM.
 *
 * Plays tools/mpcm_check's synthetic MultiPCM scenarios through the N64 audio
 * path (src/audio/mpcm.c on src/audio/mpcm_mixer.c: libdragon's RSP mixer,
 * sample data by DMA from the cartridge), renders the mixer's output into RAM
 * and compares its loudness, 20 ms window by window, with what the host
 * computed: MAME's sample-accurate MultiPCM, and the host model of this
 * engine. No game data: the sample ROMs are synthetic.
 *
 * Prints "AUDIOTEST END pass=N fail=M". Also reports the time spent in the
 * mixer (CPU and RSP) per second of audio. */
#include <libdragon.h>
#include <math.h>
#include "mpcm_mixer.h"
#include "audiotest_data.h"

#define OUT_RATE 44100
#define CHUNK 512
/* Windows quieter than this (dBFS, either reference) are not compared. */
#define FLOOR_DB (-50.0)
/* Largest loudness difference allowed per window, dB. */
#define LIMIT_DB 1.5

static void log_line(const char *format, ...) {
    char line[200];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    printf("%s\n", line);
    console_render();
}

static uint8_t slot_code(unsigned slot) { return (uint8_t)((slot / 7) * 8 + slot % 7); }

/* Windows holding a key-on: the N64 applies a write at its next control
 * block, so an attack can land up to one block (1.4 ms) later than in the
 * references. Within such a window that is a timing offset, not a level
 * error, and the limit is looser. */
#define LIMIT_TRANSIENT_DB 3.0

static int run(const at_scenario_t *sc, int16_t *buffer, uint32_t resident_budget) {
    const mpcm_mixer_config_t config = { { "rom:/pcm0.bin", "rom:/pcm1.bin" }, AT_CLOCK, 0, 30, resident_budget };
    if (mpcm_mixer_init(&config)) { log_line("  %s: engine init failed", sc->name); return 0; }
    const double out_rate = audio_get_frequency(), chip_rate = AT_CLOCK / 224.0;
    const double window = 893.0 / chip_rate * out_rate; /* the host's 893 chip samples */
    double *energy = calloc(sc->windows + 1, sizeof(double));
    uint32_t *count = calloc(sc->windows + 1, sizeof(uint32_t));
    double debt = 0;
    uint64_t at = 0, poll_ticks = 0;
    uint32_t w = 0;
    for (uint32_t block = 0; block < sc->blocks; ++block) {
        for (; w < sc->write_count && sc->writes[w].block == block; ++w) {
            const at_write_t *x = &sc->writes[w];
            mpcm_mixer_write(x->chip, 1, slot_code(x->slot));
            mpcm_mixer_write(x->chip, 2, x->reg);
            mpcm_mixer_write(x->chip, 0, x->data);
        }
        debt += 64.0 / chip_rate * out_rate;
        int n = (int)debt & ~1;
        debt -= n;
        while (n > 0) {
            const int k = n < CHUNK ? n : CHUNK;
            const uint64_t t0 = get_ticks();
            mixer_poll(buffer, k);
            poll_ticks += get_ticks() - t0;
            for (int i = 0; i < k; ++i, ++at) {
                const uint32_t win = (uint32_t)((double)at / window);
                if (win > sc->windows) continue;
                const double l = buffer[2 * i] / 32768.0, r = buffer[2 * i + 1] / 32768.0;
                energy[win] += 0.5 * (l * l + r * r);
                ++count[win];
            }
            n -= k;
        }
    }
    double worst_engine = 0, worst_mame = 0, worst_transient = 0;
    uint32_t compared = 0;
    for (uint32_t i = 0; i < sc->windows; ++i) {
        if (!count[i]) continue;
        bool transient = false;
        for (uint32_t k = 0; k < sc->write_count; ++k) {
            const at_write_t *x = &sc->writes[k];
            if (x->reg != 4 || !(x->data & 0x80)) continue;
            const uint32_t win = (uint32_t)(x->block * 64.0 / 893.0);
            if (win == i || win + 1 == i) transient = true;
        }
        const double got = sqrt(energy[i] / count[i]);
        const double e = sc->rms_engine[i], m = sc->rms_mame[i];
        if (20 * log10(e + 1e-12) < FLOOR_DB || 20 * log10(m + 1e-12) < FLOOR_DB) continue;
        const double de = fabs(20 * log10((got + 1e-12) / e)), dm = fabs(20 * log10((got + 1e-12) / m));
        if (transient) { if (dm > worst_transient) worst_transient = dm; ++compared; continue; }
        if (de > worst_engine) worst_engine = de;
        if (dm > worst_mame) worst_mame = dm;
        ++compared;
    }
    const mpcm_mixer_stats_t st = mpcm_mixer_stats();
    const double seconds = (double)at / out_rate;
    const double load = (double)TIMER_MICROS(poll_ticks) / 1e6 / seconds * 100.0;
    const double engine = (double)TIMER_MICROS(st.engine_ticks) / 1e6 / seconds * 100.0;
    const int ok = compared > 0 && worst_mame <= LIMIT_DB && worst_transient <= LIMIT_TRANSIENT_DB;
    log_line("  %s: %lu windows, worst vs MAME %.2f dB (key-on windows %.2f), vs host model %.2f dB; "
             "%lu ch, %lu resident, %lu streamed; mixer %.1f%% (engine %.1f%%) %s",
             sc->name, (unsigned long)compared, worst_mame, worst_transient, worst_engine,
             (unsigned long)st.peak_channels, (unsigned long)st.resident_loads, (unsigned long)st.streamed,
             load, engine, ok ? "PASS" : "FAIL");
    free(energy); free(count);
    mpcm_mixer_close();
    return ok;
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_RESAMPLE);
    console_init();
    console_set_render_mode(RENDER_MANUAL);
    dfs_init(DFS_DEFAULT_LOCATION);
    audio_init(OUT_RATE, 4);
    mixer_init(32);
    log_line("sloptona64 audiotest: output %d Hz", audio_get_frequency());
    /* The RSP writes the mix to RAM: an uncached buffer, read directly. */
    int16_t *buffer = malloc_uncached_aligned(16, CHUNK * 2 * sizeof(int16_t));
    unsigned pass = 0, fail = 0;
    /* Each scenario twice: samples resident in RDRAM (how the game plays its
     * effects), then streamed from the cartridge (the fallback). */
    static const uint32_t budgets[] = { 1024 * 1024, 0 };
    for (size_t b = 0; b < 2; ++b) {
        log_line("%s:", budgets[b] ? "resident samples" : "streamed from the cartridge");
        for (size_t i = 0; i < sizeof(at_scenarios) / sizeof(at_scenarios[0]); ++i) {
            if (run(&at_scenarios[i], buffer, budgets[b])) ++pass; else ++fail;
        }
    }
    log_line("AUDIOTEST END pass=%u fail=%u", pass, fail);
    for (;;) console_render();
}
