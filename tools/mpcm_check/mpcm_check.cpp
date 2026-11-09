// Compares src/audio/mpcm.c (MultiPCM at control rate, played by a mixer)
// with MAME's sample-accurate MultiPCM (upstream's src/runtime/multipcm.cpp)
// on synthetic sample ROMs and register scenarios. No game data.
//
//   make -C tools/mpcm_check && tools/mpcm_check/mpcm_check [--wav DIR]
//
// The engine's backend here renders the way libdragon's mixer does on the
// RSP: per-voice playback at a frequency ramped linearly per block, a mono
// gain ramped exponentially, left/right levels ramped linearly. Two resampling
// modes: MAME's own (linear, one sample behind), which isolates the control-
// rate approximation, and 4-tap Catmull-Rom, the RSP mixer's.
// Prints the signal-to-error ratio per scenario; fails below a threshold.
#include "runtime/multipcm.h"
extern "C" {
#include "mpcm.h"
}
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kClock = 10000000;
constexpr uint32_t kRomBytes = 4u << 20;

// ---- Synthetic sample ROMs ------------------------------------------------
struct SampleSpec {
    bool twelve_bit;
    uint32_t start, loop, end;          // address, samples
    uint8_t ar_d1r, dl_d2r, krs_rr, lfo_vib, lfo_amp;
    int kind;                           // 0 sine, 1 saw, 2 noise, 3 decaying sine
    double cycles;                      // over the loop
};

void put_sample(std::vector<uint8_t> &rom, uint32_t address, bool twelve, uint32_t i, int16_t value) {
    if (!twelve) { rom[address + i] = uint8_t(value >> 8); return; }
    const uint32_t a = address + (i >> 1) * 3;
    const uint16_t v = uint16_t(value) & 0xfff0;
    if (!(i & 1)) { rom[a] = uint8_t(v >> 8); rom[a + 1] = uint8_t((rom[a + 1] & 0xf0) | ((v >> 4) & 0xf)); }
    else { rom[a + 2] = uint8_t(v >> 8); rom[a + 1] = uint8_t((rom[a + 1] & 0x0f) | (v & 0xf0)); }
}

std::vector<uint8_t> make_rom(const std::vector<SampleSpec> &specs, uint32_t seed) {
    std::vector<uint8_t> rom(kRomBytes, 0);
    uint32_t rng = seed;
    for (size_t n = 0; n < specs.size(); ++n) {
        const SampleSpec &s = specs[n];
        const uint32_t h = uint32_t(n) * 12;
        const uint32_t start = s.start | (s.twelve_bit ? 0x400000u : 0);
        rom[h + 0] = uint8_t(start >> 16); rom[h + 1] = uint8_t(start >> 8); rom[h + 2] = uint8_t(start);
        rom[h + 3] = uint8_t(s.loop >> 8); rom[h + 4] = uint8_t(s.loop);
        const uint32_t end_word = 0x10000u - s.end;
        rom[h + 5] = uint8_t(end_word >> 8); rom[h + 6] = uint8_t(end_word);
        rom[h + 7] = s.lfo_vib; rom[h + 8] = s.ar_d1r; rom[h + 9] = s.dl_d2r; rom[h + 10] = s.krs_rr; rom[h + 11] = s.lfo_amp;
        for (uint32_t i = 0; i < s.end; ++i) {
            const double t = double(i >= s.loop ? i - s.loop : i) / double(s.end - s.loop);
            double v = 0;
            switch (s.kind) {
            case 0: v = std::sin(2 * M_PI * s.cycles * t); break;
            case 1: v = 2 * std::fmod(s.cycles * t, 1.0) - 1; break;
            case 2: rng = rng * 1664525u + 1013904223u; v = double(int32_t(rng) >> 16) / 32768.0; break;
            case 3: v = std::sin(2 * M_PI * s.cycles * double(i) / s.end) * std::exp(-3.0 * i / s.end); break;
            }
            put_sample(rom, s.start, s.twelve_bit, i, int16_t(std::lround(v * 28000)));
        }
    }
    return rom;
}

