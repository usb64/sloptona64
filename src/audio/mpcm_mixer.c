/* The MultiPCM engine on libdragon's mixer: see mpcm_mixer.h. */
#include "mpcm_mixer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER_BYTES (512 * 12)

typedef struct {
    waveform_t wave;
    int channel;                 /* -1: none */
    unsigned chip, bank;
    mpcm_sample_t sample;
    float loudness;              /* last gain x max(left, right): for stealing */
} voice_t;

static struct {
    bool ready;
    mpcm_t *engine;
    voice_t voice[MPCM_VOICES];
    int8_t owner[MIXER_MAX_CHANNELS];
    int first, count;
    pi_addr_t rom[MPCM_CHIPS];
    uint32_t rom_bytes[MPCM_CHIPS];
    uint8_t *headers[MPCM_CHIPS];
    uint8_t *bounce;               /* uncached: 129 x 3 bytes of 12-bit data, + 1 for parity */
    struct resident {              /* samples kept in RDRAM, played by the RSP directly */
        uint8_t chip, bank, format;
        uint32_t start, end;
        void *data;                /* uncached; 8-bit as in ROM, 12-bit as 16-bit */
        uint32_t bytes, last_used;
    } resident[256];
    uint32_t resident_bytes, resident_budget, clock_uses;
    float out_rate, chip_rate;
    double chip_to_out, out_debt;  /* output samples per chip sample; fractional carry */
    int ramp;                      /* output samples of the block being run */
    mpcm_mixer_stats_t stats;
} mm;

/* ---- Sample data from the cartridge -------------------------------------- */
static uint32_t physical(const voice_t *v, uint32_t logical) {
    logical &= 0x3fffff;
    if (logical < 0x100000) return logical;
    if (logical < 0x200000) return v->bank * 0x100000 + (logical - 0x100000);
    return UINT32_MAX;  /* unmapped: reads as zero */
}

/* Bytes [address, address + n) of the voice's chip ROM, zero where unmapped
 * or past the end. The banked window never straddles in one sample, but a
 * read may: split at the 1 MiB boundaries.
 *
 * dma_read writes through the destination's uncached alias and does not touch
 * the CPU's data cache, and needs RAM and cartridge addresses of the same
 * parity. Destinations are the mixer's sample buffers (uncached, read by the
 * RSP) or the uncached bounce buffer below. */
static void rom_bytes(const voice_t *v, uint32_t address, uint8_t *out, uint32_t n) {
    while (n) {
        const uint32_t boundary = (address & ~0xfffffu) + 0x100000u;
        const uint32_t chunk = boundary - address < n ? boundary - address : n;
        const uint32_t p = physical(v, address);
        const uint32_t size = mm.rom_bytes[v->chip];
        if (p == UINT32_MAX || p >= size) memset(out, 0, chunk);
        else {
            const uint32_t avail = size - p < chunk ? size - p : chunk;
            dma_read(out, mm.rom[v->chip] + p, avail);
            if (avail < chunk) memset(out + avail, 0, chunk - avail);
        }
        address += chunk; out += chunk; n -= chunk;
    }
}

static void voice_read(void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking) {
    (void)seeking;
    voice_t *v = ctx;
    if (!(v->sample.format & 4)) {
        int8_t *dst = samplebuffer_append(sbuf, wlen);
        rom_bytes(v, v->sample.start + (uint32_t)wpos, (uint8_t *)dst, (uint32_t)wlen);
        return;
    }
    /* 12-bit: two samples in three bytes, "ab.c" then "..C.AB" (MAME),
     * unpacked by the CPU from an uncached bounce buffer (see rom_bytes). */
    int16_t *dst = samplebuffer_append(sbuf, wlen);
    while (wlen > 0) {
        const int n = wlen < 256 ? wlen : 256;
        const uint32_t first = (uint32_t)wpos >> 1, last = ((uint32_t)wpos + (uint32_t)n - 1) >> 1;
        const uint32_t address = v->sample.start + first * 3;
        uint8_t *raw = mm.bounce + (physical(v, address) & 1);  /* same parity as the cartridge address */
        rom_bytes(v, address, raw, (last - first + 1) * 3);
        for (int i = 0; i < n; ++i) {
            const uint32_t s = (uint32_t)wpos + (uint32_t)i;
            const uint8_t *b = raw + ((s >> 1) - first) * 3;
            dst[i] = (s & 1) ? (int16_t)((b[2] << 8) | (b[1] & 0xf0)) : (int16_t)((b[0] << 8) | ((b[1] & 0xf) << 4));
        }
        dst += n; wpos += n; wlen -= n;
    }
}

