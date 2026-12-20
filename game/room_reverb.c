/* Night's music in an echoing room: game/room_reverb.h.
 *
 * The mixer decodes VADPCM on the RSP straight into its mix, so the music's samples never reach the CPU. The reverb
 * needs them alone (not the engine and effects), so it decodes the piece a second time here, from the start, in
 * step with the mixer's own playback of it: libdragon's WAV64 VADPCM layout (tools/audioconv64/conv_wav64.cpp in
 * libdragon writes it): a 32-byte header, a 96-byte VADPCM header (the three Huffman contexts), per channel the
 * codebook (8 vectors: 4 predictors of order 2) with 3 loop taps and a pad, the skip points (sample, bit) and their
 * decoder states, then the frames, each 9 bytes Huffman-coded a nibble at a time (the frame's control byte with
 * contexts 0 and 1, its residuals with context 2).
 *
 * The decoded music, averaged down to 16 kHz, goes through a stereo room: a 20 ms pre-delay, then per side four
 * damped feedback combs in parallel (the room's reflections and its tail) and two all-passes in series (diffusion),
 * the right side's delays a little longer than the left's so the two decorrelate. Fixed point throughout. Its two
 * outputs are mono PCM waveforms the mixer reads (wet_read) and plays on two channels, panned left and right. */
#include <libdragon.h>
#include <string.h>
#include "room_reverb.h"

enum { RATE = 16000, RING = 2048, BLOCK = 128 };   /* RING: 128 ms a side; the mixer asks about 40 ms a round */

/* ---- The decoder ----------------------------------------------------------- */
static struct {
    FILE *f;
    int len, loop_start;          /* samples (32 kHz); loop_start < 0: no loop */
    int16_t book[8][8];           /* predictor p's vectors: book[2p], book[2p + 1] */
    uint8_t huff[3][256];         /* per context: (value << 4) | length, by the next 8 bits */
    uint32_t data_at;             /* the frames' offset in the file */
    uint32_t loop_bit;            /* the loop start's bit position in the frames */
    int16_t loop_state[8];
    uint8_t buf[2048];
    int buf_len, buf_pos;
    uint64_t bits;                /* the low `nbits` bits are the stream's next */
    int nbits;
    int sample;                   /* the next sample to decode */
    int16_t state[8];             /* the decoder's last vector */
    int16_t frame[16];
    int frame_pos;                /* 16: the frame used up */
} d;

static int be16(const uint8_t *p) { return (int16_t)(p[0] << 8 | p[1]); }
static int32_t be32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]); }

static int next_byte(void) {
    if (d.buf_pos == d.buf_len) {
        d.buf_len = d.f ? (int)fread(d.buf, 1, sizeof d.buf, d.f) : 0;
        d.buf_pos = 0;
        if (d.buf_len <= 0) { d.buf_len = 0; return 0; }   /* past the end: zeros */
    }
    return d.buf[d.buf_pos++];
}

static void seek_bit(uint32_t bit) {
    if (d.f) fseek(d.f, (long)(d.data_at + bit / 8), SEEK_SET);
    d.buf_len = d.buf_pos = 0;
    d.bits = 0; d.nbits = 0;
    if (bit & 7) { d.bits = (uint64_t)next_byte() & ((1u << (8 - (bit & 7))) - 1); d.nbits = 8 - (bit & 7); }
}

static unsigned nibble(const uint8_t *tbl) {
    while (d.nbits < 8) { d.bits = d.bits << 8 | (uint64_t)next_byte(); d.nbits += 8; }
    const unsigned code = tbl[(d.bits >> (d.nbits - 8)) & 0xff];
    d.nbits -= (int)(code & 15);
    return code >> 4;
}

static int clamp16(int x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }

