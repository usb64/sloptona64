/* Night's music in a giant cave: game/room_reverb.h.
 *
 * The mixer decodes VADPCM on the RSP straight into its mix, so the music's samples never reach the CPU. The reverb
 * needs them alone (not the engine and effects), so it decodes the piece a second time here, from the start, in
 * step with the mixer's own playback of it: libdragon's WAV64 VADPCM layout (tools/audioconv64/conv_wav64.cpp in
 * libdragon writes it): a 32-byte header, a 96-byte VADPCM header (the three Huffman contexts), per channel the
 * codebook (8 vectors: 4 predictors of order 2) with 3 loop taps and a pad, the skip points (sample, bit) and their
 * decoder states, then the frames, each 9 bytes Huffman-coded a nibble at a time (the frame's control byte with
 * contexts 0 and 1, its residuals with context 2).
 *
 * The decoded music, brought down to 8 kHz (a cave's tail is dull: the dry music beside it keeps its highs), goes
 * through a cave: the far walls' echoes (one delay line that repeats, softer and duller each time, heard half-way
 * through and at its end), which are heard as they are and also feed, with the music, four long damped feedback combs in
 * parallel (the tail, about four seconds), then two all-passes in series (diffusion). Fixed point throughout. Mono, as all
 * the game's sound (the author, 24 December 2026). Its output goes into a ring the mixer plays as one looping waveform in
 * memory: the RSP reads, resamples (cubic) and mixes it by itself.
 *
 * The cost (plan row 72): work goes in blocks, state in registers, no call a sample. Streamed channels (a read
 * callback) also cut every mixing round to the 128 samples they can hold, for all channels: hence the ring. */
#include <libdragon.h>
#include <string.h>
#include "room_reverb.h"

enum { RATE = 8000, RING = 2048, BLOCK = 64, MUSIC_RATE = 4 };   /* RING: 256 ms; MUSIC_RATE: the music's, over RATE */

/* ---- The decoder ----------------------------------------------------------- */
static struct {
    FILE *f;
    int len, loop_start;          /* samples (32 kHz); loop_start < 0: no loop */
    struct { int at, to; uint32_t bit; int last[2]; } jump[MUSIC_JUMPS];   /* music_jump_t, and as `loop_bit`, `loop_last` */
    int jumps, jump_next;
    int near[4], far[4];          /* predictor p: a sample is (near * the last + far * the one before) / 2048 + residual */
    int16_t huff[3][256];         /* per context, by the next 8 bits: the value (context 2's signed) << 8 | its length */
    uint32_t data_at;             /* the frames' offset in the file */
    uint32_t loop_bit;            /* the loop start's bit position in the frames */
    int loop_last[2];
    uint32_t buf[512];
    const uint32_t *next, *end;
    uint64_t bits;                /* the low `nbits` bits are the stream's next */
    int nbits;
    int sample;                   /* the next sample to decode */
    int last[2];                  /* the last sample and the one before, in quarters */
    int16_t frame[16];
    int frame_pos;                /* 16: the frame used up */
} d;

static int be16(const uint8_t *p) { return (int16_t)(p[0] << 8 | p[1]); }
static int32_t be32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]); }

static uint32_t next_word(void) {
    if (d.next == d.end) {
        const int got = d.f ? (int)fread(d.buf, 1, sizeof d.buf, d.f) : 0;
        if (got <= 0) return 0;   /* past the end: zeros */
        d.next = d.buf; d.end = d.buf + (got + 3) / 4;
    }
    return *d.next++;
}

static void seek_bit(uint32_t bit) {
    const uint32_t at = d.data_at + bit / 8, whole = at & ~3u;
    fseek(d.f, (long)whole, SEEK_SET);
    d.next = d.end = d.buf;
    d.bits = next_word();
    d.nbits = 32 - (int)((at - whole) * 8 + (bit & 7));
}

static int clamp16(int x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }

/* One frame, 16 samples. The codebook's vectors are the order-2 predictor run ahead: run a sample at a time (two
 * multiplies, not the vectors' five and a half) and to a quarter of a step, it is the mixer's decoding to within the
 * rounding. */
