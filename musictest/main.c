/* sloptona64 music cost test: plays each rom:/m*.wav64 through the mixer for a
 * while and reports the time spent mixing (CPU + RSP decode/mix) per second of
 * audio, for choosing the music codec. Built locally from ROM-derived files
 * (build/romdata): never distributed. */
#include <libdragon.h>

static void log_line(const char *f, ...) {
    char b[160]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    printf("%s\n", b); console_render();
}

int main(void) {
    debug_init_isviewer(); debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_RESAMPLE);
    console_init(); console_set_render_mode(RENDER_MANUAL);
    dfs_init(DFS_DEFAULT_LOCATION);
    audio_init(44100, 4);
    mixer_init(16);
    /* The music is stored at the MultiPCM's own rate (44,643 Hz): the mixer
     * resamples it to the output rate, and needs the limit raised for it. */
    mixer_ch_set_limits(0, 16, 48000, 0);
    mixer_ch_set_limits(1, 16, 48000, 0);
    wav64_init_compression(2);
    wav64_init_compression(3);
    int16_t *buf = malloc_uncached_aligned(16, 1024 * 4);
    static const char *files[] = { "rom:/m_vadpcm.wav64", "rom:/m_ulc.wav64", "rom:/m_opus.wav64" };
    for (int i = 0; i < 3; ++i) {
        wav64_t *wp = wav64_load(files[i], NULL);
        wav64_play(wp, 0);
        uint64_t ticks = 0; int frames = 0;
        const int total = audio_get_frequency() * 10;  /* 10 s of audio */
        while (frames < total) {
            const uint64_t t0 = get_ticks();
            mixer_poll(buf, 1024);
            ticks += get_ticks() - t0;
            frames += 1024;
        }
        mixer_ch_stop(0);
        log_line("%s: %.1f%% of real time", files[i], TIMER_MICROS(ticks) / 1e6 / 10.0 * 100.0);
        wav64_close(wp);
    }
    log_line("MUSICTEST END");
    for (;;) console_render();
}