/* One frame (16 samples) into d.frame: the reference decoder's arithmetic (libdragon's vadpcm codec, decode.c). */
static void decode_frame(void) {
    uint8_t fin[9];
    /* high nibble first: two statements, as C leaves the order of `a() << 4 | b()` open */
    unsigned hi = nibble(d.huff[0]);
    fin[0] = (uint8_t)(hi << 4 | nibble(d.huff[1]));
    for (int j = 1; j < 9; ++j) { hi = nibble(d.huff[2]); fin[j] = (uint8_t)(hi << 4 | nibble(d.huff[2])); }
    const int scaling = fin[0] >> 4, p = fin[0] & 3;
    const int16_t *b0 = d.book[2 * p], *b1 = d.book[2 * p + 1];
    for (int v = 0; v < 2; ++v) {
        int32_t acc[8];
        for (int i = 0; i < 8; ++i) acc[i] = d.state[6] * b0[i] + d.state[7] * b1[i];
        for (int k = 0; k < 8; ++k) {
            const int byte = fin[1 + 4 * v + k / 2];
            int r = k & 1 ? byte & 15 : byte >> 4;
            if (r > 7) r -= 16;
            r *= 1 << scaling;
            acc[k] += r * 2048;
            for (int i = 0; i < 7 - k; ++i) acc[k + 1 + i] += r * b1[i];
        }
        for (int i = 0; i < 8; ++i) d.frame[8 * v + i] = d.state[i] = (int16_t)clamp16(acc[i] >> 11);
    }
    d.frame_pos = 0;
}

static int next_sample(void) {
    if (d.sample >= d.len) {
        if (d.loop_start < 0) return 0;
        d.sample = d.loop_start;
        seek_bit(d.loop_bit);
        memcpy(d.state, d.loop_state, sizeof d.state);
        d.frame_pos = 16;
    }
    if (d.frame_pos == 16) decode_frame();
    ++d.sample;
    return d.frame[d.frame_pos++];
}

static int open_music(const char *path, bool loop) {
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
    for (int v = 0; v < 8; ++v) for (int i = 0; i < 8; ++i) d.book[v][i] = (int16_t)be16(cb + 16 * v + 2 * i);
    /* Huffman tables, as libdragon builds them (wav64_vadpcm_init_huffman): each symbol's code fills every byte
     * that starts with it. */
    for (int c = 0; c < 3; ++c) {
        const uint8_t *lengths = h + 52 + 24 * c, *values = lengths + 8;
        for (int j = 0; j < 16; ++j) {
            const int l = lengths[j / 2] >> (4 * (~j & 1)) & 15;
            if (l == 15 || l == 0 || l > 8) continue;
            const int shift = 8 - l, code = values[j] << shift;
            for (int k = 0; k < (1 << shift); ++k) d.huff[c][(code + k) & 255] = (uint8_t)(j << 4 | l);
        }
    }
    /* The loop's start: a skip point there gives its bit and decoder state. */
    d.loop_start = -1;
    const int end = loop_end > 0 ? loop_end : len;
    if (loop && loop_len > 0 && end == len) {
        for (int i = 0; i < skips; ++i) {
            uint8_t sp[8], st[16];
            fseek(f, 128 + 136 + 8 * i, SEEK_SET);
            if (fread(sp, 1, 8, f) != 8) break;
            if (be32(sp) != len - loop_len) continue;
            fseek(f, 128 + 136 + 8 * skips + 16 * i, SEEK_SET);
            if (fread(st, 1, 16, f) != 16) break;
            d.loop_start = len - loop_len; d.loop_bit = (uint32_t)be32(sp + 4);
            for (int k = 0; k < 8; ++k) d.loop_state[k] = (int16_t)be16(st + 2 * k);
            break;
        }
    }
    d.f = f; d.len = len; d.data_at = start; d.frame_pos = 16;
    seek_bit(0);
    return 1;
}

/* ---- The room ---------------------------------------------------------------- */
enum { PREDELAY = RATE / 50, COMBS = 4, PASSES = 2, SPREAD = 19, PASS_SPREAD = 7 };
static const uint16_t comb_len[COMBS] = { 397, 433, 467, 503 };   /* 25 to 31 ms at 16 kHz */
static const uint16_t pass_len[PASSES] = { 151, 113 };
#define COMB_MAX (503 + SPREAD)
#define PASS_MAX (151 + PASS_SPREAD)
static struct {
    int16_t pre[PREDELAY];
    int pre_at;
    int16_t comb[2][COMBS][COMB_MAX];
    int comb_at[2][COMBS], damp[2][COMBS];
    int16_t pass[2][PASSES][PASS_MAX];
    int pass_at[2][PASSES];
} room;
enum { FEEDBACK = 27200, DAMP = 11000, PASS_GAIN = 16384 };   /* Q15: 0.83, 0.34, 0.5 */

static int16_t ring[2][RING];
static uint32_t gen;            /* the 16 kHz samples made so far */
static int running;
static int channel[2] = { -1, -1 };
static float wet = 0.55f;

