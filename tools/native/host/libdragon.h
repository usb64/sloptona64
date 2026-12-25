/* What game/race.c takes from libdragon, on a PC (tools/native/fuzz_race.c). */
#ifndef HOST_LIBDRAGON_H
#define HOST_LIBDRAGON_H
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define debugf(...) fprintf(stderr, __VA_ARGS__)
#define assertf(what, ...) do { if (!(what)) { fprintf(stderr, __VA_ARGS__); abort(); } } while (0)
typedef struct { void *buffer; } surface_t;
extern uint64_t host_ticks;
static inline uint64_t get_ticks(void) { return host_ticks; }
#define TICKS_PER_SECOND 93750000
#define TIMER_MICROS(t) ((t) / 93.75)
#define TIMER_MICROS_LL(t) ((long long)((t) / 93.75))
void *asset_load(const char *name, int *size);
static inline int sys_bbplayer(void) { return 0; }
#endif
