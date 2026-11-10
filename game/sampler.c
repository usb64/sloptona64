/* A sampling profiler for measurements (GAME_SAMPLE builds): a timer every
 * 100 us records the program counter the interrupt stopped, while
 * sampler_active is set, into 32-byte buckets of the code. sampler_dump()
 * prints the busiest buckets; tools/native/sampler_report.sh turns their
 * addresses into functions and source lines (with the inline chains). */
#include <libdragon.h>
#include "sampler.h"

#define BUCKET_SHIFT 5
#define BUCKETS 65536           /* 2 MiB of code from 0x80000000 */
static uint32_t *counts;
static uint32_t samples, outside;
volatile int sampler_active;

static void sample(int ovfl) {
    (void)ovfl;
    if (!sampler_active) return;
    extern void *interrupt_exception_frame;
    /* The interrupted context: libdragon's frame (inthandler.S), EPC at 312. */
    const uint32_t epc = *(const uint32_t *)((const uint8_t *)interrupt_exception_frame + 312);
    const uint32_t at = (epc - 0x80000000u) >> BUCKET_SHIFT;
    if (at < BUCKETS) ++counts[at]; else ++outside;
    ++samples;
}

void sampler_start(void) {
    counts = calloc(BUCKETS, sizeof *counts);
    timer_init();
    new_timer(TIMER_TICKS(100), TF_CONTINUOUS, sample);
}

void sampler_dump(void) {
    debugf("SAMPLER samples=%lu outside=%lu\n", (unsigned long)samples, (unsigned long)outside);
    for (unsigned rank = 0; rank < 60; ++rank) {
        unsigned best = 0;
        for (unsigned i = 1; i < BUCKETS; ++i) if (counts[i] > counts[best]) best = i;
        if (!counts[best]) break;
        debugf("SAMPLE %08lx %lu\n", (unsigned long)(0x80000000u + (best << BUCKET_SHIFT)), (unsigned long)counts[best]);
        counts[best] = 0;
    }
}
