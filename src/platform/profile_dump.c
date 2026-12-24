/* The counters of a PROFILE=make build to the log (profile_dump.h): a line "GCDAFILE name" for each source file, then
 * "GCDA" lines with the bytes of its .gcda file, as GCC's manual has it for programs without a file system. And the start
 * and the end of a PROFILE=trace build's trace. */
#include <libdragon.h>
#include <stdlib.h>
#include "profile_dump.h"
#include "../../game/testopt.h"

#ifdef GAME_COUNTS
#include <gcov.h>
extern const struct gcov_info *const __start_gcov_info[], *const __stop_gcov_info[];   /* the linker's */
static char line[129];
static unsigned used;

static void line_out(void) {
    line[used] = 0;
    if (used) debugf("GCDA %s\n", line);
    used = 0;
}
static void name(const char *file, void *arg) { (void)arg; line_out(); debugf("GCDAFILE %s\n", file); }
static void bytes(const void *data, unsigned n, void *arg) {
    (void)arg;
    for (unsigned i = 0; i < n; ++i) {
        const uint8_t b = ((const uint8_t *)data)[i];
        line[used++] = "0123456789abcdef"[b >> 4];
        line[used++] = "0123456789abcdef"[b & 15];
        if (used == sizeof line - 1) line_out();
    }
}
static void *memory(unsigned n, void *arg) { (void)arg; return malloc(n); }

void profile_watch(unsigned ticks) {
    static int done;
    if (done || ticks < (unsigned)testopt("profile", 2000)) return;
    done = 1;
    for (const struct gcov_info *const *i = __start_gcov_info; i != __stop_gcov_info; ++i)
        __gcov_info_to_gcda(*i, name, bytes, memory, NULL);
    line_out();
    debugf("GCDAEND\n");
}
#endif

#ifdef GAME_TRACE
/* The emulator's profiling instruction (ares: XPROF, on the console an unused one), slot 1000: code 1 start, 2 stop. */
#define TRACE(code) asm volatile(".set push; .set noat; li $8, 1000; .word %0; .set pop" \
    :: "i"((0b010000 << 26) | (1 << 25) | 0x28 | (8 << 20) | ((code) << 6)) : "$8")
void profile_watch(unsigned ticks) {
    static int step;
    const unsigned from = (unsigned)testopt("trace", 900);
    if (step == 0 && ticks >= from) { step = 1; TRACE(1); }
    else if (step == 1 && ticks >= from + 40) { step = 2; TRACE(2); debugf("TRACE END %u\n", ticks); }
}
#endif
