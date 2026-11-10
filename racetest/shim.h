/* Forced into upstream's tests/trace_race_native.c for the race test ROM: the
 * files it writes become hashes (racetest/main.c), the ones it reads stay
 * files. */
#include <stdio.h>
FILE *racetest_fopen(const char *path, const char *mode);
#define fopen racetest_fopen