static void room_step(int in, int out[2]) {
    const int x = room.pre[room.pre_at];
    room.pre[room.pre_at] = (int16_t)in;
    if (++room.pre_at == PREDELAY) room.pre_at = 0;
    for (int s = 0; s < 2; ++s) {
        int sum = 0;
        for (int c = 0; c < COMBS; ++c) {
            const int n = comb_len[c] + (s ? SPREAD : 0);
            int16_t *line = room.comb[s][c];
            const int y = line[room.comb_at[s][c]];
            sum += y;
            /* the damping: a one-pole low-pass in the loop, so the tail darkens as it decays */
            room.damp[s][c] = (y * (32768 - DAMP) + room.damp[s][c] * DAMP) >> 15;
            line[room.comb_at[s][c]] = (int16_t)clamp16(x + ((room.damp[s][c] * FEEDBACK) >> 15));
            if (++room.comb_at[s][c] == n) room.comb_at[s][c] = 0;
        }
        int y = sum >> 2;
        for (int p = 0; p < PASSES; ++p) {
            const int n = pass_len[p] + (s ? PASS_SPREAD : 0);
            int16_t *line = room.pass[s][p];
            const int b = line[room.pass_at[s][p]];
            line[room.pass_at[s][p]] = (int16_t)clamp16(y + ((b * PASS_GAIN) >> 15));
            y = b - ((y * PASS_GAIN) >> 15);
            if (++room.pass_at[s][p] == n) room.pass_at[s][p] = 0;
        }
        out[s] = clamp16(y);
    }
}

static void generate(void) {
    for (int i = 0; i < BLOCK; ++i) {
        const int a = next_sample(), b = next_sample();
        int out[2];
        room_step((a + b) >> 2, out);   /* the pair averaged, and 6 dB of headroom for the combs' sum */
        ring[0][gen & (RING - 1)] = (int16_t)out[0];
        ring[1][gen & (RING - 1)] = (int16_t)out[1];
        ++gen;
    }
}

/* The mixer asks each side for its samples wpos.. (the two sides ask for the same positions each round): made on
 * demand, kept a ring's worth. */
static void wet_read(void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking) {
    (void)seeking;
    const int side = (int)(uintptr_t)ctx;
    while (running && gen < (uint32_t)(wpos + wlen)) generate();
    int16_t *dst = samplebuffer_append(sbuf, wlen);
    for (int i = 0; i < wlen; ++i) {
        const uint32_t at = (uint32_t)(wpos + i);
        dst[i] = running && at < gen && at + RING > gen ? ring[side][at & (RING - 1)] : 0;
    }
}

static waveform_t wave[2] = {
    { .name = "reverb L", .bits = 16, .channels = 1, .frequency = RATE, .len = WAVEFORM_MAX_LEN, .read = wet_read,
      .ctx = (void *)0 },
    { .name = "reverb R", .bits = 16, .channels = 1, .frequency = RATE, .len = WAVEFORM_MAX_LEN, .read = wet_read,
      .ctx = (void *)1 },
};

void room_reverb_init(int left_ch, int right_ch) {
    channel[0] = left_ch; channel[1] = right_ch;
    for (int s = 0; s < 2; ++s) mixer_ch_set_limits(channel[s], 16, RATE, 0);
}

void room_reverb_stop(void) {
    if (!running) return;
    for (int s = 0; s < 2; ++s) if (channel[s] >= 0) mixer_ch_stop(channel[s]);
    running = 0;
    if (d.f) { fclose(d.f); d.f = NULL; }
}

int room_reverb_start(const char *path, bool loop) {
    room_reverb_stop();
    if (channel[0] < 0 || !open_music(path, loop)) return 0;
    memset(&room, 0, sizeof room);
    memset(ring, 0, sizeof ring);
    gen = 0;
    running = 1;
    for (int s = 0; s < 2; ++s) {
        mixer_ch_play(channel[s], &wave[s]);
        mixer_ch_set_vol(channel[s], s ? 0.0f : wet, s ? wet : 0.0f);
    }
    return 1;
}

void room_reverb_level(float level) {
    wet = level;
    if (!running) return;
    for (int s = 0; s < 2; ++s) mixer_ch_set_vol(channel[s], s ? 0.0f : wet, s ? wet : 0.0f);
}