static void decode_frame(int16_t *out) {
    uint64_t bits = d.bits;
    int nbits = d.nbits;
#define NIBBLE(table) __extension__ ({ \
        if (nbits < 8) { bits = bits << 32 | next_word(); nbits += 32; } \
        const int code = (table)[(bits >> (nbits - 8)) & 255]; \
        nbits -= code & 15; code >> 8; })
    const int shift = NIBBLE(d.huff[0]) + 2, p = NIBBLE(d.huff[1]) & 3;
    const int near = d.near[p], far = d.far[p];
    int s1 = d.last[0], s2 = d.last[1];
    for (int16_t *const end = out + 16; out < end; ++out) {
        const int residual = NIBBLE(d.huff[2]) * (1 << shift);
        int s = ((near * s1 + far * s2) >> 11) + residual;
        if ((unsigned)(s + (32768 << 2)) >= 65536u << 2) s = clamp16(s >> 2) * 4;
        s2 = s1; s1 = s;
        *out = (int16_t)(s >> 2);
    }
#undef NIBBLE
    d.last[0] = s1; d.last[1] = s2;
    d.bits = bits; d.nbits = nbits;
}

/* The next n samples, looping where the piece loops, silence after its end. */
static void next_samples(int16_t *out, int n) {
    while (n) {
        if (d.sample >= d.len) {
            if (d.loop_start < 0) { memset(out, 0, (size_t)n * sizeof *out); return; }
            d.sample = d.loop_start;
            seek_bit(d.loop_bit);
            d.last[0] = d.loop_last[0]; d.last[1] = d.loop_last[1];
            d.frame_pos = 16;
            d.jump_next = 0;
        } else if (d.jump_next < d.jumps && d.sample == d.jump[d.jump_next].at) {   /* both on whole frames */
            const int j = d.jump_next++;
            d.sample = d.jump[j].to;
            seek_bit(d.jump[j].bit);
            d.last[0] = d.jump[j].last[0]; d.last[1] = d.jump[j].last[1];
        }
        int run = 16;
        if (d.frame_pos == 16 && n >= 16 && d.len - d.sample >= 16) decode_frame(out);
        else {
            if (d.frame_pos == 16) { decode_frame(d.frame); d.frame_pos = 0; }
            run = 16 - d.frame_pos;
            if (run > n) run = n;
            if (run > d.len - d.sample) run = d.len - d.sample;
            memcpy(out, d.frame + d.frame_pos, (size_t)run * sizeof *out);
            d.frame_pos += run;
        }
        out += run; n -= run; d.sample += run;
    }
}

/* The skip point at `sample`: its bit and the decoder's last two samples there. */
static int skip_point(FILE *f, int skips, int sample, uint32_t *bit, int last[2]) {
    for (int i = 0; i < skips; ++i) {
        uint8_t sp[8], st[16];
        fseek(f, 128 + 136 + 8 * i, SEEK_SET);
        if (fread(sp, 1, 8, f) != 8) return 0;
        if (be32(sp) != sample) continue;
        fseek(f, 128 + 136 + 8 * skips + 16 * i, SEEK_SET);
        if (fread(st, 1, 16, f) != 16) return 0;
        *bit = (uint32_t)be32(sp + 4);
        last[0] = be16(st + 14) * 4; last[1] = be16(st + 12) * 4;
        return 1;
    }
    return 0;
}

static int open_music(const char *path, bool loop, const music_jump_t *jumps, unsigned count) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[128];
    if (fread(h, 1, sizeof h, f) != sizeof h || memcmp(h, "WV64", 4) || h[5] != 1 /* VADPCM */ || h[6] != 1 /* mono */ ||
        h[32] != 4 || h[33] != 2 || !(be16(h + 34) & 1) /* Huffman */ || (h[38] && h[38] != 4) /* 4-bit residuals */) {
        fclose(f); return 0;
    }
    const int len = be32(h + 12), loop_len = be32(h + 16), loop_end = be32(h + 20);
    const uint32_t start = (uint32_t)be32(h + 24);
    const int skips = be16(h + 36);
    uint8_t cb[136];
    if (fread(cb, 1, sizeof cb, f) != sizeof cb) { fclose(f); return 0; }
    memset(&d, 0, sizeof d);
    for (int p = 0; p < 4; ++p) { d.far[p] = be16(cb + 32 * p); d.near[p] = be16(cb + 32 * p + 16); }   /* the vectors' firsts */
    /* Huffman tables, as libdragon builds them (wav64_vadpcm_init_huffman): each symbol's code fills every byte
     * that starts with it. */
    for (int c = 0; c < 3; ++c) {
        const uint8_t *lengths = h + 52 + 24 * c, *values = lengths + 8;
        for (int j = 0; j < 16; ++j) {
            const int l = lengths[j / 2] >> (4 * (~j & 1)) & 15;
            if (l == 15 || l == 0 || l > 8) continue;
            const int shift = 8 - l, code = values[j] << shift;
            for (int k = 0; k < (1 << shift); ++k) d.huff[c][(code + k) & 255] = (int16_t)((c == 2 && j > 7 ? j - 16 : j) * 256 + l);
        }
    }
    /* The loop's start: a skip point there gives its bit and decoder state. */
    d.loop_start = -1;
    const int end = loop_end > 0 ? loop_end : len;
    if (loop && loop_len > 0 && end == len && skip_point(f, skips, len - loop_len, &d.loop_bit, d.loop_last))
        d.loop_start = len - loop_len;
    for (unsigned i = 0; i < count; ++i) {
        d.jump[i].at = jumps[i].at; d.jump[i].to = jumps[i].to;
        if (!skip_point(f, skips, jumps[i].to, &d.jump[i].bit, d.jump[i].last)) { fclose(f); return 0; }
    }
    d.jumps = (int)count;
    d.f = f; d.len = len; d.data_at = start; d.frame_pos = 16;
    seek_bit(0);
    return 1;
}

