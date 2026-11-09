/* MultiPCM at control rate: see mpcm.h.
 *
 * The tables and the per-sample state updates are MAME's
 * (src/devices/sound/multipcm.cpp, BSD-3-Clause, Miguel Angel Horna), as
 * upstream's src/runtime/multipcm.cpp has them, expression for expression;
 * what differs is that a block of MPCM_BLOCK samples is advanced at once and
 * the sample playback itself is the backend's. */
#include "mpcm.h"
#include <math.h>
#include <string.h>

#define TL_SHIFT 12
#define EG_SHIFT 16
#define LFO_SHIFT 8

enum { ATTACK, DECAY1, DECAY2, RELEASE };

/* Times are based on a 44100Hz timebase (MAME). */
static const double BASE_TIMES[64] = {
    0,       0,       0,       0,       6222.95, 4978.37, 4148.66, 3556.01, 3111.47, 2489.21, 2074.33, 1778.00, 1555.74,
    1244.63, 1037.19, 889.02,  777.87,  622.31,  518.59,  444.54,  388.93,  311.16,  259.32,  222.27,  194.47,  155.60,
    129.66,  111.16,  97.23,   77.82,   64.85,   55.60,   48.62,   38.91,   32.43,   27.80,   24.31,   19.46,   16.24,
    13.92,   12.15,   9.75,    8.12,    6.98,    6.08,    4.90,    4.08,    3.49,    3.04,    2.49,    2.13,    1.90,
    1.72,    1.41,    1.18,    1.04,    0.91,    0.73,    0.59,    0.50,    0.45,    0.45,    0.45,    0.45};
static const float LFO_FREQ[8] = {0.168f, 2.019f, 3.196f, 4.206f, 5.215f, 5.888f, 6.224f, 7.066f};
static const float PHASE_SCALE_LIMIT[8] = {0.0f, 3.378f, 5.065f, 6.750f, 10.114f, 20.170f, 40.180f, 79.307f};
static const float AMPLITUDE_SCALE_LIMIT[8] = {0.0f, 0.4f, 0.8f, 1.5f, 3.0f, 6.0f, 12.0f, 24.0f};
static const int8_t VALUE_TO_CHANNEL[32] = {0,  1,  2,  3,  4,  5,  6,  -1, 7,  8,  9,  10, 11, 12, 13, -1,
                                            14, 15, 16, 17, 18, 19, 20, -1, 21, 22, 23, 24, 25, 26, 27, -1};

static uint32_t value_to_fixed(uint32_t bits, float value) { return (uint32_t)((float)(1u << bits) * value); }

static void lfo_init(mpcm_t *m) {
    for (int32_t i = 0; i < 256; ++i) {
        if (i < 64) m->pitch_table[i] = i * 2 + 128;
        else if (i < 128) m->pitch_table[i] = 383 - i * 2;
        else if (i < 192) m->pitch_table[i] = 384 - i * 2;
        else m->pitch_table[i] = i * 2 - 383;
        m->amplitude_table[i] = i < 128 ? 255 - i * 2 : i * 2 - 256;
    }
    for (int t = 0; t < 8; ++t) {
        float limit = PHASE_SCALE_LIMIT[t];
        for (int32_t i = -128; i < 128; ++i) {
            const float value = (limit * (float)i) / 128.0f;
            m->pitch_scale[t][i + 128] = (int32_t)value_to_fixed(LFO_SHIFT, powf(2.0f, value / 1200.0f));
        }
        limit = -AMPLITUDE_SCALE_LIMIT[t];
        for (int32_t i = 0; i < 256; ++i) {
            const float value = (limit * (float)i) / 256.0f;
            m->amplitude_scale[t][i] = (int32_t)value_to_fixed(LFO_SHIFT, powf(10.0f, value / 20.0f));
        }
    }
}