// ---- Scenarios --------------------------------------------------------------
struct Write { uint32_t block; uint8_t chip, slot, reg, data; };
struct Scenario { const char *name; uint32_t blocks; std::vector<Write> writes; };

// The driver's slot codes: VALUE_TO_CHANNEL's inverse.
uint8_t slot_code(unsigned slot) { return uint8_t((slot / 7) * 8 + slot % 7); }

void key_on(std::vector<Write> &w, uint32_t at, uint8_t chip, uint8_t slot, uint16_t sample, uint8_t octave,
            uint16_t fns, uint8_t tl, uint8_t pan) {
    w.push_back({at, chip, slot, 0, uint8_t(pan << 4)});
    w.push_back({at, chip, slot, 1, uint8_t(sample)});
    w.push_back({at, chip, slot, 2, uint8_t(((fns & 0x3f) << 2) | ((sample >> 8) & 1))});
    w.push_back({at, chip, slot, 3, uint8_t((octave << 4) | ((fns >> 6) & 0xf))});
    w.push_back({at, chip, slot, 5, uint8_t((tl << 1) | 1)});
    w.push_back({at, chip, slot, 4, 0x80});
}
void key_off(std::vector<Write> &w, uint32_t at, uint8_t chip, uint8_t slot) { w.push_back({at, chip, slot, 4, 0x00}); }
void pitch(std::vector<Write> &w, uint32_t at, uint8_t chip, uint8_t slot, uint16_t sample, uint8_t octave, uint16_t fns) {
    w.push_back({at, chip, slot, 2, uint8_t(((fns & 0x3f) << 2) | ((sample >> 8) & 1))});
    w.push_back({at, chip, slot, 3, uint8_t((octave << 4) | ((fns >> 6) & 0xf))});
}

std::vector<Scenario> scenarios() {
    std::vector<Scenario> out;
    { Scenario s{"sine 8-bit, attack-decay-release", 700, {}};
      key_on(s.writes, 2, 0, 0, 0, 0, 0x000, 0, 0); key_off(s.writes, 500, 0, 0); out.push_back(s); }
    { Scenario s{"saw 12-bit, octave up, panned left", 700, {}};
      key_on(s.writes, 2, 0, 3, 1, 1, 0x155, 8, 0x5); key_off(s.writes, 450, 0, 3); out.push_back(s); }
    { Scenario s{"noise one-shot, low TL", 400, {}};
      key_on(s.writes, 1, 1, 10, 2, 0xf, 0x2a0, 40, 0xc); out.push_back(s); }
    { Scenario s{"vibrato and tremolo", 1400, {}};
      key_on(s.writes, 1, 0, 5, 3, 0, 0x100, 0, 0); key_off(s.writes, 1200, 0, 5); out.push_back(s); }
    { Scenario s{"TL interpolation down and up", 1400, {}};
      key_on(s.writes, 1, 0, 7, 4, 0, 0x080, 0, 0);
      s.writes.push_back({300, 0, 7, 5, uint8_t(60 << 1)});      // interpolate to TL 60
      s.writes.push_back({800, 0, 7, 5, uint8_t(4 << 1)});       // and back up
      key_off(s.writes, 1300, 0, 7); out.push_back(s); }
    { Scenario s{"engine-like pitch sweep, every block", 1000, {}};
      key_on(s.writes, 1, 1, 0, 4, 0, 0x000, 6, 0);
      for (uint32_t b = 2; b < 900; ++b) {
          const double cents = 2400.0 * (0.5 - 0.5 * std::cos(b * 0.01));
          const double ratio = std::pow(2.0, cents / 1200.0);
          int oct = int(std::floor(std::log2(ratio)));
          const uint16_t fns = uint16_t(std::lround((ratio / std::pow(2.0, oct) - 1.0) * 1024)) & 0x3ff;
          pitch(s.writes, b, 1, 0, 4, uint8_t(oct & 0xf), fns);
      }
      key_off(s.writes, 900, 1, 0); out.push_back(s); }
    { Scenario s{"retrigger a playing slot, new sample", 900, {}};
      key_on(s.writes, 1, 0, 2, 0, 0, 0x000, 4, 0);
      key_on(s.writes, 300, 0, 2, 1, 0, 0x0aa, 10, 0);
      key_on(s.writes, 500, 0, 2, 4, 0, 0x155, 2, 0);
      key_off(s.writes, 800, 0, 2); out.push_back(s); }
    // 16 voices at least 15 dB down (TL >= 40): MAME clamps each chip's sum to
    // 16 bits before the board mixes the two; the mixer has no per-chip stage
    // (it saturates only its final output), so a scenario that drives a chip
    // past full scale measures that clamp, not the engine.
    { Scenario s{"16 voices, both chips, retriggers", 1200, {}};
      for (unsigned v = 0; v < 16; ++v) {
          const uint8_t chip = uint8_t(v & 1), slot = uint8_t(v * 3 % 28);
          const uint32_t at = 1 + v * 37;
          key_on(s.writes, at, chip, slot, uint16_t(v % 5), uint8_t(v % 3 == 2 ? 0xf : v % 3), uint16_t(v * 61 & 0x3ff),
                 uint8_t(40 + v * 5 % 50), uint8_t(v & 0xf));
          key_on(s.writes, at + 300, chip, slot, uint16_t((v + 1) % 5), 0, uint16_t(v * 23 & 0x3ff), uint8_t(40 + v * 3 % 40), 0);
          key_off(s.writes, at + 700, chip, slot);
      }
      out.push_back(s); }
    // Writes are applied in time order by a forward cursor (here and on the
    // N64): sort each scenario's by block, keeping the order within a block.
    for (Scenario &sc : out)
        std::stable_sort(sc.writes.begin(), sc.writes.end(), [](const Write &a, const Write &b) { return a.block < b.block; });
    return out;
}