/* ---- Resident samples ----------------------------------------------------- */
/* The RSP reads a resident sample straight from RDRAM: no read callback, no
 * DMA during mixing. Effects reuse a small set of samples all race long (the
 * engine layers loop throughout), so they are loaded once, converted to what
 * the mixer plays (8-bit as in ROM; 12-bit unpacked to 16-bit). Over the
 * budget, the least recently used one not playing is freed, else the voice
 * streams from the cartridge instead. */
static bool same_sample(const struct resident *r, unsigned chip, unsigned bank, const mpcm_sample_t *s) {
    const bool banked = (s->start & 0x3fffff) >= 0x100000;
    return r->data && r->chip == chip && r->start == s->start && r->end == s->end &&
           r->format == (s->format & 4) && (!banked || r->bank == bank);
}

static bool in_use(const struct resident *r) {
    for (unsigned v = 0; v < MPCM_VOICES; ++v)
        if (mm.voice[v].channel >= 0 && mm.voice[v].wave.mem == r->data) return true;
    return false;
}

static void *resident_get(unsigned chip, unsigned bank, const mpcm_sample_t *s) {
    struct resident *free_slot = NULL;
    for (unsigned i = 0; i < sizeof(mm.resident) / sizeof(mm.resident[0]); ++i) {
        struct resident *r = &mm.resident[i];
        if (same_sample(r, chip, bank, s)) { r->last_used = ++mm.clock_uses; return r->data; }
        if (!r->data && !free_slot) free_slot = r;
    }
    const bool twelve = (s->format & 4) != 0;
    const uint32_t samples = s->end, bytes = (twelve ? 2 : 1) * samples + 16; /* + guard for interpolation */
    while (mm.resident_bytes + bytes > mm.resident_budget || !free_slot) {
        struct resident *victim = NULL;
        for (unsigned i = 0; i < sizeof(mm.resident) / sizeof(mm.resident[0]); ++i) {
            struct resident *r = &mm.resident[i];
            if (r->data && !in_use(r) && (!victim || r->last_used < victim->last_used)) victim = r;
        }
        if (!victim) return NULL;
        free_uncached(victim->data);
        mm.resident_bytes -= victim->bytes;
        memset(victim, 0, sizeof(*victim));
        if (!free_slot) free_slot = victim;
    }
    uint8_t *data = malloc_uncached_aligned(16, bytes);
    if (!data) return NULL;
    memset(data, 0, bytes);
    voice_t tmp = { .chip = chip, .bank = bank, .sample = *s };
    if (!twelve) {
        /* DMA needs RAM and cartridge addresses of the same parity: read to
         * the bounce-aligned spot, then move down if it is odd. */
        const uint32_t odd = physical(&tmp, s->start) & 1;
        rom_bytes(&tmp, s->start, data + odd, samples);
        if (odd) memmove(data, data + 1, samples);
    } else {
        int16_t *out = (int16_t *)data;
        for (uint32_t pos = 0; pos < samples; pos += 256) {
            const uint32_t n = samples - pos < 256 ? samples - pos : 256;
            const uint32_t first = pos >> 1, last = (pos + n - 1) >> 1;
            const uint32_t address = s->start + first * 3;
            uint8_t *raw = mm.bounce + (physical(&tmp, address) & 1);
            rom_bytes(&tmp, address, raw, (last - first + 1) * 3);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t k = pos + i;
                const uint8_t *b = raw + ((k >> 1) - first) * 3;
                out[k] = (k & 1) ? (int16_t)((b[2] << 8) | (b[1] & 0xf0)) : (int16_t)((b[0] << 8) | ((b[1] & 0xf) << 4));
            }
        }
    }
    *free_slot = (struct resident){ (uint8_t)chip, (uint8_t)bank, (uint8_t)(s->format & 4), s->start, s->end,
                                    data, bytes, ++mm.clock_uses };
    mm.resident_bytes += bytes;
    ++mm.stats.resident_loads;
    return data;
}

