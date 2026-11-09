#ifndef SLOPTONA64_FPU_IEEE_H
#define SLOPTONA64_FPU_IEEE_H
/* IEEE-754 single/double arithmetic with x86-SSE results on the VR4300.
 *
 * The gameplay is checked tick for tick against the recompiled arcade game
 * running on an x86-64 host (SSE, -ffp-contract=off, denormals honoured, NaN
 * propagated as x86 does). The VR4300's FPU agrees with that for every finite,
 * normal operand and result, and diverges only on special values:
 *
 *  - a denormal operand, or a NaN that is quiet by the MIPS convention (bit 22
 *    clear), raises an Unimplemented Operation exception that cannot be
 *    masked: without a handler the console stops, where the arcade carries on
 *    (the drive model reads NaN drag words in live play, include/drive.h);
 *  - a denormal result is flushed to zero (FCR31.FS=1) or traps (FS=0);
 *  - an invalid operation returns 0x7fbfffff / 0x7ff7ffffffffffff, where x86
 *    returns 0xffc00000 or propagates the NaN operand (and MIPS reads x86's
 *    quiet NaNs, bit 22 set, as signalling);
 *  - float to integer conversions of NaN, infinity or out-of-range values trap
 *    where x86 returns the "integer indefinite" 0x80000000.
 *
 * fpu_ieee_init() sets FCR31 so that exactly those cases trap (FS=0, Invalid
 * enabled; Overflow and Divide-by-zero masked, which the hardware then handles
 * as IEEE does) and installs a handler that computes the trapping instruction
 * with Berkeley SoftFloat 3e in its 8086-SSE specialisation, writes the result
 * and resumes. Instructions in branch delay slots are handled (the branch is
 * evaluated in software). Normal arithmetic runs at full hardware speed.
 *
 * Call it once at start-up, after libdragon's own initialisation. */
#include <stdint.h>

void fpu_ieee_init(void);

/* Diagnostics: instructions emulated since start-up, by cause. */
typedef struct {
    uint32_t emulated;      /* every emulated instruction */
    uint32_t delay_slot;    /* of those, in a branch delay slot */
    uint32_t unhandled;     /* passed to libdragon's handler (crash screen) */
} fpu_ieee_stats_t;
fpu_ieee_stats_t fpu_ieee_stats(void);
#endif
