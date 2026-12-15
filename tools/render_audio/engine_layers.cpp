// engine_layers: the arcade's engine sound for the N64 (game/sound.c), from your own ROM set.
//
//   engine_layers ROM_CACHE OUT.eng
//
// ROM_CACHE: upstream's build/rom_cache/daytona93 (sound_program.bin, pcm1.bin, pcm2.bin).
// The sound board plays the engine as ten looping layers (upstream tools/prepare_sfx.cpp, update_engines): six
// keyed by the rpm controller (be17), the nearest opponent on each side (pitch by rpm, level by be34 / be35), the
// tyre slip (be19) and the skid (be37). Each layer's sample is the note upstream's sequencer
// (src/runtime/native_sound_sequencer.cpp) keys on for it from the boot state; its pitch and level for every
// controller value come from tables in the sound program, turned here into Hz and left/right gains with MAME's
// MultiPCM curves (src/runtime/multipcm.h: 0.375 dB a level step; pan in 3 dB steps), at the effects' level: the
// game's recordings are the board's output +6 dB (tools/soundtest_assets.py GAIN), and the board's output is these
// layers at half (checked with render_audio --engine RPM: +5.2 to +6.0 dB at every rpm), so multipcm.h's quarter
// is left out.
//
// OUT.eng, big-endian: "ENG1", layer count (10); per layer rows (u16), pad (u16), sample frames, loop start, data
// offset (u32 each), then rows x { Hz (float), left gain, right gain (u8, 255 = 1) , pad (u16) }; then the
// samples (8-bit signed). ROM-derived: keep it out of git.
#include "runtime/native_sound_sequencer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace {
using Sequencer = snd::NativeSoundSequencer;
constexpr uint32_t kRate = 44100;

std::vector<uint8_t> read_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::fprintf(stderr, "engine_layers: cannot read %s\n", path.c_str()); std::exit(2); }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

// upstream prepare_sfx.cpp kLayers: the reserved voice (slot), the row's controller, the pitch and level tables
// in the sound program, the pan nibble, the rows.
struct Layer { unsigned slot; uint8_t control; uint16_t pitch_table, level_table; uint8_t pan; unsigned rows; };
constexpr Layer kLayers[10] = {
    {25, 0x17, 0x18d4, 0x1854, 0, 128}, {24, 0x17, 0x18d4, 0x1a86, 0, 128}, {23, 0x17, 0x1d38, 0x1cb8, 0, 128},
    {27, 0x17, 0x1f6c, 0x1eec, 0, 128}, {26, 0x17, 0x2120, 0x1eec, 0, 128}, {22, 0x17, 0x2344, 0x22c4, 0, 128},
    {20, 0x17, 0x18d4, 0, 7, 128},       // level: controller be34 (0: 255)
    {19, 0x17, 0x18d4, 0, 9, 128},       // level: controller be35
    {21, 0x19, 0x2528, 0x2518, 0, 16},   // pan: table 0x254a (high nibble)
    {18, 0x37, 0x27ce, 0x27be, 0, 16},
};

std::vector<Sequencer::VoiceEvent> events;
void sink(void *, const Sequencer::VoiceEvent &e) { if (e.voice_id >= 46) events.push_back(e); }

