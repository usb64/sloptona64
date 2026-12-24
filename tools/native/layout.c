/* The order of the game's functions in memory (docs/building.md, "The profile"; plan row 131). The console's instruction
 * cache holds 16 KiB, each address in one place only: two functions a loop goes back and forth between evict each other
 * when their addresses are equal modulo 16 KiB, and which do is luck. This replays traces of what races fetch (ares with
 * tools/ares/cache-trace.patch, a PROFILE=trace build) for one order after another and keeps the one that misses least.
 *
 *   cc -O3 -march=native -o /tmp/layout tools/native/layout.c
 *   mips64-elf-nm -S -n build/sloptona64.elf > FILE.sym       (of the build traced)
 *   /tmp/layout SECONDS SEED FILE.sym TRACE... > ORDER        (functions one to a line; the misses on stderr)
 *   /tmp/layout 0 0 FILE.sym TRACE...                         (the misses of the build as it is, by function)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SETS = 512, MAX_FUNCTIONS = 20000, MOVED = 420 };   /* 32-byte lines; how many functions are placed */
typedef struct { uint32_t at, size; char name[120]; uint64_t miss, fetch; int slot; } function_t;
static function_t fn[MAX_FUNCTIONS];
static int functions;
typedef struct { uint16_t f, line; } fetch_t;   /* the function (in order of weight), the line in it */
static fetch_t *trace;
static long fetches;

static int find(uint32_t at) {
    int lo = 0, hi = functions;
    while (hi - lo > 1) { const int m = (lo + hi) / 2; if (fn[m].at <= at) lo = m; else hi = m; }
    return lo;
}

static int moved;                       /* functions placed: fn index by slot in who[] */
static int who[MAX_FUNCTIONS], slots;
static uint32_t lines[MAX_FUNCTIONS];

/* The misses of a race with the placed functions in this order from the program's start, the others behind them. */
static uint64_t cost(const int *order) {
    static uint32_t base[MAX_FUNCTIONS];
    uint32_t at = 0x420 >> 5;
    for (int i = 0; i < moved; ++i) { base[order[i]] = at; at += lines[order[i]]; }
    for (int s = moved; s < slots; ++s) { base[s] = at; at += lines[s]; }
    uint32_t tag[SETS];
    memset(tag, 0xff, sizeof tag);
    uint64_t miss = 0;
    for (long i = 0; i < fetches; ++i) {
        const uint32_t l = base[trace[i].f] + trace[i].line;
        miss += tag[l & (SETS - 1)] != l;
        tag[l & (SETS - 1)] = l;
    }
    return miss;
}

