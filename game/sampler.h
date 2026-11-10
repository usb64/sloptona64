#ifndef SLOPTONA64_SAMPLER_H
#define SLOPTONA64_SAMPLER_H
/* Sampling profiler for measurements (game/sampler.c). */
extern volatile int sampler_active;
void sampler_start(void);
void sampler_dump(void);
#endif