// A MultiPCM pitch word's rate, up to the chip's base rate (which the ratio to the sequencer's own rate cancels).
double relative_rate(uint16_t code) {
    const uint8_t r2 = uint8_t(code), r3 = uint8_t(code >> 8);
    int octave = ((r3 >> 4) - 1) & 15;
    if (octave & 8) octave -= 16;
    return std::ldexp(1024.0 + (r3 & 15) * 64 + (r2 >> 2), octave);
}
// multipcm.h: total level and pan.
void gains(uint8_t level, uint8_t pan, double &left, double &right) {
    const double total = std::pow(10.0, level * -0.375 / 20.0);
    left = right = 1.0;
    if (pan == 8) left = right = 0.0;
    else if (pan & 8) { const int inv = 16 - pan; right = (inv & 7) == 7 ? 0.0 : std::pow(10.0, inv * -3.0 / 20.0); }
    else if (pan) left = (pan & 7) == 7 ? 0.0 : std::pow(10.0, pan * -3.0 / 20.0);
    left *= total; right *= total;
}
// A looping sample at 1/factor of its rate: low-passed (windowed sinc, wrapping over the loop) and read at new
// positions. The attack keeps its share and the loop a whole number of samples: step, the source samples a stored
// one stands for, sets the stored rate (rate / step).
struct Resampled { std::vector<uint8_t> data; uint32_t loop; double step; };
Resampled resample(const uint8_t *src, uint32_t frames, uint32_t loop, unsigned factor) {
    if (factor <= 1) return { std::vector<uint8_t>(src, src + frames), loop, 1.0 };
    const uint32_t loop_len = frames - loop;
    const uint32_t new_loop_len = std::max(1u, uint32_t(std::lround(double(loop_len) / factor)));
    const uint32_t new_loop = uint32_t(std::lround(double(loop) / factor));
    const double step = double(loop_len) / new_loop_len;
    auto at = [&](long i) {   // the source, its loop repeating after the end
        if (i < 0) i = 0;
        if (i >= long(frames)) i = long(loop) + (i - long(loop)) % long(loop_len);
        return double(int8_t(src[i]));
    };
    const int taps = 8 * int(factor);
    const double cut = 0.5 / factor;
    auto filtered = [&](double pos) {
        const long c = long(std::floor(pos));
        double sum = 0, weight = 0;
        for (long i = c - taps; i <= c + taps; ++i) {
            const double x = double(i) - pos;
            const double sinc = x == 0 ? 2 * cut : std::sin(2 * M_PI * cut * x) / (M_PI * x);
            const double w = 0.5 + 0.5 * std::cos(M_PI * x / (taps + 1));
            sum += at(i) * sinc * w; weight += sinc * w;
        }
        return sum / weight;
    };
    Resampled r{ {}, new_loop, step };
    for (uint32_t k = 0; k < new_loop + new_loop_len; ++k) {
        const double pos = k < new_loop ? double(k) * loop / std::max(1u, new_loop) : loop + double(k - new_loop) * step;
        r.data.push_back(uint8_t(int8_t(std::lround(std::fmax(-128.0, std::fmin(127.0, filtered(pos)))))));
    }
    return r;
}

void put16(std::vector<uint8_t> &o, uint32_t v) { o.push_back(uint8_t(v >> 8)); o.push_back(uint8_t(v)); }
void put32(std::vector<uint8_t> &o, uint32_t v) { put16(o, v >> 16); put16(o, v & 0xffff); }
void set32(std::vector<uint8_t> &o, size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) o[at + i] = uint8_t(v >> (24 - 8 * i)); }
}  // namespace

