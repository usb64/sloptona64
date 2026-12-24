/* lrintf as the processor's own instruction (to the nearest, ties to even): newlib's is 58 instructions, called some 270
 * times a frame (plan row 132). For numbers that fit 32 bits, which a screen's are. */
#ifndef RINT_H
#define RINT_H
#include <math.h>
#include <stdint.h>
static inline long rint_word(float x) {
    float w;
    int32_t r;
    __asm__("cvt.w.s %0, %1" : "=f"(w) : "f"(x));
    __asm__("mfc1 %0, %1" : "=r"(r) : "f"(w));
    return r;
}
#define lrintf(x) rint_word(x)
#endif
