#ifndef SLOPTONA64_MPCM_H
#define SLOPTONA64_MPCM_H
/* MultiPCM (Yamaha YMW-258-F / Sega 315-5560) at control rate.
 *
 * Not used by the game: the arcade's sound driver writes the chips' registers
 * at 868 Hz, and following it live costs the N64 too much (docs/audio.md).
 * The game plays recordings rendered offline (tools/render_audio) instead.
 * Kept, with its checks, as a measured alternative.
 *
 * The Model 1/2 sound board has two of these 28-voice sample players. This is
 * the chip's register interface and state, with MAME's arithmetic (as
 * transplanted in upstream's src/runtime/multipcm.cpp: the same integer pitch,
 * envelope and LFO tables), but it does not render samples. Every block of
 * MPCM_BLOCK chip samples it advances each sounding slot's envelope generator
 * exactly as MAME would over those samples, along with total-level
 * interpolation and the two LFOs, and hands a backend the values the block
 * ends at:
 *   - the playback frequency (pitch, octave, vibrato),
 *   - a mono gain: envelope amplitude x tremolo (the backend ramps it
 *     exponentially, which is exact for the envelope's decay phases),
 *   - left and right levels: total level x pan (ramped linearly).
 * The backend plays the sample data at that frequency with those ramps. On the
 * N64 that is libdragon's mixer on the RSP (src/audio/mpcm_mixer.c); on the
 * host, a reference renderer (tools/mpcm_check) used to compare the result
 * with MAME's sample-accurate emulation.
 *
 * Plain C11, no libdragon dependency. Not thread-safe: one caller. */
#include <stdbool.h>
#include <stdint.h>

#define MPCM_CHIPS        2
#define MPCM_SLOTS        28
#define MPCM_VOICES       (MPCM_CHIPS * MPCM_SLOTS)
#define MPCM_BLOCK        64          /* default chip samples per control block */
#define MPCM_BLOCK_ATTACK 8           /* default while a voice is in its attack */
#define MPCM_BLOCK_MAX    1024

/* A sample as its 12-byte header in the sample ROM describes it. */
typedef struct {
    uint32_t start;        /* 22-bit address in the chip's address space */
    uint32_t loop, end;    /* in samples */
    uint8_t format;        /* bit 2: 12-bit packed, else signed 8-bit */
} mpcm_sample_t;

typedef struct mpcm_backend {
    void *ctx;
    /* Start voice v (0..MPCM_VOICES-1) from the sample's beginning. bank is the
     * chip's bank register when the sample was selected (addresses 0x100000..
     * 0x1fffff). freq: source samples per second; gain, left, right: the
     * values to start at. */
    void (*start)(void *ctx, unsigned v, const mpcm_sample_t *sample, unsigned chip, unsigned bank,
                  double freq, float gain, float left, float right);
    /* Ramp voice v to these values over `chip_samples` chip samples. */
    void (*update)(void *ctx, unsigned v, double freq, float gain, float left, float right,
                   unsigned chip_samples);
    /* Silence voice v (its envelope reached zero, or it was retriggered on a
     * new sample: start follows). */
    void (*stop)(void *ctx, unsigned v);
} mpcm_backend_t;

typedef struct {
    int32_t volume;                      /* EG units << 16 */
    uint8_t state;                       /* attack, decay1, decay2, release */
    bool reverb;
    int32_t attack_rate, decay1_rate, decay2_rate, release_rate, decay_level;
} mpcm_envelope_t;

typedef struct {
    uint16_t phase;
    uint32_t phase_step;
    const int32_t *table, *scale;
} mpcm_lfo_t;

typedef struct {
    uint8_t regs[11];
    bool playing, sounding;              /* key/EG state; backend voice active */
    mpcm_sample_t sample;
    uint8_t attack_reg, decay1_reg, decay2_reg, decay_level_reg, release_reg, key_rate_scale;
    uint8_t lfo_vibrato_reg, lfo_amplitude_reg;
    uint8_t octave, bank;
    uint16_t pitch;
    uint32_t step;                       /* 1/4096 sample per chip sample */
    uint32_t pan;
    uint32_t total_level, dest_total_level;
    int32_t total_level_step;
    mpcm_envelope_t env;
    uint8_t lfo_frequency, vibrato, tremolo;
    mpcm_lfo_t pitch_lfo, amplitude_lfo;
    bool restart;                        /* key-on since the last block */
    bool dirty;                          /* pitch, pan or TL set since the last block: apply at once */
} mpcm_slot_t;

typedef struct {
    const uint8_t *rom[MPCM_CHIPS];      /* sample header tables (first 512 x 12 bytes) */
    uint32_t rom_bytes[MPCM_CHIPS];
    mpcm_backend_t backend;
    float chip_gain;                     /* the board's mix gain per MultiPCM (0.5) */
    unsigned block, block_attack;        /* control block lengths, chip samples */
    float rate;                          /* chip samples per second: clock / 224 */
    unsigned bank[MPCM_CHIPS];
    unsigned cur_slot[MPCM_CHIPS], address[MPCM_CHIPS];
    mpcm_slot_t slots[MPCM_VOICES];
    uint32_t freq_step[0x400], attack_step[0x40], decay_release_step[0x40];
    int32_t left_pan[0x800], right_pan[0x800], linear_to_exp[0x400];
    int32_t total_level_steps[2];
    int32_t pitch_table[256], amplitude_table[256];
    int32_t pitch_scale[8][256], amplitude_scale[8][256];
} mpcm_t;

/* clock: the chips' input clock (10 MHz on this board). rom[c]: chip c's
 * sample ROM as the chip addresses it (the header table at 0); the engine
 * reads only the 512 headers, the backend reads the sample data. */
void mpcm_init(mpcm_t *m, uint32_t clock, const uint8_t *const rom[MPCM_CHIPS],
               const uint32_t rom_bytes[MPCM_CHIPS], const mpcm_backend_t *backend);
/* A register write, as MultiPcm::write: offset 0 data, 1 slot, 2 register. */
void mpcm_write(mpcm_t *m, unsigned chip, unsigned offset, uint8_t data);
void mpcm_set_bank(mpcm_t *m, unsigned chip, unsigned bank);
/* Control block lengths in chip samples (default MPCM_BLOCK and
 * MPCM_BLOCK_ATTACK; at most MPCM_BLOCK_MAX). Longer blocks cost the CPU and
 * the mixer less (fewer, longer mixing rounds) and delay register writes by
 * up to a block. */
void mpcm_set_blocks(mpcm_t *m, unsigned steady, unsigned attack);
/* Advance n chip samples (1..MPCM_BLOCK_MAX): one control block. Register
 * writes since the previous call take effect at its start. */
void mpcm_advance(mpcm_t *m, unsigned n);
/* The block length to use next: the attack length while any voice is in its
 * attack (the envelope's fastest and most curved phase) or about to start,
 * else the steady length. */
unsigned mpcm_block_hint(const mpcm_t *m);
/* Voices the backend is playing. */
unsigned mpcm_sounding(const mpcm_t *m);
#endif
