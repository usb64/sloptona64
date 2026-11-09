/* Berkeley SoftFloat 3e platform header for the N64 (VR4300, big-endian,
 * GCC, o64 ABI: 32-bit int and long, native 64-bit integer arithmetic).
 * Used by src/platform/fpu_ieee.c with the 8086-SSE specialisation, so emulated
 * instructions give the results of the x86-64 host the gameplay is checked on. */
#ifndef SLOPTONA64_SOFTFLOAT_PLATFORM_H
#define SLOPTONA64_SOFTFLOAT_PLATFORM_H
/* Not LITTLEENDIAN: the N64 is big-endian. */
#ifdef __GNUC_STDC_INLINE__
#define INLINE inline
#else
#define INLINE extern inline
#endif
#define SOFTFLOAT_BUILTIN_CLZ 1
#include "opts-GCC.h"
#endif
