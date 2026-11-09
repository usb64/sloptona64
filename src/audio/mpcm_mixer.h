#ifndef SLOPTONA64_MPCM_MIXER_H
#define SLOPTONA64_MPCM_MIXER_H
/* The MultiPCM engine (mpcm.h) on libdragon's mixer.
 *
 * Each sounding MultiPCM slot gets a mixer channel from a pool; the RSP plays
 * its sample data, streamed by DMA from the cartridge, with the frequency,
 * gain and level ramps the engine hands it. The engine runs as a mixer event,
 * so its control blocks advance in audio time: every 64 chip samples (about
 * 1.4 ms), every 8 while a voice is in its attack.
 *
 * Register writes (mpcm_mixer_write) made between mixer polls take effect at
 * the next control block. Call from the thread that polls the mixer. */
#include <stdint.h>
#include <libdragon.h>
#include "mpcm.h"

typedef struct {
    /* The two sample ROMs as the chips address them, in the cartridge (DFS
     * paths, e.g. "rom:/pcm0.bin"). The engine reads their headers into RAM. */
    const char *rom_path[MPCM_CHIPS];
    uint32_t clock;          /* 10 MHz on the Model 1/2 sound board */
    int first_channel;       /* mixer channels [first, first + channels) */
    int channels;
    /* RDRAM for samples kept resident (bytes; 0: stream every voice from the
     * cartridge). Resident samples cost the RSP nothing to fetch. */
    uint32_t resident_budget;
} mpcm_mixer_config_t;

/* Returns 0 on success. mixer_init must have run with enough channels. */
int mpcm_mixer_init(const mpcm_mixer_config_t *config);
void mpcm_mixer_close(void);
void mpcm_mixer_write(unsigned chip, unsigned offset, uint8_t data);
void mpcm_mixer_set_bank(unsigned chip, unsigned bank);
/* Load a sample into RDRAM now (a scene's effects at load time), so no voice
 * has to load it mid-game. Returns 0 when resident. */
int mpcm_mixer_preload(unsigned chip, unsigned bank, unsigned index);

typedef struct {
    uint32_t blocks;         /* control blocks run */
    uint32_t steals;         /* voices that took a channel from another */
    uint32_t refused;        /* voices that found no channel */
    uint32_t peak_channels;  /* most channels in use at once */
    uint64_t engine_ticks;   /* CPU time in the engine (TICKS) */
    uint32_t resident_loads; /* samples loaded into RDRAM */
    uint32_t streamed;       /* voices that streamed from the cartridge */
} mpcm_mixer_stats_t;
mpcm_mixer_stats_t mpcm_mixer_stats(void);
mpcm_t *mpcm_mixer_engine(void);
#endif
