/* Builds that watch the program run (docs/building.md, "The profile"), nothing in any other:
 * PROFILE=make: after so many ticks of a race (test switch profile=N) what the compiler's counters hold, printed to the
 * log in hexadecimal; tools/native/profile.py reads it.
 * PROFILE=trace: 40 ticks of a race from trace=N on, two a frame as on the console, ares (tools/ares/cache-trace.patch) writes down which lines of code
 * are fetched, and what the data cache misses, for tools/native/layout.c. */
#ifndef PROFILE_DUMP_H
#define PROFILE_DUMP_H
#if defined GAME_COUNTS || defined GAME_TRACE
void profile_watch(unsigned ticks);
#else
#define profile_watch(ticks) ((void)0)
#endif
#endif