/* ---- The cave ---------------------------------------------------------------- */
enum { WALLS = 3392 /* 424 ms: the far wall's echo; a multiple of BLOCK */, WALL_NEAR = 1728 /* 216 ms: the near one's */,
       PREDELAY = 448 /* 56 ms: the tail's start */, COMBS = 4, PASSES = 2, COMB_MAX = 743, PASS_MAX = 113 };
static const uint16_t comb_len[COMBS] = { 521, 601, 677, COMB_MAX };  /* 65 to 93 ms at 8 kHz */
static const uint8_t pass_len[PASSES] = { 113, 41 };
static struct room {
    int rise;                     /* feed's filter, half done */
    int16_t wall[WALLS];          /* the music and its echoes so far */
    int wall_at, wall_damp;
    int16_t comb[COMBS][COMB_MAX];
    int comb_at[COMBS], damp[COMBS];
    int16_t pass[PASSES][PASS_MAX];
    int pass_at[PASSES];
} *room;                          /* made at the first note at night, given back at the last */

static int16_t ring[RING] __attribute__((aligned(16)));
static uint32_t gen, played;    /* the 8 kHz samples made and mixed so far */
static int running;
static int channel = -1;
static float wet = 0.8f;

/* BLOCK samples of the music at 8 kHz into the walls' line, with 6 dB of headroom: a triangle over 7 samples
 * (1 2 3 4 3 2 1, over 16) every 4, whose first half is the block's four samples before. echo: the two walls'
 * echoes; in: what the tail gets, the line (music and echoes) after its pre-delay. */
static void feed(int16_t *restrict in, int *restrict echo) {
    int16_t dry[MUSIC_RATE * BLOCK];
    next_samples(dry, MUSIC_RATE * BLOCK);
    int rise = room->rise, damp = room->wall_damp;
    const int at = room->wall_at;
    /* The line's length and taps are whole blocks: no wrap inside one. */
    int16_t *const line = room->wall + at;
    const int16_t *const near = room->wall + (at + WALLS - WALL_NEAR) % WALLS;
    const int16_t *const pre = room->wall + (at + WALLS - PREDELAY) % WALLS;
    const int16_t *s = dry;
    for (int i = 0; i < BLOCK; ++i, s += MUSIC_RATE) {
        const int s3 = s[3], s23 = s3 + s[2], s13 = s23 + s[1], sum = s13 + s[0], up = s3 + s23 + s13 + sum;
        const int far = line[i];
        echo[i] = ((far + near[i]) * 3) >> 2;                   /* as loud as when each had a speaker to itself */
        in[i] = pre[i];
        damp = far + ((damp - far) >> 2);                       /* a quarter of the last kept: duller each time */
        const int v = ((rise + 4 * sum - up) >> 5) + (damp >> 1);   /* half back */
        line[i] = (int16_t)clamp16(v);
        rise = up;
    }
    room->rise = rise; room->wall_damp = damp;
    room->wall_at = at + BLOCK == WALLS ? 0 : at + BLOCK;
}

/* A comb over a block: its line read at `at`, damped (a one-pole low-pass in the loop, so the tail darkens as it decays)
 * and fed back with the input. Gains a few shifts and adds each. */
