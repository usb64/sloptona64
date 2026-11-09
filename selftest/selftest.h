#ifndef SLOPTONA64_SELFTEST_H
#define SLOPTONA64_SELFTEST_H
/* One line to the screen and to the debug channels (IS-Viewer in emulators,
 * USB on SummerCart64 / EverDrive / 64drive). */
void selftest_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
int selftest_fpu_ieee(void);
int selftest_round_i32_sampled(void);
int selftest_finite_bits_sampled(void);
#endif