void mpcm_init(mpcm_t *m, uint32_t clock, const uint8_t *const rom[MPCM_CHIPS],
               const uint32_t rom_bytes[MPCM_CHIPS], const mpcm_backend_t *backend) {
    memset(m, 0, sizeof(*m));
    for (unsigned c = 0; c < MPCM_CHIPS; ++c) { m->rom[c] = rom[c]; m->rom_bytes[c] = rom_bytes[c]; }
    m->backend = *backend;
    m->chip_gain = 0.5f;
    m->block = MPCM_BLOCK;
    m->block_attack = MPCM_BLOCK_ATTACK;
    m->rate = (float)clock / 224;
    for (int32_t level = 0; level < 0x80; ++level) {
        const float vol_db = (float)level * (-24.0f) / 64.0f;
        const float total_level = powf(10.0f, vol_db / 20.0f) / 4.0f;
        for (int32_t pan = 0; pan < 0x10; ++pan) {
            float pan_left, pan_right;
            if (pan == 0x8) pan_left = pan_right = 0.0f;
            else if (pan == 0x0) pan_left = pan_right = 1.0f;
            else if (pan & 0x8) {
                pan_left = 1.0f;
                const int32_t inverted_pan = 0x10 - pan;
                pan_right = powf(10.0f, ((float)inverted_pan * (-12.0f) / 4.0f) / 20.0f);
                if ((inverted_pan & 0x7) == 7) pan_right = 0.0f;
            } else {
                pan_right = 1.0f;
                pan_left = powf(10.0f, ((float)pan * (-12.0f) / 4.0f) / 20.0f);
                if ((pan & 0x7) == 7) pan_left = 0.0f;
            }
            m->left_pan[(pan << 7) | level] = (int32_t)value_to_fixed(TL_SHIFT, pan_left * total_level);
            m->right_pan[(pan << 7) | level] = (int32_t)value_to_fixed(TL_SHIFT, pan_right * total_level);
        }
    }
    for (int32_t i = 0; i < 0x400; ++i)
        m->freq_step[i] = value_to_fixed(TL_SHIFT, m->rate * (1024.0f + (float)i) / 1024.0f);
    const double attack_decay_ratio = 14.32833;
    for (int32_t i = 4; i < 0x40; ++i) {
        m->attack_step[i] = (uint32_t)((float)(0x400 << EG_SHIFT) / (float)(BASE_TIMES[i] * 44100.0 / 1000.0));
        m->decay_release_step[i] =
            (uint32_t)((float)(0x400 << EG_SHIFT) / (float)(BASE_TIMES[i] * attack_decay_ratio * 44100.0 / 1000.0));
    }
    m->attack_step[0x3f] = 0x400u << EG_SHIFT;
    m->total_level_steps[0] = (int32_t)(-(float)(0x80 << TL_SHIFT) / (78.2f * 44100.0f / 1000.0f));
    m->total_level_steps[1] = (int32_t)((float)(0x80 << TL_SHIFT) / (78.2f * 2 * 44100.0f / 1000.0f));
    for (int32_t i = 0; i < 0x400; ++i) {
        const float db = -(96.0f - (96.0f * (float)i / (float)0x400));
        m->linear_to_exp[i] = (int32_t)value_to_fixed(TL_SHIFT, powf(10.0f, db / 20.0f));
    }
    lfo_init(m);
}

static uint8_t header_byte(const mpcm_t *m, unsigned chip, uint32_t address) {
    return address < m->rom_bytes[chip] ? m->rom[chip][address] : 0;
}

static void init_sample(const mpcm_t *m, unsigned chip, mpcm_slot_t *s, uint32_t index) {
    const uint32_t a = index * 12;
#define B(n) header_byte(m, chip, a + (n))
    uint32_t start = (uint32_t)B(0) << 16 | (uint32_t)B(1) << 8 | B(2);
    s->sample.format = (uint8_t)((start >> 20) & 0xfe);
    s->sample.start = start & 0x3fffff;
    s->sample.loop = (uint32_t)B(3) << 8 | B(4);
    s->sample.end = 0x10000u - ((uint32_t)B(5) << 8 | B(6));
    s->attack_reg = (B(8) >> 4) & 0xf;
    s->decay1_reg = B(8) & 0xf;
    s->decay2_reg = B(9) & 0xf;
    s->decay_level_reg = (B(9) >> 4) & 0xf;
    s->release_reg = B(10) & 0xf;
    s->key_rate_scale = (B(10) >> 4) & 0xf;
    s->lfo_vibrato_reg = B(7);
    s->lfo_amplitude_reg = B(11) & 0xf;
#undef B
}

static uint32_t get_rate(const uint32_t *steps, int32_t rate, uint32_t val) {
    if (val == 0) return steps[0];
    if (val == 0xf) return steps[0x3f];
    int r = 4 * (int)val + rate;
    r = r < 0 ? 0 : r > 0x3f ? 0x3f : r;
    return steps[r];
}

