/* sloptona64 race test: upstream's native race (platform/dreamcast-native),
 * 40 cars on the Beginner course, run on the VR4300 by upstream's own headless
 * driver tests/trace_race_native.c, unmodified, with the packs converted to
 * big-endian (tools/native/convert_packs.py).
 *
 * The driver writes a text trace of every car on every tick. Here that text
 * is hashed instead of written (FNV-1a, 64 bits) and the hash printed; the
 * same hash of the host's trace of the same run (tools/native/README.md)
 * must be equal: the N64 then computes the race exactly as the host, which
 * upstream checks against the arcade. A shorter run (RACETEST_TICKS) finds
 * the first tick that differs.
 * Ends with "RACETEST END". The result is also shown on screen, with PASS
 * when the hash is the host's (RACETEST_EXPECTED, for the default run). */
#define _GNU_SOURCE  /* fopencookie */
#include <libdragon.h>
#include <string.h>
#include "fpu_ieee.h"

#ifndef RACETEST_TICKS
#define RACETEST_TICKS 3000
#endif

#ifndef RACETEST_EXPECTED
#define RACETEST_EXPECTED 0x8619a63dc931b76eull   /* the host's trace of the default run */
#endif

static uint64_t hash = 0xcbf29ce484222325ull, bytes;

static ssize_t sink_write(void *cookie, const char *buf, size_t n) {
    (void)cookie;
    for (size_t i = 0; i < n; ++i) hash = (hash ^ (uint8_t)buf[i]) * 0x100000001b3ull;
    bytes += n;
    return (ssize_t)n;
}

FILE *racetest_fopen(const char *path, const char *mode) {
    if (strchr(mode, 'w')) {
        static const cookie_io_functions_t io = { .write = sink_write };
        return fopencookie(NULL, "w", io);
    }
    return fopen(path, mode);
}

int trace_race_main(int argc, char **argv);

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    fpu_ieee_init();
    console_init();
    console_set_render_mode(RENDER_MANUAL);
    printf("sloptona64 race test\n\nThe arcade race, %d ticks,\non this console. About two minutes...\n", RACETEST_TICKS);
    console_render();
    debugf("RACETEST START ticks=%d\n", RACETEST_TICKS);
    char ticks[16];
    snprintf(ticks, sizeof ticks, "%d", RACETEST_TICKS);
    char *args[] = { "trace_race_native", "rom:", "-", "out.trace", "0", ticks, "gas", NULL };
    const uint64_t start = get_ticks();
    const int rc = trace_race_main(7, args);
    const uint64_t us = TIMER_MICROS(get_ticks() - start);
    const fpu_ieee_stats_t f = fpu_ieee_stats();
    debugf("RACETEST hash=%016llx bytes=%llu rc=%d time=%llu ms (%.2f ms a tick) fpu_emulated=%lu\n",
           (unsigned long long)hash, (unsigned long long)bytes, rc, (unsigned long long)(us / 1000),
           us / 1000.0 / RACETEST_TICKS, (unsigned long)f.emulated);
    debugf("RACETEST END\n");
    const int pass = RACETEST_TICKS == 3000 && rc == 0 && hash == RACETEST_EXPECTED;
    printf("\nhash %016llx\nexpected %016llx\n\n%.2f ms a tick, %lu FPU emulations\n\n%s\n",
           (unsigned long long)hash, (unsigned long long)RACETEST_EXPECTED, us / 1000.0 / RACETEST_TICKS,
           (unsigned long)f.emulated, pass ? "PASS: bit-exact with the arcade" : "FAIL: the race differs");
    for (;;) console_render();
}