static void comb_block(int c, const int16_t *restrict in, int *restrict out) {
    int16_t *const line = room->comb[c];
    const int len = comb_len[c];
    int at = room->comb_at[c], damp = room->damp[c];
    for (int i = 0; i < BLOCK;) {
        int run = BLOCK - i;
        if (run > len - at) run = len - at;
        int16_t *l = line + at;
        for (const int end = i + run; i < end; ++i) {
            const int y = *l;
            out[i] += y;
            damp = y + ((damp - y) >> 2);                 /* a quarter of the last kept */
            int v = in[i] + damp - ((damp * 9) >> 6);    /* 0.86 back */
            if (v != (int16_t)v) v = clamp16(v);
            *l++ = (int16_t)v;
        }
        at = at + run == len ? 0 : at + run;
    }
    room->comb_at[c] = at; room->damp[c] = damp;
}

static void pass_block(int p, int *io) {
    int16_t *const line = room->pass[p];
    const int len = pass_len[p];
    int at = room->pass_at[p];
    for (int i = 0; i < BLOCK; ++i) {
        const int b = line[at];
        int v = io[i] + (b >> 1);
        if (v != (int16_t)v) v = clamp16(v);
        line[at] = (int16_t)v;
        io[i] = b - (io[i] >> 1);
        if (++at == len) at = 0;
    }
    room->pass_at[p] = at;
}

/* The next BLOCK samples into the ring (whose size BLOCK divides). */
static void generate(void) {
    int16_t in[BLOCK];
    int echo[BLOCK], sum[BLOCK] = { 0 };
    feed(in, echo);
    for (int c = 0; c < COMBS; ++c) comb_block(c, in, sum);
    int16_t *const out = ring + (gen & (RING - 1));
    for (int i = 0; i < BLOCK; ++i) sum[i] >>= 3;
    for (int p = 0; p < PASSES; ++p) pass_block(p, sum);
    for (int i = 0; i < BLOCK; ++i) out[i] = (int16_t)clamp16(sum[i] + echo[i]);
    data_cache_hit_writeback(out, BLOCK * sizeof *out);   /* the RSP reads it from RDRAM */
    gen += BLOCK;
}

static waveform_t wave = { .name = "reverb", .bits = 16, .channels = 1, .frequency = RATE, .len = RING, .loop_len = RING,
                           .mem = ring };

void room_reverb_init(int ch) {
    channel = ch;
    mixer_ch_set_limits(ch, 16, RATE, 0);
}

void room_reverb_stop(void) {
    if (!running) return;
    mixer_ch_stop(channel);
    running = 0;
    free(room); room = NULL;
    if (d.f) { fclose(d.f); d.f = NULL; }
}

int room_reverb_start(const char *path, bool loop, const music_jump_t *jumps, unsigned count) {
    room_reverb_stop();
    if (channel < 0 || !open_music(path, loop, jumps, count)) return 0;
    room = calloc(1, sizeof *room);
    assert(room);
    gen = played = 0;
    running = 1;
    mixer_ch_play(channel, &wave);
    mixer_ch_set_vol(channel, wet, wet);
    return 1;
}

/* The ring filled as far as the mixer goes in its next round of refills (mixer_try_play: every free buffer but one),
 * and the few samples its interpolation looks past that. The RSP may still be mixing the two buffers before: with
 * those the ring's 256 ms hold all of it. */
void room_reverb_feed(void) {
    if (!running) return;
    const int buffers = audio_get_num_buffers();
    int refill = buffers - audio_get_queued_buffers();
    if (refill < 1) refill = 1;
    if (refill > buffers - 1) refill = buffers - 1;
    const int need = refill * audio_get_buffer_length() * RATE / audio_get_frequency() + 16;
    played += ((uint32_t)mixer_ch_get_pos(channel) - played) & (RING - 1);
    while ((int)(gen - played) < need) generate();
}

/* `played` may be behind the mixer, never ahead of it; the two buffers behind it (feed) are kept. */
void room_reverb_idle(void) {
    if (!running) return;
    const int behind = 2 * audio_get_buffer_length() * RATE / audio_get_frequency() + 16;
    if ((int)(gen - played) + BLOCK + behind <= RING) generate();
}

void room_reverb_level(float level) {
    wet = level;
    if (running) mixer_ch_set_vol(channel, wet, wet);
}
