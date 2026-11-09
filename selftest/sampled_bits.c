/* Sampled N64 versions of two upstream tests that walk all 2^32 float bit
 * patterns (tests/test_round_i32.c, tests/test_finite_bits.c): minutes on a
 * PC, many hours on a 93.75 MHz VR4300. Same comparisons, over every high
 * half-word (sign, exponent, top of the mantissa: 65536 values) combined with
 * the low half-words where rounding and classification change (all zeros, all
 * ones, single bits at the ends, the half-way points), 1,048,576 patterns in
 * all. Every exponent, both signs, zeros, denormals, infinities, and NaNs of
 * both quiet conventions are among them. */
#include <stdint.h>
#include <string.h>
#include "selftest.h"

static int reference_finite(float v) { return __builtin_isfinite(v); }
static int reference_nan(float v) { return __builtin_isnan(v); }
#include "finite.h"
#include "drive.h"

static const uint16_t LOW[] = { 0x0000, 0x0001, 0x0002, 0x0003, 0x7ffe, 0x7fff, 0x8000, 0x8001,
                                0x4000, 0xbfff, 0xc000, 0x3fff, 0x00ff, 0xff00, 0xfffe, 0xffff };

int selftest_round_i32_sampled(void) {
    unsigned long accepted = 0, total = 0;
    for (uint32_t high = 0; high < 65536u; ++high)
        for (unsigned l = 0; l < sizeof(LOW) / sizeof(LOW[0]); ++l) {
            const uint32_t bits = high << 16 | LOW[l];
            float value; memcpy(&value, &bits, sizeof(value));
            int32_t a = 123456789, b = 123456789;
            const int ra = nm_drive_round_i32_reference(value, &a), rb = nm_drive_round_i32(value, &b);
            if (ra != rb || a != b) {
                selftest_log("  round_i32: bits %08lx reference %d/%ld inline %d/%ld",
                             (unsigned long)bits, ra, (long)a, rb, (long)b);
                return 0;
            }
            accepted += ra != 0; ++total;
        }
    selftest_log("  round_i32: %lu sampled float patterns agree; %lu accepted", total, accepted);
    return 1;
}

int selftest_finite_bits_sampled(void) {
    unsigned long total = 0;
    for (uint32_t high = 0; high < 65536u; ++high)
        for (unsigned l = 0; l < sizeof(LOW) / sizeof(LOW[0]); ++l) {
            const uint32_t bits = high << 16 | LOW[l];
            float value; memcpy(&value, &bits, sizeof(value));
            const int f = isfinite(value), n = isnan(value);
            if (!!f != !!reference_finite(value) || !!n != !!reference_nan(value) ||
                f != nm_float_is_finite(value) || n != nm_float_is_nan(value) ||
                nm_float_negative(value) != (value < 0) || nm_float_positive(value) != (value > 0)) {
                selftest_log("  finite_bits: bits %08lx finite %d/%d nan %d/%d", (unsigned long)bits,
                             f, reference_finite(value), n, reference_nan(value));
                return 0;
            }
            ++total;
        }
    selftest_log("  finite_bits: %lu sampled float patterns agree", total);
    return 1;
}