static uint64_t rnd_state;
static uint32_t rnd(uint32_t n) {
    rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 7; rnd_state ^= rnd_state << 17;
    return (uint32_t)((rnd_state >> 16) % n);
}
static int by_misses(const void *a, const void *b) {
    const function_t *x = &fn[*(const int *)a], *y = &fn[*(const int *)b];
    return x->miss < y->miss ? 1 : x->miss > y->miss ? -1 : x->fetch < y->fetch ? 1 : x->fetch > y->fetch ? -1 : 0;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec; }

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "layout SECONDS SEED SYMBOLS TRACE...\n"); return 2; }
    const double seconds = atof(argv[1]);
    rnd_state = 0x9e3779b97f4a7c15ull * (uint64_t)(atoi(argv[2]) + 1);
    FILE *f = fopen(argv[3], "r");
    char line[600], type;
    unsigned long at, size;
    if (!f) { perror(argv[3]); return 1; }
    while (fgets(line, sizeof line, f) && functions < MAX_FUNCTIONS) {
        function_t *n = &fn[functions];
        if (sscanf(line, "%lx %lx %c %119s", &at, &size, &type, n->name) != 4 || !strchr("tTwW", type) || !size) continue;
        n->at = (uint32_t)at & 0x1fffffff; n->size = (uint32_t)size;
        if (!functions || n->at != fn[functions - 1].at) ++functions;   /* two names, one function: the first */
    }
    fclose(f);

    /* The traces, one after another: each fetch as a function and a line in it. */
    static uint32_t tag[SETS];
    uint64_t misses = 0;
    static uint16_t *raw_f; static uint16_t *raw_l;
    long room = 0, all = 0, run = 0;
    int last = -1;
    static uint32_t seen[1 << 18];   /* when each line was fetched last (8 MiB of them) */
    for (int a = 4; a < argc; ++a) {
        f = fopen(argv[a], "rb");
        if (!f) { perror(argv[a]); return 1; }
        uint32_t w;
        while (fread(&w, 4, 1, f) == 1 && w != ~0u) {
            if (w >> 31) { if (fread(&w, 4, 1, f) != 1) break; continue; }   /* a data miss */
            const int k = find(w << 5 | 31);
            ++fn[k].fetch; ++all;
            if (tag[w & (SETS - 1)] != w) { tag[w & (SETS - 1)] = w; ++misses; ++fn[k].miss; }
            /* A line fetched again before any other function ran (a loop) is there in every order: left out. */
            if (k != last) { last = k; run = all; }
            const int there = seen[w & 0x3ffff] >= (uint32_t)run && fn[k].size < SETS * 32;
            seen[w & 0x3ffff] = (uint32_t)all;
            if (there) continue;
            if (fetches == room) {
                room = room ? room * 2 : 1 << 22;
                raw_f = realloc(raw_f, (size_t)room * 2); raw_l = realloc(raw_l, (size_t)room * 2);
                if (!raw_f || !raw_l) { fprintf(stderr, "no memory\n"); return 1; }
            }
            raw_f[fetches] = (uint16_t)k; raw_l[fetches++] = (uint16_t)(w - (fn[k].at >> 5));
        }
        fclose(f);
    }
    for (int i = 0; i < functions; ++i) if (fn[i].fetch) who[slots++] = i;
    qsort(who, (size_t)slots, sizeof *who, by_misses);
    fprintf(stderr, "%ld lines fetched (%ld outside loops) by %d functions, %lu misses as built\n", all, fetches, slots, (unsigned long)misses);
    if (seconds <= 0) {
        for (int s = 0; s < slots && s < 60; ++s)
            printf("%8lu %8lu %6u %s\n", (unsigned long)fn[who[s]].miss, (unsigned long)fn[who[s]].fetch, fn[who[s]].size, fn[who[s]].name);
        return 0;
    }
    moved = slots < MOVED ? slots : MOVED;
    for (int s = 0; s < slots; ++s) { fn[who[s]].slot = s; lines[s] = (fn[who[s]].size + 31) / 32; }
    trace = malloc((size_t)fetches * sizeof *trace);
    if (!trace) { fprintf(stderr, "no memory\n"); return 1; }
    for (long i = 0; i < fetches; ++i) trace[i] = (fetch_t){ (uint16_t)fn[raw_f[i]].slot, raw_l[i] };
    free(raw_f); free(raw_l);
    /* The first order: chains of the functions that follow each other most (Pettis and Hansen's). */
    int *order = malloc(sizeof *order * (size_t)moved), *best = malloc(sizeof *best * (size_t)moved), *next = malloc(sizeof *next * (size_t)moved);
    uint32_t *pair = calloc((size_t)moved * (size_t)moved, sizeof *pair);
    int *chain = malloc(sizeof *chain * (size_t)moved), *place = malloc(sizeof *place * (size_t)moved);
    for (long i = 1; i < fetches; ++i) {
        const int a = trace[i - 1].f, b = trace[i].f;
        if (a != b && a < moved && b < moved) ++pair[(a < b ? a : b) * moved + (a < b ? b : a)];
    }
    for (int s = 0; s < moved; ++s) { chain[s] = s; order[s] = s; }
    int count = moved;   /* order[]: the chains one after another, joined at the heaviest pair */
    for (;;) {
        int top = -1;
        uint32_t most = 0;
        for (int i = 0; i < moved * moved; ++i) if (pair[i] > most && chain[i / moved] != chain[i % moved]) { most = pair[i]; top = i; }
        if (top < 0 || count == 1) break;
        const int a = chain[top / moved], b = chain[top % moved];
        int n = 0;   /* b's chain moved to right behind a's */
        for (int i = 0; i < moved; ++i) {
            if (chain[order[i]] == b) continue;
            place[n++] = order[i];
            if (chain[order[i]] == a && (i + 1 == moved || chain[order[i + 1]] != a))
                for (int j = 0; j < moved; ++j) if (chain[order[j]] == b) place[n++] = order[j];
        }
        memcpy(order, place, sizeof *order * (size_t)moved);
        for (int s = 0; s < moved; ++s) if (chain[s] == b) chain[s] = a;
        --count;
    }
    /* Then one function, or a few in a row, moved elsewhere at a time: kept when it misses less, or a little more while hot. */
    uint64_t here = cost(order), least = here;
    fprintf(stderr, "in chains: %lu\n", (unsigned long)here);
    memcpy(best, order, sizeof *best * (size_t)moved);
    const double start = now();
    long tries = 0;
    for (double t; (t = (now() - start) / seconds) < 1; ++tries) {
        const int n = 1 + (rnd(4) ? 0 : (int)rnd(8));
        const int from = rnd(3) ? (int)rnd((uint32_t)(moved - n)) : 0, len = n;
        int src = from;
        if (rnd(2)) {   /* one of the heaviest rather than any */
            const int want = (int)rnd(60) % moved;
            for (int i = 0; i < moved; ++i) if (order[i] == want) { src = i <= moved - len ? i : moved - len; break; }
        }
        const int to = (int)rnd((uint32_t)(moved - len + 1));
        int k = 0;
        for (int i = 0, o = 0; i < moved; ++i) {
            if (i >= to && i < to + len) { next[i] = order[src + (i - to)]; continue; }
            while (o >= src && o < src + len) ++o;
            next[i] = order[o++]; ++k;
        }
        const uint64_t c = cost(next);
        const double heat = 0.004 * (1 - t) * (1 - t) * (double)here;
        if (c <= here || (double)(c - here) < heat * ((double)rnd(1000) / 1000.0) * ((double)rnd(1000) / 1000.0)) {
            here = c; memcpy(order, next, sizeof *order * (size_t)moved);
            if (c < least) { least = c; memcpy(best, order, sizeof *best * (size_t)moved); }
        }
    }
    fprintf(stderr, "after %ld tries: %lu (%.1f%% of as built)\n", tries, (unsigned long)least, 100.0 * (double)least / (double)misses);
    for (int i = 0; i < moved; ++i) printf("%s\n", fn[who[best[i]]].name);
    return 0;
}
