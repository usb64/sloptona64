#ifndef SLOPTONA64_SAMPLER_H
#define SLOPTONA64_SAMPLER_H
/* Sampling profiler for measurements (game/sampler.c). */
extern volatile int sampler_active;
void sampler_start(void);
void sampler_dump(void);                                           /* also stops the sampling */
enum { SAMPLER_TOP = 30, SAMPLER_LINE = 48 };
unsigned sampler_lines(char lines[][SAMPLER_LINE], unsigned max);   /* after sampler_dump: the report's lines */
#endif
