/* sloptona64 self-test ROM.
 *
 * ROM-free checks that the N64 build computes what the arcade-verified
 * reference computes:
 *  1. the FPU layer (src/platform/fpu_ieee.c) against a grid of x86-64 results;
 *  2. upstream's ROM-free gameplay tests (platform/dreamcast-native/tests,
 *     the cases that need no pack files), compiled from the unmodified
 *     sources for the VR4300.
 * It prints to the screen and to the debug channels (IS-Viewer, USB), ending
 * with "SELFTEST END pass=N fail=M". Runs on emulators and on hardware. */
#include <libdragon.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>
#include "fpu_ieee.h"
#include "selftest.h"

void selftest_log(const char *format, ...) {
    char line[256];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    /* With debug_init_isviewer/usblog active, stdout reaches the debug
     * channels as well as the console. */
    printf("%s\n", line);
    console_render();
}

/* ---- Upstream tests: main() renamed by the Makefile, run with argc 1. ---- */
typedef int (*upstream_main_t)(int, char **);
#define UPSTREAM_TESTS(X) X(drive) X(contact) X(road) X(path) X(visibility) \
    X(steer_curve) X(wrong_way) X(slot_machine) X(contact_clear)
#define DECLARE(name) int selftest_upstream_##name(int, char **);
UPSTREAM_TESTS(DECLARE)

/* A test may stop at a known point that needs something the console does not
 * have; everything before it ran and passed. The reason is printed. */
typedef struct { const char *name; upstream_main_t run; const char *stop_expr; const char *stop_reason; } upstream_test_t;
static const upstream_test_t upstream_tests[] = {
    { "drive", selftest_upstream_drive, "fd >= 0",
      "its DND27 pack-file round trip needs a writable file system (the cases before it ran)" },
#define ENTRY(name) { #name, selftest_upstream_##name, NULL, NULL },
    UPSTREAM_TESTS(ENTRY)
};

static jmp_buf test_jump;
static char failure[192];

void selftest_assert_fail(const char *file, int line, const char *func, const char *expr) {
    const char *base = strrchr(file, '/');
    snprintf(failure, sizeof(failure), "%s:%d (%s): assert(%s)", base ? base + 1 : file, line, func, expr);
    longjmp(test_jump, 1);
}

void selftest_exit(int code) {
    if (code == 0) longjmp(test_jump, 3);
    snprintf(failure, sizeof(failure), "exit(%d)", code);
    longjmp(test_jump, 2);
}

static int run_upstream(const upstream_test_t *t) {
    static char name[] = "selftest", *argv[] = { name, NULL };
    failure[0] = 0;
    const uint32_t start = get_ticks_ms();
    volatile int result = -1;
    const int jumped = setjmp(test_jump);
    if (!jumped) result = t->run(1, argv);
    const uint32_t ms = get_ticks_ms() - start;
    if (!jumped || jumped == 3) {
        if (jumped == 3) result = 0;
        if (result == 0) { selftest_log("TEST %s PASS (%lu ms)", t->name, (unsigned long)ms); return 1; }
        selftest_log("TEST %s FAIL returned %d (%lu ms)", t->name, result, (unsigned long)ms);
        return 0;
    }
    if (t->stop_expr && jumped == 1 && strstr(failure, t->stop_expr)) {
        selftest_log("TEST %s PASS (%lu ms); stopped where %s", t->name, (unsigned long)ms, t->stop_reason);
        return 1;
    }
    selftest_log("TEST %s FAIL %s (%lu ms)", t->name, failure, (unsigned long)ms);
    return 0;
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 2, GAMMA_NONE, FILTERS_RESAMPLE);
    console_init();
    console_set_render_mode(RENDER_MANUAL);
    fpu_ieee_init();

    selftest_log("sloptona64 selftest");
    selftest_log("RAM %d KiB%s, %s", get_memory_size() / 1024, is_memory_expanded() ? " (Expansion Pak)" : "",
                 get_tv_type() == TV_PAL ? "PAL" : get_tv_type() == TV_MPAL ? "MPAL" : "NTSC");

    unsigned pass = 0, fail = 0;
    const uint32_t start = get_ticks_ms();
    if (selftest_fpu_ieee()) { ++pass; selftest_log("TEST fpu_ieee PASS (%lu ms)", (unsigned long)(get_ticks_ms() - start)); }
    else { ++fail; selftest_log("TEST fpu_ieee FAIL"); }

    for (size_t i = 0; i < sizeof(upstream_tests) / sizeof(upstream_tests[0]); ++i) {
        /* The "drive" entry with its stop point comes first; skip the plain duplicate. */
        if (i > 0 && !strcmp(upstream_tests[i].name, "drive")) continue;
        if (run_upstream(&upstream_tests[i])) ++pass; else ++fail;
    }

    static const struct { const char *name; int (*run)(void); } sampled[] = {
        { "round_i32 (sampled)", selftest_round_i32_sampled },
        { "finite_bits (sampled)", selftest_finite_bits_sampled },
    };
    for (size_t i = 0; i < sizeof(sampled) / sizeof(sampled[0]); ++i) {
        const uint32_t t0 = get_ticks_ms();
        const int ok = sampled[i].run();
        selftest_log("TEST %s %s (%lu ms)", sampled[i].name, ok ? "PASS" : "FAIL", (unsigned long)(get_ticks_ms() - t0));
        if (ok) ++pass; else ++fail;
    }

    const fpu_ieee_stats_t s = fpu_ieee_stats();
    selftest_log("FPU instructions emulated: %lu (%lu in delay slots), unhandled %lu",
                 (unsigned long)s.emulated, (unsigned long)s.delay_slot, (unsigned long)s.unhandled);
    selftest_log("SELFTEST END pass=%u fail=%u", pass, fail);
    for (;;) console_render();
}