int mpcm_mixer_preload(unsigned chip, unsigned bank, unsigned index) {
    if (!mm.ready || chip >= MPCM_CHIPS || index >= 512) return -1;
    const uint8_t *h = mm.headers[chip] + index * 12;
    const uint32_t start = (uint32_t)h[0] << 16 | (uint32_t)h[1] << 8 | h[2];
    mpcm_sample_t s = { start & 0x3fffff, (uint32_t)h[3] << 8 | h[4], 0x10000u - ((uint32_t)h[5] << 8 | h[6]),
                        (uint8_t)((start >> 20) & 0xfe) };
    return resident_get(chip, bank, &s) ? 0 : -1;
}

/* ---- Backend -------------------------------------------------------------- */
static int take_channel(unsigned self) {
    for (int c = 0; c < mm.count; ++c)
        if (mm.owner[c] < 0) return c;
    /* All in use: take the quietest, if it is quieter than a new voice (which
     * starts near silence but is about to rise: always allowed). */
    int quietest = -1; float level = INFINITY;
    for (int c = 0; c < mm.count; ++c) {
        const voice_t *o = &mm.voice[mm.owner[c]];
        if (o->loudness < level) { level = o->loudness; quietest = c; }
    }
    if (quietest >= 0) {
        mm.voice[mm.owner[quietest]].channel = -1;
        mixer_ch_stop(mm.first + quietest);
        ++mm.stats.steals;
    }
    (void)self;
    return quietest;
}

static void backend_start(void *ctx, unsigned i, const mpcm_sample_t *s, unsigned chip, unsigned bank,
                          double freq, float gain, float left, float right) {
    (void)ctx;
    voice_t *v = &mm.voice[i];
    const int c = take_channel(i);
    if (c < 0) { v->channel = -1; ++mm.stats.refused; return; }
    mm.owner[c] = (int8_t)i;
    v->channel = c; v->chip = chip; v->bank = bank; v->sample = *s;
    v->loudness = gain * fmaxf(left, right);
    const int end = (int)s->end, loop = (int)s->loop;
    /* A fresh waveform each start: a new uuid, so the mixer never reuses
     * samples it buffered for this voice's previous sample. */
    const void *resident = mm.resident_budget ? resident_get(chip, bank, s) : NULL;
    v->wave = (waveform_t){
        .name = "mpcm", .bits = (s->format & 4) ? 16 : 8, .channels = 1,
        .frequency = (float)freq, .len = end,
        .loop_len = loop < end ? end - loop : 0,
        .read = resident ? NULL : voice_read, .ctx = v, .mem = resident,
    };
    if (!resident) ++mm.stats.streamed;
    const int ch = mm.first + c;
    mixer_ch_play(ch, &v->wave);
    mixer_ch_set_freq(ch, (float)freq);
    mixer_ch_set_gain(ch, gain);
    mixer_ch_set_vol(ch, left, right);
    int used = 0;
    for (int k = 0; k < mm.count; ++k) used += mm.owner[k] >= 0;
    if ((uint32_t)used > mm.stats.peak_channels) mm.stats.peak_channels = (uint32_t)used;
}

static void backend_update(void *ctx, unsigned i, double freq, float gain, float left, float right, unsigned n) {
    (void)ctx;
    voice_t *v = &mm.voice[i];
    if (v->channel < 0) return;
    v->loudness = gain * fmaxf(left, right);
    const int ch = mm.first + v->channel;
    if (n == 0 || mm.ramp <= 0) {
        mixer_ch_set_freq(ch, (float)freq);
        mixer_ch_set_gain(ch, gain);
        mixer_ch_set_vol(ch, left, right);
        return;
    }
    mixer_ch_set_freq_ramp(ch, (float)freq, mm.ramp, mixer_ramp_linear, 0);
    mixer_ch_set_gain_ramp(ch, gain, mm.ramp, mixer_ramp_exp, 0);
    mixer_ch_set_vol_ramp(ch, left, right, mm.ramp);
}

static void backend_stop(void *ctx, unsigned i) {
    (void)ctx;
    voice_t *v = &mm.voice[i];
    if (v->channel < 0) return;
    mixer_ch_stop(mm.first + v->channel);
    mm.owner[v->channel] = -1;
    v->channel = -1;
}