static void envelope_calc(const mpcm_t *m, mpcm_slot_t *s) {
    int32_t octave = s->octave;
    if (octave & 8) octave -= 16;
    const int32_t rate = s->key_rate_scale != 0xf ? (octave + s->key_rate_scale) * 2 + ((s->pitch >> 9) & 1) : 0;
    s->env.attack_rate = (int32_t)get_rate(m->attack_step, rate, s->attack_reg);
    s->env.decay1_rate = (int32_t)get_rate(m->decay_release_step, rate, s->decay1_reg);
    s->env.decay2_rate = (int32_t)get_rate(m->decay_release_step, rate, s->decay2_reg);
    s->env.release_rate = (int32_t)get_rate(m->decay_release_step, rate, s->release_reg);
    s->env.decay_level = 0xf - s->decay_level_reg;
    s->env.reverb = false; /* MAME never sets it on this chip */
}

static void retrigger(const mpcm_t *m, mpcm_slot_t *s) {
    s->total_level = s->dest_total_level << TL_SHIFT;
    envelope_calc(m, s);
    s->env.state = ATTACK;
    s->env.volume = (0x3ff - 0x2a0) << EG_SHIFT;
    s->restart = true;
}

static void update_step(const mpcm_t *m, mpcm_slot_t *s) {
    const uint8_t oct = (uint8_t)((s->octave - 1) & 0xf);
    uint32_t pitch = m->freq_step[s->pitch];
    if (oct & 0x8) pitch >>= (16 - oct);
    else pitch <<= oct;
    s->step = (uint32_t)((float)pitch / m->rate);
}

static void lfo_compute_step(const mpcm_t *m, mpcm_lfo_t *lfo, uint32_t frequency, uint32_t scale, int amplitude) {
    const float step = LFO_FREQ[frequency] * 256.0f / m->rate;
    lfo->phase_step = (uint32_t)((float)(1 << LFO_SHIFT) * step);
    lfo->table = amplitude ? m->amplitude_table : m->pitch_table;
    lfo->scale = amplitude ? m->amplitude_scale[scale] : m->pitch_scale[scale];
}

static void write_slot(mpcm_t *m, unsigned chip, mpcm_slot_t *s, int reg, uint8_t data) {
    s->regs[reg] = data;
    switch (reg) {
    case 0:
        s->pan = (data >> 4) & 0xf;
        s->dirty = true;
        break;
    case 1:
        init_sample(m, chip, s, s->regs[1] | ((uint32_t)(s->regs[2] & 1) << 8));
        s->bank = (uint8_t)m->bank[chip];
        s->regs[7] = (uint8_t)(s->attack_reg << 4 | s->decay1_reg);
        s->regs[8] = (uint8_t)(s->decay_level_reg << 4 | s->decay2_reg);
        s->regs[9] = (uint8_t)(s->key_rate_scale << 4 | s->release_reg);
        write_slot(m, chip, s, 6, s->lfo_vibrato_reg);
        write_slot(m, chip, s, 10, s->lfo_amplitude_reg);
        if (s->playing) retrigger(m, s);
        break;
    case 2:
    case 3:
        s->octave = s->regs[3] >> 4;
        s->pitch = (uint16_t)(((s->regs[3] & 0xf) << 6) | (s->regs[2] >> 2));
        update_step(m, s);
        s->dirty = true;
        break;
    case 4:
        if (data & 0x80) {
            s->playing = true;
            retrigger(m, s);
        } else if (s->playing) {
            if (s->release_reg != 0xf) s->env.state = RELEASE;
            else s->playing = false;
        }
        break;
    case 5:
        s->dest_total_level = (data >> 1) & 0x7f;
        if (!(data & 1)) {
            s->total_level_step = (s->total_level >> TL_SHIFT) > s->dest_total_level ? m->total_level_steps[0]
                                                                                     : m->total_level_steps[1];
        } else {
            s->total_level = s->dest_total_level << TL_SHIFT;
            s->dirty = true;
        }
        break;
    case 6:
    case 10:
        s->lfo_frequency = (s->regs[6] >> 3) & 7;
        s->vibrato = s->regs[6] & 7;
        s->tremolo = s->regs[10] & 7;
        if (data) {
            lfo_compute_step(m, &s->pitch_lfo, s->lfo_frequency, s->vibrato, 0);
            lfo_compute_step(m, &s->amplitude_lfo, s->lfo_frequency, s->tremolo, 1);
        }
        break;
    case 7:
    case 8:
    case 9:
        s->attack_reg = s->regs[7] >> 4;
        s->decay1_reg = s->regs[7] & 0xf;
        s->decay_level_reg = s->regs[8] >> 4;
        s->decay2_reg = s->regs[8] & 0xf;
        s->key_rate_scale = s->regs[9] >> 4;
        s->release_reg = s->regs[9] & 0xf;
        envelope_calc(m, s);
        break;
    }
}