int main(int argc, char **argv) {
    if (argc != 3) { std::fprintf(stderr, "usage: engine_layers ROM_CACHE OUT.eng\n"); return 2; }
    const std::string cache = argv[1];
    const std::vector<uint8_t> program = read_file(cache + "/sound_program.bin");
    const std::vector<uint8_t> pcm[2] = { read_file(cache + "/pcm1.bin"), read_file(cache + "/pcm2.bin") };
    Sequencer seq(program, kRate);
    seq.set_sink(sink, nullptr);
    // The game's boot bytes (prepare_sfx.cpp boot), then each controller at 1: every layer keys on.
    const uint8_t start[] = {0xf8, 0xf8, 0xff};
    const uint8_t setup[] = {0xbe, 0x14, 0x1f, 0xbe, 0x16, 0x02, 0xbe, 0x1b, 0x06, 0xbe, 0x1c, 0x03, 0xbe, 0x1d, 0x01,
                             0xbe, 0x1e, 0x02, 0xbe, 0x1f, 0x05, 0xbe, 0x36, 0x09, 0xbe, 0x17, 0x00, 0xbe, 0x18, 0x04,
                             0xbe, 0x35, 0x00, 0xbe, 0x34, 0x00, 0xbe, 0x17, 0x00, 0xbe, 0x19, 0x00};
    seq.send(start, sizeof start); seq.advance(kRate / 10);
    seq.send(setup, sizeof setup); seq.advance(kRate / 10);
    events.clear();
    const uint8_t on[] = {0xbe, 0x17, 0x01, 0xbe, 0x19, 0x01, 0xbe, 0x37, 0x01};
    seq.send(on, sizeof on); seq.advance(kRate / 100);

    auto word = [&](uint32_t at) { return uint16_t(program[at] << 8 | program[at + 1]); };
    std::vector<uint8_t> out, samples;
    // A sample shared by layers is stored once at each rate: its offset by ROM address and reduction.
    std::map<std::pair<uint32_t, unsigned>, uint32_t> stored;
    put32(out, 0x454e4731); put32(out, 10);   // "ENG1"
    for (unsigned l = 0; l < 10; ++l) {
        const Layer &layer = kLayers[l];
        const Sequencer::VoiceEvent *e = nullptr;
        for (const auto &ev : events)
            if (ev.kind == Sequencer::EventKind::NoteOn && ev.voice_id == 28 + layer.slot) { e = &ev; break; }
        if (!e) { std::fprintf(stderr, "engine_layers: layer %u (slot %u) did not start\n", l, layer.slot); return 1; }
        // The sample (prepare_sfx.cpp source_for): header 12 bytes at index * 12 of its ROM.
        const std::vector<uint8_t> &rom = pcm[e->rom & 1];
        const uint8_t *h = rom.data() + e->sample_index * 12;
        const uint32_t logical = (uint32_t(h[0]) << 16 | uint32_t(h[1]) << 8 | h[2]) & 0x3fffff;
        const uint32_t frames = 0x10000u - (uint32_t(h[5]) << 8 | h[6]), loop = uint32_t(h[3]) << 8 | h[4];
        const uint32_t physical = logical < 0x100000 ? logical : e->bank * 0x100000u + logical - 0x100000u;
        if (!frames || loop >= frames || physical + frames > rom.size()) {
            std::fprintf(stderr, "engine_layers: layer %u: bad sample %u\n", l, e->sample_index); return 1;
        }
        const double hz_per = e->source_rate_hz / relative_rate(e->rate_code);
        double top = 0;
        for (unsigned row = 1; row < layer.rows; ++row) top = std::fmax(top, hz_per * relative_rate(word(layer.pitch_table + 2 * row)));
        // The N64 mixes at 22,050 Hz (game/sound.c, SOUND_RATE) and reads about rate / 22,050 source samples per
        // output sample: the layers played faster (up to 125 kHz) are stored at a fraction of the rate (what they
        // lose is above 11 kHz, which the output cannot carry), so the race does not slow down (3 fps in ares with
        // them as they are).
        const unsigned reduce = unsigned(std::ceil(top / 22050.0));
        const Resampled r = resample(rom.data() + physical, frames, loop, reduce);
        const size_t at = out.size();
        put16(out, layer.rows); put16(out, 0); put32(out, uint32_t(r.data.size())); put32(out, r.loop); put32(out, 0);
        const auto where = std::make_pair(uint32_t(e->rom & 1) << 31 | physical, reduce);
        if (!stored.count(where)) {
            stored[where] = uint32_t(samples.size());
            samples.insert(samples.end(), r.data.begin(), r.data.end());
        }
        set32(out, at + 12, stored[where]);
        for (unsigned row = 0; row < layer.rows; ++row) {
            const double hz = hz_per * relative_rate(word(layer.pitch_table + 2 * row)) / r.step;
            uint8_t pan = layer.pan;
            const uint8_t level = l == 6 || l == 7 ? uint8_t((row ? row : 255) >> 1) : uint8_t(program[layer.level_table + row] >> 1);
            if (l == 8) pan = uint8_t(program[0x254a + row] >> 4);
            double left, right;
            gains(level, pan, left, right);
            float f = float(hz);
            uint32_t bits;
            std::memcpy(&bits, &f, 4);
            put32(out, bits);
            out.push_back(uint8_t(std::lround(std::fmin(left, 1.0) * 255))); out.push_back(uint8_t(std::lround(std::fmin(right, 1.0) * 255)));
            put16(out, 0);
        }
        std::printf("layer %u: sample %u (rom %u), %u frames, loop %u, up to %.0f Hz; stored at 1/%u\n", l,
                    e->sample_index, e->rom, frames, loop, top, reduce);
    }
    // The data offsets are from the start of the samples, which follow the tables.
    const uint32_t base = uint32_t(out.size());
    for (size_t at = 8, l = 0; l < 10; ++l) {
        const unsigned rows = unsigned(out[at]) << 8 | out[at + 1];
        const uint32_t rel = uint32_t(out[at + 12]) << 24 | uint32_t(out[at + 13]) << 16 | uint32_t(out[at + 14]) << 8 | out[at + 15];
        set32(out, at + 12, base + rel);
        at += 16 + rows * 8;
    }
    out.insert(out.end(), samples.begin(), samples.end());
    std::FILE *f = std::fopen(argv[2], "wb");
    if (!f || std::fwrite(out.data(), 1, out.size(), f) != out.size() || std::fclose(f)) {
        std::fprintf(stderr, "engine_layers: cannot write %s\n", argv[2]); return 2;
    }
    std::printf("engine: %zu bytes\n", out.size());
    return 0;
}
