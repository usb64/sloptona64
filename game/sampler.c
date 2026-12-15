/* A sampling profiler for measurements (GAME_SAMPLE builds): a timer every
 * 100 us records the program counter the interrupt stopped, while
 * sampler_active is set, into 32-byte buckets of the code. sampler_dump()
 * prints the busiest buckets, and groups them by function for the report
 * (sampler_lines: one photo on a console). The functions come from the ELF's
 * symbols, packed into the ROM as a .fns file (the Makefile: nm's address and
 * name per line, by address): an inlined function counts as its caller's.
 * Not libdragon's symbol table: its lookup writes out of bounds at sites more
 * than eight inlined calls deep, which the gameplay has. */
#include <libdragon.h>
#include <stdlib.h>
#include <string.h>
#include "sampler.h"

#define BUCKET_SHIFT 5
#define BUCKETS 65536           /* 2 MiB of code from 0x80000000 */
static uint32_t *counts;
static uint32_t samples, outside;
/* Samples inside memset or memcpy, counted again at their caller (ra: both are leaf functions). */
enum { CALLERS = 256 };
static uint32_t caller_at[CALLERS], caller_n[CALLERS];
volatile int sampler_active;

static void sample(int ovfl) {
    (void)ovfl;
    if (!sampler_active) return;
    extern void *interrupt_exception_frame;
    /* The interrupted context: libdragon's frame (inthandler.S), EPC at 312. */
    const uint32_t epc = *(const uint32_t *)((const uint8_t *)interrupt_exception_frame + 312);
    const uint32_t at = (epc - 0x80000000u) >> BUCKET_SHIFT;
    const uint32_t set = (uint32_t)(uintptr_t)memset, cpy = (uint32_t)(uintptr_t)memcpy;
    if ((epc >= set && epc < set + 0x120) || (epc >= cpy && epc < cpy + 0x380)) {   /* their sizes here (nm -S) */
        const uint32_t ra = *(const uint32_t *)((const uint8_t *)interrupt_exception_frame + 32 + 31 * 8 + 4);   /* reg_block_t at +32, as EPC at 312 */
        unsigned i = (ra >> 2) % CALLERS;
        while (caller_at[i] && caller_at[i] != ra) i = (i + 1) % CALLERS;
        caller_at[i] = ra; ++caller_n[i];   /* shortcut: assumes fewer than 256 distinct callers */
    }
    if (at < BUCKETS) ++counts[at]; else ++outside;
    ++samples;
}

void sampler_start(void) {
    if (counts) return;   /* once: the first race */
    counts = calloc(BUCKETS, sizeof *counts);
    timer_init();
    new_timer(TIMER_TICKS(100), TF_CONTINUOUS, sample);
}

/* The functions' share, for the report: the busiest first. */
enum { NAME = 40 };
static struct func { char name[NAME]; uint32_t n; } top[SAMPLER_TOP];
static unsigned ntop;
pi_addr_t rompak_search_ext(const char *ext, size_t *size);   /* libdragon (rompak_internal.h) */

static void group(void) {
    size_t size = 0;
    const pi_addr_t at = rompak_search_ext(".fns", &size);
    char *text = at ? malloc(size + 1) : NULL;
    if (!text) { debugf("SAMPLER no function table\n"); return; }
    dma_read(text, at, size);
    text[size] = 0;
    /* Lines "address name": per function its start and name, its samples in n. */
    unsigned nf = 0;
    for (const char *p = text; *p; ++p) nf += *p == '\n';
    uint32_t *start = malloc(nf * sizeof *start);
    const char **name = malloc(nf * sizeof *name);
    uint32_t *n = calloc(nf, sizeof *n);
    if (!start || !name || !n) { free(text); free(start); free(name); free(n); return; }
    nf = 0;
    for (char *p = text; *p;) {
        char *end = strchr(p, '\n');
        if (!end) break;
        *end = 0;
        start[nf] = strtoul(p, &p, 16);
        name[nf++] = p + (*p == ' ');
        p = end + 1;
    }
    for (unsigned b = 0; b < BUCKETS; ++b) {
        if (!counts[b]) continue;
        const uint32_t pc = 0x80000000u + (b << BUCKET_SHIFT);
        unsigned lo = 0, hi = nf;   /* the last function starting at or before the bucket */
        while (hi - lo > 1) { const unsigned mid = (lo + hi) / 2; if (start[mid] <= pc) lo = mid; else hi = mid; }
        if (nf && start[lo] <= pc) n[lo] += counts[b];
    }
    for (ntop = 0; ntop < SAMPLER_TOP; ++ntop) {
        unsigned best = 0;
        for (unsigned i = 1; i < nf; ++i) if (n[i] > n[best]) best = i;
        if (!nf || !n[best]) break;
        strncpy(top[ntop].name, name[best], NAME - 1);
        top[ntop].name[NAME - 1] = 0;
        top[ntop].n = n[best];
        n[best] = 0;
    }
    free(text); free(start); free(name); free(n);
    for (unsigned i = 0; i < ntop; ++i)
        debugf("SAMPLER %5.1f%% %s\n", samples ? top[i].n * 100.0f / samples : 0.0f, top[i].name);
}

unsigned sampler_lines(char lines[][SAMPLER_LINE], unsigned max) {
    unsigned n = 0;
    if (!ntop || !max) return 0;
    snprintf(lines[n++], SAMPLER_LINE, "CPU profile: %lu samples", (unsigned long)samples);
    for (unsigned i = 0; i < ntop && n < max; ++i)
        snprintf(lines[n++], SAMPLER_LINE, "%4.1f%% %.41s", top[i].n * 100.0f / samples, top[i].name);
    return n;
}

void sampler_dump(void) {
    sampler_active = 0;
    group();
    debugf("SAMPLER samples=%lu outside=%lu\n", (unsigned long)samples, (unsigned long)outside);
    for (unsigned i = 0; i < CALLERS; ++i)
        if (caller_n[i] * 500u >= samples) debugf("SAMPLER caller %08lx %lu\n", (unsigned long)caller_at[i], (unsigned long)caller_n[i]);
    /* Every bucket, in address order: tools/native/sampler_tree.sh credits each function of a bucket's inline
     * chain (addr2line -i), for the inlined functions' inclusive time. */
    for (unsigned i = 0; i < BUCKETS; ++i)
        if (counts[i]) debugf("SAMPLE %08lx %lu\n", (unsigned long)(0x80000000u + (i << BUCKET_SHIFT)), (unsigned long)counts[i]);
}