void mpcm_write(mpcm_t *m, unsigned chip, unsigned offset, uint8_t data) {
    if (chip >= MPCM_CHIPS) return;
    switch (offset) {
    case 0:
        if (m->address[chip] < 11 && m->cur_slot[chip] < MPCM_SLOTS)
            write_slot(m, chip, &m->slots[chip * MPCM_SLOTS + m->cur_slot[chip]], (int)m->address[chip], data);
        break;
    case 1: {
        const int8_t slot = VALUE_TO_CHANNEL[data & 0x1f];
        m->cur_slot[chip] = slot < 0 ? MPCM_SLOTS : (unsigned)slot;
        break;
    }
    case 2: m->address[chip] = data; break;
    default: break;
    }
}

void mpcm_set_bank(mpcm_t *m, unsigned chip, unsigned bank) {
    if (chip < MPCM_CHIPS) m->bank[chip] = bank & 3;
}

/* MAME's per-sample envelope update, n times; linear phases in closed form
 * (the same integers), the attack sample by sample. Stops early when the
 * release ends (playing cleared). */
static void envelope_advance(mpcm_slot_t *s, unsigned n) {
    mpcm_envelope_t *e = &s->env;
    while (n && s->playing) {
        switch (e->state) {
        case ATTACK:
            e->volume += (int32_t)(((int64_t)((0x817 << (EG_SHIFT - 1)) - e->volume) * e->attack_rate) >> 24);
            --n;
            if (e->volume >= (0x3ff << EG_SHIFT)) {
                e->state = e->decay1_rate >= (0x400 << EG_SHIFT) ? DECAY2 : DECAY1;
                e->volume = 0x3ff << EG_SHIFT;
            }
            break;
        case DECAY1: {
            /* Per sample: volume -= rate (floor 0), then to DECAY2 once
             * volume >> 22 <= decay_level. */
            const int64_t limit = ((int64_t)e->decay_level + 1) << (EG_SHIFT + 6); /* below this: done */
            unsigned k = n;                                                         /* samples in DECAY1 */
            if (e->decay1_rate > 0) {
                const int64_t over = (int64_t)e->volume - limit; /* >= 0: still above */
                const int64_t need = over < 0 ? 1 : over / e->decay1_rate + 1;
                if ((uint64_t)need < k) k = (unsigned)need;
            } else if (e->volume < limit) {
                k = 1;
            }
            int64_t v = (int64_t)e->volume - (int64_t)e->decay1_rate * k;
            e->volume = v <= 0 ? 0 : (int32_t)v;
            n -= k;
            if ((e->volume >> (EG_SHIFT + 6)) <= e->decay_level) e->state = DECAY2;
            break;
        }
        case DECAY2: {
            int64_t v = (int64_t)e->volume - (int64_t)e->decay2_rate * n;
            e->volume = v <= 0 ? 0 : (int32_t)v;
            n = 0;
            break;
        }
        case RELEASE: {
            if (e->release_rate <= 0) { n = 0; break; }
            const int64_t need = ((int64_t)e->volume + e->release_rate - 1) / e->release_rate; /* to reach <= 0 */
            if (need <= (int64_t)n) {
                e->volume = 0;
                s->playing = false;
                n = 0;
            } else {
                e->volume -= (int32_t)((int64_t)e->release_rate * n);
                n = 0;
            }
            break;
        }
        default: n = 0; break;
        }
    }
}

static void total_level_advance(mpcm_slot_t *s, unsigned n) {
    while (n-- && (s->total_level >> TL_SHIFT) != s->dest_total_level) s->total_level += (uint32_t)s->total_level_step;
}