// ---- The engine's host backend --------------------------------------------
struct Voice {
    bool active = false;
    mpcm_sample_t sample{};
    unsigned chip = 0, bank = 0;
    double pos = 0;          // in samples
    int32_t prev = 0;        // MAME's lagging sample: the last one visited
    int64_t visited = -1;    // its index
    double freq = 0, freq_to = 0;
    float gain = 0, gain_to = 0, left = 0, left_to = 0, right = 0, right_to = 0;
    unsigned ramp = 0, ramp_done = 0;
};

struct HostMixer {
    const std::vector<uint8_t> *rom[MPCM_CHIPS];
    Voice voices[MPCM_VOICES];
    double rate;
    bool catmull_rom;

    int16_t fetch(const Voice &v, uint32_t i) const {
        const std::vector<uint8_t> &r = *rom[v.chip];
        auto byte = [&](uint32_t a) -> uint8_t {
            a &= 0x3fffff;
            if (a < 0x100000) return a < r.size() ? r[a] : 0;
            if (a < 0x200000) { a = v.bank * 0x100000 + (a - 0x100000); return a < r.size() ? r[a] : 0; }
            return 0;
        };
        if (v.sample.format & 4) {
            const uint32_t a = v.sample.start + (i >> 1) * 3;
            if (!(i & 1)) return int16_t(byte(a) << 8 | ((byte(a + 1) & 0xf) << 4));
            return int16_t(byte(a + 2) << 8 | (byte(a + 1) & 0xf0));
        }
        return int16_t(byte(v.sample.start + i) << 8);
    }
    uint32_t wrap(const Voice &v, int64_t i) const {
        const int64_t end = v.sample.end, loop = v.sample.loop, len = end - loop;
        if (i < 0) return 0;
        if (i >= end) i = loop + (len > 0 ? (i - end) % len : 0);
        return uint32_t(i);
    }
    double value(Voice &v) const {
        const int64_t i = int64_t(v.pos);
        const double f = v.pos - double(i);
        if (!catmull_rom) {
            // MAME exactly: csample at the current index, prev the last sample
            // visited (not i-1 when the step exceeds one), 12-bit fraction.
            const int32_t c = fetch(v, wrap(v, i));
            const int32_t fpart = int32_t(f * 4096.0);
            return double((c * fpart + v.prev * (4096 - fpart)) >> 12);
        }
        // Catmull-Rom, evaluated one sample back: MAME's output lags its
        // position by one sample, a constant 22 us that would otherwise
        // dominate a sample-by-sample comparison.
        const int64_t j = i - 1;
        const double p0 = j > 0 ? fetch(v, wrap(v, j - 1)) : 0, p1 = j >= 0 ? fetch(v, wrap(v, j)) : 0,
                     p2 = fetch(v, wrap(v, j + 1)), p3 = fetch(v, wrap(v, j + 2));
        return p1 + 0.5 * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0)));
    }
    void render(float *l, float *r, int n) {
        for (int k = 0; k < n; ++k) {
            double sl = 0, sr = 0;
            for (Voice &v : voices) {
                if (!v.active) continue;
                const double u = v.ramp ? double(v.ramp_done) / v.ramp : 1.0;
                const double fr = v.freq + (v.freq_to - v.freq) * u;
                double g;
                if (v.gain > 0 && v.gain_to > 0) g = v.gain * std::pow(double(v.gain_to) / v.gain, u);
                else g = v.gain + (v.gain_to - v.gain) * u;
                const double lv = v.left + (v.left_to - v.left) * u, rv = v.right + (v.right_to - v.right) * u;
                const double s = value(v) / 32768.0 * g;
                sl += s * lv; sr += s * rv;
                const int64_t before = int64_t(v.pos);
                v.pos += fr / rate;
                if (int64_t(v.pos) != before) v.prev = fetch(v, wrap(v, before));
                if (v.pos >= v.sample.end) v.pos -= double(v.sample.end - v.sample.loop);
                if (v.ramp_done < v.ramp) ++v.ramp_done;
            }
            l[k] = float(sl); r[k] = float(sr);
        }
    }
    static void start(void *ctx, unsigned i, const mpcm_sample_t *s, unsigned chip, unsigned bank, double freq,
                      float gain, float left, float right) {
        Voice &v = static_cast<HostMixer *>(ctx)->voices[i];
        v = Voice{};
        v.active = true; v.sample = *s; v.chip = chip; v.bank = bank;
        v.freq = v.freq_to = freq; v.gain = v.gain_to = gain; v.left = v.left_to = left; v.right = v.right_to = right;
    }
    static void update(void *ctx, unsigned i, double freq, float gain, float left, float right, unsigned n) {
        Voice &v = static_cast<HostMixer *>(ctx)->voices[i];
        const double u = v.ramp ? double(v.ramp_done) / v.ramp : 1.0;
        // Start from where the running ramp got to (libdragon: "starting from the value that one had reached").
        v.freq = v.freq + (v.freq_to - v.freq) * u;
        v.gain = (v.gain > 0 && v.gain_to > 0) ? float(v.gain * std::pow(double(v.gain_to) / v.gain, u))
                                               : float(v.gain + (v.gain_to - v.gain) * u);
        v.left = float(v.left + (v.left_to - v.left) * u); v.right = float(v.right + (v.right_to - v.right) * u);
        v.freq_to = freq; v.gain_to = gain; v.left_to = left; v.right_to = right;
        v.ramp = n; v.ramp_done = 0;
    }
    static void stop(void *ctx, unsigned i) { static_cast<HostMixer *>(ctx)->voices[i].active = false; }
};