/* ---- The engine as a mixer event ------------------------------------------ */
static int engine_event(void *ctx) {
    (void)ctx;
    if (!mm.ready) return 0;
    const uint64_t t0 = get_ticks();
    const unsigned n = mpcm_block_hint(mm.engine);
    /* This block's length in output samples, carrying the fraction. */
    mm.out_debt += n * mm.chip_to_out;
    int out = (int)mm.out_debt;
    if (out < 1) out = 1;
    mm.out_debt -= out;
    mm.ramp = out;
    mpcm_advance(mm.engine, n);
    ++mm.stats.blocks;
    mm.stats.engine_ticks += get_ticks() - t0;
    return out;
}

static int load_rom(unsigned chip, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    mm.headers[chip] = malloc(HEADER_BYTES);
    const int ok = size >= HEADER_BYTES && mm.headers[chip] &&
                   fread(mm.headers[chip], 1, HEADER_BYTES, f) == HEADER_BYTES;
    fclose(f);
    if (!ok) return -1;
    const char *name = strncmp(path, "rom:/", 5) ? path : path + 4;  /* DFS path keeps the leading '/' */
    mm.rom[chip] = dfs_rom_addr(name);
    mm.rom_bytes[chip] = (uint32_t)size;
    return mm.rom[chip] ? 0 : -1;
}

int mpcm_mixer_init(const mpcm_mixer_config_t *config) {
    memset(&mm, 0, sizeof(mm));
    if (config->channels <= 0 || config->first_channel + config->channels > MIXER_MAX_CHANNELS) return -1;
    for (unsigned c = 0; c < MPCM_CHIPS; ++c)
        if (load_rom(c, config->rom_path[c])) return -1;
    mm.engine = malloc(sizeof(mpcm_t));
    mm.bounce = malloc_uncached_aligned(16, 3 * 129 + 16);
    if (!mm.engine || !mm.bounce) return -1;
    const mpcm_backend_t backend = { NULL, backend_start, backend_update, backend_stop };
    const uint8_t *roms[MPCM_CHIPS] = { mm.headers[0], mm.headers[1] };
    const uint32_t sizes[MPCM_CHIPS] = { HEADER_BYTES, HEADER_BYTES };
    mpcm_init(mm.engine, config->clock, roms, sizes, &backend);
    mm.resident_budget = config->resident_budget;
    mm.first = config->first_channel;
    mm.count = config->channels;
    for (int c = 0; c < MIXER_MAX_CHANNELS; ++c) mm.owner[c] = -1;
    for (unsigned v = 0; v < MPCM_VOICES; ++v) mm.voice[v].channel = -1;
    mm.out_rate = (float)audio_get_frequency();
    mm.chip_rate = mm.engine->rate;
    mm.chip_to_out = (double)mm.out_rate / mm.chip_rate;
    for (int c = 0; c < mm.count; ++c)
        /* 16-bit, up to four times the chip rate (eight octaves of pitch
         * steps are possible; the game's sounds stay well below this). */
        mixer_ch_set_limits(mm.first + c, 16, 4 * mm.chip_rate, 0);
    mm.ready = true;
    mixer_add_event(1, engine_event, NULL);
    return 0;
}

void mpcm_mixer_close(void) {
    if (!mm.ready) return;
    mm.ready = false;
    mixer_remove_event(engine_event, NULL);
    for (int c = 0; c < mm.count; ++c) mixer_ch_stop(mm.first + c);
    for (unsigned c = 0; c < MPCM_CHIPS; ++c) free(mm.headers[c]);
    for (unsigned i = 0; i < sizeof(mm.resident) / sizeof(mm.resident[0]); ++i)
        if (mm.resident[i].data) free_uncached(mm.resident[i].data);
    free(mm.engine);
    free_uncached(mm.bounce);
}

void mpcm_mixer_write(unsigned chip, unsigned offset, uint8_t data) { if (mm.ready) mpcm_write(mm.engine, chip, offset, data); }
void mpcm_mixer_set_bank(unsigned chip, unsigned bank) { if (mm.ready) mpcm_set_bank(mm.engine, chip, bank); }
mpcm_mixer_stats_t mpcm_mixer_stats(void) { return mm.stats; }
mpcm_t *mpcm_mixer_engine(void) { return mm.engine; }