static int32_t lfo_value(const mpcm_lfo_t *lfo) {
    return lfo->scale[lfo->table[(lfo->phase >> LFO_SHIFT) & 0xff]] << (TL_SHIFT - LFO_SHIFT);
}

/* Frequency, gain and levels of a slot as its state stands. */
static void slot_values(const mpcm_t *m, const mpcm_slot_t *s, double *freq, float *gain, float *left, float *right) {
    uint32_t step = s->step;
    if (s->vibrato) step = (uint32_t)(((uint64_t)step * (uint32_t)lfo_value(&s->pitch_lfo)) >> TL_SHIFT);
    *freq = (double)step / (1 << TL_SHIFT) * m->rate;
    float g = (float)m->linear_to_exp[(s->env.volume >> EG_SHIFT) & 0x3ff] / (1 << TL_SHIFT);
    if (s->tremolo) g *= (float)lfo_value(&s->amplitude_lfo) / (1 << TL_SHIFT);
    if (!s->playing) g = 0;
    *gain = g;
    const uint32_t vol = (s->total_level >> TL_SHIFT) | (s->pan << 7);
    /* MAME: (sample * eg) >> 10 is x4 eg, the pan table carries the /4. */
    *left = 4.0f * (float)m->left_pan[vol & 0x7ff] / (1 << TL_SHIFT) * m->chip_gain;
    *right = 4.0f * (float)m->right_pan[vol & 0x7ff] / (1 << TL_SHIFT) * m->chip_gain;
}

void mpcm_advance(mpcm_t *m, unsigned n) {
    const mpcm_backend_t *b = &m->backend;
    if (n == 0 || n > MPCM_BLOCK_MAX) n = MPCM_BLOCK_MAX;
    for (unsigned v = 0; v < MPCM_VOICES; ++v) {
        mpcm_slot_t *s = &m->slots[v];
        double freq; float gain, left, right;
        if (s->restart) {
            s->restart = s->dirty = false;
            if (s->sounding) b->stop(b->ctx, v);
            /* MAME updates the envelope before it scales a sample: the first
             * sample already has one update (an instant attack is at full
             * level from it). Start from there; the block then ramps on. */
            mpcm_slot_t first = *s;
            envelope_advance(&first, 1);
            slot_values(m, &first, &freq, &gain, &left, &right);
            b->start(b->ctx, v, &s->sample, v / MPCM_SLOTS, s->bank, freq, gain, left, right);
            s->sounding = true;
        }
        if (!s->sounding) { s->dirty = false; continue; }
        if (!s->playing) { b->stop(b->ctx, v); s->sounding = false; s->dirty = false; continue; }
        if (s->dirty) {
            /* The chip applies these at once: so does the backend, from the
             * values the block starts at. */
            s->dirty = false;
            slot_values(m, s, &freq, &gain, &left, &right);
            b->update(b->ctx, v, freq, gain, left, right, 0);
        }
        /* The block, in MAME's per-sample order: TL step, LFOs, envelope. */
        total_level_advance(s, n);
        if (s->vibrato) s->pitch_lfo.phase = (uint16_t)(s->pitch_lfo.phase + s->pitch_lfo.phase_step * n);
        if (s->tremolo) s->amplitude_lfo.phase = (uint16_t)(s->amplitude_lfo.phase + s->amplitude_lfo.phase_step * n);
        envelope_advance(s, n);
        slot_values(m, s, &freq, &gain, &left, &right);
        b->update(b->ctx, v, freq, gain, left, right, n);
    }
}

unsigned mpcm_block_hint(const mpcm_t *m) {
    for (unsigned v = 0; v < MPCM_VOICES; ++v) {
        const mpcm_slot_t *s = &m->slots[v];
        if (s->restart || (s->playing && s->env.state == ATTACK)) return m->block_attack;
    }
    return m->block;
}

void mpcm_set_blocks(mpcm_t *m, unsigned steady, unsigned attack) {
    m->block = steady < 1 ? 1 : steady > MPCM_BLOCK_MAX ? MPCM_BLOCK_MAX : steady;
    m->block_attack = attack < 1 ? 1 : attack > m->block ? m->block : attack;
}

unsigned mpcm_sounding(const mpcm_t *m) {
    unsigned n = 0;
    for (unsigned v = 0; v < MPCM_VOICES; ++v) n += m->slots[v].sounding;
    return n;
}