void write_wav(const std::string &path, const std::vector<float> &stereo, double rate) {
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t frames = uint32_t(stereo.size() / 2), bytes = frames * 4, sr = uint32_t(std::lround(rate));
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(sr); u32(sr * 4); u16(4); u16(16); std::fwrite("data", 1, 4, f); u32(bytes);
    for (float x : stereo) { int v = int(std::lround(std::fmax(-1.0, std::fmin(1.0, x)) * 32767)); u16(uint16_t(int16_t(v))); }
    std::fclose(f);
}

} // namespace

int main(int argc, char **argv) {
    std::string wav_dir, export_dir;
    unsigned block_steady = MPCM_BLOCK, block_attack = MPCM_BLOCK_ATTACK;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--blocks") && i + 2 < argc) {
            block_steady = unsigned(std::atoi(argv[++i])); block_attack = unsigned(std::atoi(argv[++i]));
            continue;
        }
        if (!std::strcmp(argv[i], "--wav") && i + 1 < argc) wav_dir = argv[++i];
        else if (!std::strcmp(argv[i], "--export") && i + 1 < argc) export_dir = argv[++i];
    }
    // --export: the inputs and expected loudness for the N64 test ROM
    // (audiotest/): the two sample ROMs (their used part), every scenario's
    // register writes, and RMS per 20 ms window of MAME's output and of this
    // engine's Catmull-Rom render (what the RSP mixer should produce).
    std::FILE *header = nullptr;
    std::vector<std::vector<double>> windows_mame, windows_engine;

    const std::vector<SampleSpec> specs = {
        {false, 0x2000, 0, 256, 0xd4, 0x23, 0x47, 0x00, 0x0, 0, 4},     // sine, 8-bit
        {true, 0x3000, 128, 1152, 0xf2, 0x52, 0x26, 0x00, 0x0, 1, 6},   // saw, 12-bit
        {false, 0x8000, 7900, 8000, 0xf8, 0xa4, 0x1b, 0x00, 0x0, 2, 1}, // noise, near one-shot
        {false, 0x10000, 0, 512, 0xe3, 0x31, 0x35, 0x2d, 0x5, 0, 8},    // sine with vibrato + tremolo
        {true, 0x20000, 2048, 4096, 0xf1, 0x21, 0x14, 0x00, 0x0, 3, 40}, // decaying sine, 12-bit
    };
    const std::vector<uint8_t> rom0 = make_rom(specs, 1), rom1 = make_rom(specs, 2);

    // The engine is judged with MAME's interpolation (the control-rate error
    // alone). The Catmull-Rom run reports how far the RSP mixer's resampler
    // sounds from MAME's: information, not a pass/fail limit (MAME's lagging
    // linear interpolation aliases at steps above one sample; the RSP's does
    // not, so broadband or up-pitched samples differ there by design).
    struct Mode { const char *name; bool catmull; double min_snr; };
    const Mode modes[] = {{"MAME interpolation (engine accuracy)", false, 30.0},
                          {"Catmull-Rom, as the RSP mixer (information)", true, -1e9}};
    int failures = 0;
    for (const Mode &mode : modes) {
        std::printf("== %s\n", mode.name);
        const std::vector<Scenario> list = scenarios();
        for (size_t index = 0; index < list.size(); ++index) {
            const Scenario &sc = list[index];
            snd::MultiPcm ref0(kClock, rom0.data(), kRomBytes), ref1(kClock, rom1.data(), kRomBytes);
            HostMixer mixer{};
            mixer.rom[0] = &rom0; mixer.rom[1] = &rom1; mixer.rate = double(kClock) / 224; mixer.catmull_rom = mode.catmull;
            mpcm_t *engine = static_cast<mpcm_t *>(std::calloc(1, sizeof(mpcm_t)));
            const uint8_t *roms[MPCM_CHIPS] = {rom0.data(), rom1.data()};
            const uint32_t sizes[MPCM_CHIPS] = {kRomBytes, kRomBytes};
            const mpcm_backend_t backend = {&mixer, HostMixer::start, HostMixer::update, HostMixer::stop};
            mpcm_init(engine, kClock, roms, sizes, &backend);

            mpcm_set_blocks(engine, block_steady, block_attack);
            std::vector<float> ref_out, eng_out;
            // MAME takes each write at its exact time; the engine at the start
            // of its next control block, as on the console (mixer events).
            const uint64_t total = uint64_t(sc.blocks) * 64;
            size_t wm = 0, we = 0;
            std::vector<float> l0(MPCM_BLOCK_MAX), r0(MPCM_BLOCK_MAX), l1(MPCM_BLOCK_MAX), r1(MPCM_BLOCK_MAX),
                el(MPCM_BLOCK_MAX), er(MPCM_BLOCK_MAX);
            auto write_to = [&](const Write &x, bool engine_side) {
                auto wr = [&](unsigned off, uint8_t d) {
                    if (!engine_side) (x.chip ? ref1 : ref0).write(off, d);
                    else mpcm_write(engine, x.chip, off, d);
                };
                wr(1, slot_code(x.slot)); wr(2, x.reg); wr(0, x.data);
            };
            for (uint64_t t = 0; t < total;) {
                for (; we < sc.writes.size() && uint64_t(sc.writes[we].block) * 64 <= t; ++we) write_to(sc.writes[we], true);
                unsigned n = mpcm_block_hint(engine);
                if (t + n > total) n = unsigned(total - t);
                mpcm_advance(engine, n);
                mixer.render(el.data(), er.data(), int(n));
                for (unsigned done = 0; done < n;) {
                    for (; wm < sc.writes.size() && uint64_t(sc.writes[wm].block) * 64 <= t + done; ++wm) write_to(sc.writes[wm], false);
                    unsigned k = n - done;
                    if (wm < sc.writes.size()) {
                        const uint64_t next = uint64_t(sc.writes[wm].block) * 64;
                        if (next < t + n) k = unsigned(next - (t + done));
                    }
                    ref0.generate(l0.data(), r0.data(), int(k)); ref1.generate(l1.data(), r1.data(), int(k));
                    for (unsigned i = 0; i < k; ++i) {
                        // The sound board mixes each MultiPCM at 0.5 (engine: chip_gain).
                        ref_out.push_back(0.5f * (l0[i] + l1[i])); ref_out.push_back(0.5f * (r0[i] + r1[i]));
                    }
                    done += k;
                }
                for (unsigned i = 0; i < n; ++i) { eng_out.push_back(el[i]); eng_out.push_back(er[i]); }
                t += n;
            }
            if (mode.catmull) {
                const size_t win = size_t(std::lround(0.020 * double(kClock) / 224));
                std::vector<double> wm, we;
                for (size_t at = 0; at + win <= ref_out.size() / 2; at += win) {
                    double sm = 0, se = 0;
                    for (size_t k = at; k < at + win; ++k) {
                        sm += 0.5 * (double(ref_out[2 * k]) * ref_out[2 * k] + double(ref_out[2 * k + 1]) * ref_out[2 * k + 1]);
                        se += 0.5 * (double(eng_out[2 * k]) * eng_out[2 * k] + double(eng_out[2 * k + 1]) * eng_out[2 * k + 1]);
                    }
                    wm.push_back(std::sqrt(sm / win)); we.push_back(std::sqrt(se / win));
                }
                windows_mame.push_back(wm); windows_engine.push_back(we);
            }
            // Loudness per 20 ms window (the console test's measure): level
            // errors show, a write landing a block late hardly does. Windows
            // below -50 dBFS are skipped; key-on windows reported apart.
            double worst_window = 0, worst_onset = 0;
            {
                const size_t win = size_t(std::lround(0.020 * double(kClock) / 224));
                for (size_t at = 0, i = 0; at + win <= ref_out.size() / 2; at += win, ++i) {
                    double sm = 0, se = 0;
                    for (size_t k = at; k < at + win; ++k) {
                        sm += 0.5 * (double(ref_out[2 * k]) * ref_out[2 * k] + double(ref_out[2 * k + 1]) * ref_out[2 * k + 1]);
                        se += 0.5 * (double(eng_out[2 * k]) * eng_out[2 * k] + double(eng_out[2 * k + 1]) * eng_out[2 * k + 1]);
                    }
                    const double rm = std::sqrt(sm / win), re = std::sqrt(se / win);
                    if (20 * std::log10(rm + 1e-12) < -50 || 20 * std::log10(re + 1e-12) < -50) continue;
                    bool onset = false;
                    for (const Write &x : sc.writes)
                        if (x.reg == 4 && (x.data & 0x80)) {
                            const size_t wi = size_t(x.block) * 64 / win;
                            if (wi == i || wi + 1 == i) onset = true;
                        }
                    const double d = std::fabs(20 * std::log10(re / rm));
                    double &worst = onset ? worst_onset : worst_window;
                    if (d > worst) worst = d;
                }
            }
            double signal = 0, error = 0, peak = 0;
            for (size_t i = 0; i < ref_out.size(); ++i) {
                const double d = double(eng_out[i]) - ref_out[i];
                signal += double(ref_out[i]) * ref_out[i]; error += d * d; peak = std::fmax(peak, std::fabs(d));
            }
            const double snr = error > 0 ? 10 * std::log10(signal / error) : 999;
            // Judged on loudness: within 2 dB per window, 3 dB around key-ons.
            // (Writes land at the engine's next block, as on the console; with
            // retriggers on a 64-sample grid that alone reaches about 1.7 dB.)
            const bool ok = signal > 0 && (mode.min_snr < -1e8 || (worst_window <= 2.0 && worst_onset <= 3.0));
            failures += !ok;
            std::printf("  %-40s window %5.2f dB, key-on %5.2f dB, SNR %6.1f dB  %s\n", sc.name, worst_window, worst_onset, snr,
                        ok ? "ok" : "OVER LIMIT");
            if (!wav_dir.empty() && !mode.catmull) {
                std::string base = wav_dir + "/" + std::to_string(index);
                write_wav(base + "-mame.wav", ref_out, mixer.rate);
                write_wav(base + "-engine.wav", eng_out, mixer.rate);
            }
            std::free(engine);
        }
    }
    if (!export_dir.empty()) {
        constexpr size_t kUsed = 0x40000;  // the synthetic data ends below this
        for (int c = 0; c < 2; ++c) {
            const std::string path = export_dir + "/pcm" + std::to_string(c) + ".bin";
            std::FILE *f = std::fopen(path.c_str(), "wb");
            if (!f) { std::perror(path.c_str()); return 2; }
            std::fwrite((c ? rom1 : rom0).data(), 1, kUsed, f);
            std::fclose(f);
        }
        const std::string path = export_dir + "/audiotest_data.h";
        header = std::fopen(path.c_str(), "w");
        if (!header) { std::perror(path.c_str()); return 2; }
        std::fprintf(header, "/* Generated by tools/mpcm_check --export: do not edit. */\n#include <stdint.h>\n");
        std::fprintf(header, "typedef struct { uint32_t block; uint8_t chip, slot, reg, data; } at_write_t;\n");
        std::fprintf(header, "typedef struct { const char *name; uint32_t blocks; const at_write_t *writes; uint32_t write_count;\n"
                             "  const float *rms_mame, *rms_engine; uint32_t windows; } at_scenario_t;\n");
        const std::vector<Scenario> list = scenarios();
        for (size_t i = 0; i < list.size(); ++i) {
            std::fprintf(header, "static const at_write_t at_writes_%zu[] = {\n", i);
            for (const Write &x : list[i].writes)
                std::fprintf(header, "  {%u,%u,%u,%u,0x%02x},\n", x.block, x.chip, x.slot, x.reg, x.data);
            std::fprintf(header, "};\nstatic const float at_rms_mame_%zu[] = {", i);
            for (double r : windows_mame[i]) std::fprintf(header, "(float)%.9g,", r);
            std::fprintf(header, "};\nstatic const float at_rms_engine_%zu[] = {", i);
            for (double r : windows_engine[i]) std::fprintf(header, "(float)%.9g,", r);
            std::fprintf(header, "};\n");
        }
        std::fprintf(header, "static const at_scenario_t at_scenarios[] = {\n");
        for (size_t i = 0; i < list.size(); ++i)
            std::fprintf(header, "  {\"%s\", %u, at_writes_%zu, %zu, at_rms_mame_%zu, at_rms_engine_%zu, %zu},\n",
                         list[i].name, list[i].blocks, i, list[i].writes.size(), i, i, windows_mame[i].size());
        std::fprintf(header, "};\n#define AT_CLOCK %uu\n", kClock);
        std::fclose(header);
        std::printf("exported to %s\n", export_dir.c_str());
    }
    std::printf(failures ? "FAIL: %d scenario(s) below threshold\n" : "PASS\n", failures);
    return failures ? 1 : 0;
}
