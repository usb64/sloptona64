// render_audio: Daytona USA's music, rendered offline from your own ROM set
// through upstream's SoundBoard: the sound board's 68000 program recompiled
// from the ROM (tools/m2sndrecomp upstream) driving MAME's MultiPCM emulation,
// at the board's clock (10 MHz / 224 = 44,642.86 Hz). The result is the
// arcade's own output.
//
//   render_audio ROM_CACHE OUT_DIR [--only CMD] [--seconds MAX]
//   render_audio ROM_CACHE OUT_DIR --engine RPM
//     the engine layers at rpm controller RPM (slip neutral) for 2 s: OUT_DIR/engine.wav, a check of the
//     game's own engine (tools/render_audio/engine_layers.cpp, game/sound.c).
//   render_audio ROM_CACHE OUT_DIR --effects [--only CMD,CMD...]
//     every effect command once, from the boot state: the sequences
//     ae 20..22 xx (effects and announcer phrases) and the 128 notes of the
//     percussion kit, 9e xx 7f. OUT_DIR/eCCCCCC.wav each, and effects.tsv:
//     command, frames, held (still sounding at the cap), peak. Silent
//     commands are listed nowhere.
//     ROM_CACHE: upstream's build/rom_cache/daytona93 (sound_program.bin,
//                pcm1.bin, pcm2.bin from m2import)
//     OUT_DIR:   tNN.wav per music recording, and music.tsv:
//                command, track, frames, loop start, title
//
// Each piece starts from the state the game's boot bytes leave the board in,
// then its command (ae 10 xx, include/audio/music_map.h upstream). A piece that
// ends is cut after its last sound. A looping piece (the four race pieces) is
// rendered long enough to find its loop in the audio itself; the file holds
// the intro and two passes of the loop, and the loop point is the start of
// the second pass, which already carries the first pass's release tails, so
// the repeat is seamless. Every output is ROM-derived: keep it out of git.
#include "runtime/sound_board.h"
extern "C" {
#include "audio/music_map.h"
}
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> read_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::fprintf(stderr, "render_audio: cannot read %s\n", path.c_str()); std::exit(2); }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

constexpr double kSilence = 1.0 / 32768;  // below one 16-bit step

struct Board {
    snd::SoundBoard board;
    Board(const std::vector<uint8_t> &p, const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) : board(p, a, b) {}
    // Interleaved stereo at the MultiPCM rate. The FM chip is not used by
    // Daytona's music; its output is checked and reported, never mixed.
    std::vector<float> run(double seconds, double *fm_peak) {
        board.advance(seconds);
        for (float v : board.take_fm()) *fm_peak = std::max(*fm_peak, double(std::fabs(v)));
        return board.take_pcm();
    }
};

// The game's boot bytes (upstream prepare_sfx.cpp: the frame-179 burst).
void boot(Board &b, double *fm_peak) {
    const uint8_t start[] = {0xf8, 0xf8, 0xff};
    const uint8_t setup[] = {0xbe, 0x14, 0x1f, 0xbe, 0x16, 0x02, 0xbe, 0x1b, 0x06, 0xbe, 0x1c, 0x03, 0xbe, 0x1d, 0x01,
                             0xbe, 0x1e, 0x02, 0xbe, 0x1f, 0x05, 0xbe, 0x36, 0x09, 0xbe, 0x17, 0x00, 0xbe, 0x18, 0x04,
                             0xbe, 0x35, 0x00, 0xbe, 0x34, 0x00, 0xbe, 0x17, 0x00, 0xbe, 0x19, 0x00};
    b.board.send(start, sizeof start); b.run(0.5, fm_peak);
    b.board.send(setup, sizeof setup); b.run(0.5, fm_peak);
}

// Music and effects are written 12 dB down: rendered without the chip's 16-bit clamp (multipcm_unclamped.cpp),
// the music peaks up to +1.8 dB and the announcer's calls up to +7.9 dB over the board's full scale.
// tools/soundtest_assets.py sets each file's level from there. The engine check stays at the board's scale.
constexpr double kHeadroom = 0.25;

void write_wav(const std::string &path, const std::vector<float> &stereo, size_t frames, uint32_t rate,
               double scale = kHeadroom) {
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); std::exit(2); }
    const uint32_t bytes = uint32_t(frames * 4);
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (size_t i = 0; i < frames * 2; ++i) {
        const double v = std::max(-1.0, std::min(1.0, scale * double(stereo[i])));
        u16(uint16_t(int16_t(std::lround(v * 32767.0))));
    }
    std::fclose(f);
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: render_audio ROM_CACHE OUT_DIR [--only CMD] [--seconds MAX]\n");
        return 2;
    }
    const std::string cache = argv[1], out_dir = argv[2];
    uint32_t only = 0; double max_seconds = 360;
    std::vector<uint32_t> wanted;   // --only's, for the effects
    for (int i = 3; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--only")) {
            for (char *at = argv[++i]; *at; at += *at == ',') wanted.push_back(uint32_t(std::strtoul(at, &at, 16)));
            only = wanted.empty() ? 0 : wanted[0];
        }
        else if (!std::strcmp(argv[i], "--seconds")) max_seconds = std::atof(argv[++i]);
    }
    bool effects = false;
    int engine_rpm = -1;   // --engine RPM: the engine's layers at that rpm controller value (be17), 2 s, OUT_DIR/engine.wav
    for (int i = 3; i < argc; ++i) if (!std::strcmp(argv[i], "--effects")) effects = true;
    for (int i = 3; i + 1 < argc; ++i) if (!std::strcmp(argv[i], "--engine")) engine_rpm = std::atoi(argv[i + 1]);
    const auto program = read_file(cache + "/sound_program.bin");
    const auto pcm1 = read_file(cache + "/pcm1.bin"), pcm2 = read_file(cache + "/pcm2.bin");
    const double rate = double(snd::SoundBoard::kPcmClock) / 224;
    const uint32_t rate_hz = uint32_t(std::lround(rate));

    if (engine_rpm >= 0) {   // a check of game/sound.c's engine (tools/render_audio/engine_layers.cpp) against the board
        Board b(program, pcm1, pcm2);
        double fm_peak = 0;
        boot(b, &fm_peak);
        const uint8_t on[] = {0xbe, 0x17, uint8_t(engine_rpm), 0xbe, 0x19, 0x08, 0xbe, 0x37, 0x00};
        b.board.send(on, sizeof on);
        b.run(0.5, &fm_peak);
        const std::vector<float> audio = b.run(2.0, &fm_peak);
        write_wav(out_dir + "/engine.wav", audio, audio.size() / 2, rate_hz, 1.0);
        return 0;
    }
    if (effects) {
        std::FILE *etsv = std::fopen((out_dir + "/effects.tsv").c_str(), "w");
        if (!etsv) { std::perror(out_dir.c_str()); return 2; }
        std::fprintf(etsv, "command\tframes\theld\tseconds\tpeak_db\n");
        std::vector<uint32_t> commands;
        for (uint32_t bank = 0x20; bank <= 0x22; ++bank)
            for (uint32_t i = 0; i < 0x80; ++i) commands.push_back(0xae0000u | bank << 8 | i);
        for (uint32_t note = 0; note < 0x80; ++note) commands.push_back(0x9e007fu | note << 8);
        unsigned sounding = 0, held = 0;
        for (uint32_t command : commands) {
            if (!wanted.empty() && std::find(wanted.begin(), wanted.end(), command) == wanted.end()) continue;
            Board b(program, pcm1, pcm2);
            double fm_peak = 0;
            boot(b, &fm_peak);
            const uint8_t cmd[3] = {uint8_t(command >> 16), uint8_t(command >> 8), uint8_t(command)};
            b.board.send(cmd, 3);
            std::vector<float> audio;
            size_t last_sound = 0; bool heard = false;
            const double chunk = 0.05, cap = 12.0;
            for (double t = 0; t < cap; t += chunk) {
                const std::vector<float> part = b.run(chunk, &fm_peak);
                for (size_t i = 0; i < part.size(); ++i)
                    if (std::fabs(part[i]) > kSilence) { last_sound = (audio.size() + i) / 2 + 1; heard = true; }
                audio.insert(audio.end(), part.begin(), part.end());
                if (heard && audio.size() / 2 > last_sound + size_t(0.5 * rate)) break;
                if (!heard && t > 2.0) break;
            }
            if (!heard) continue;
            const bool is_held = audio.size() / 2 <= last_sound + size_t(0.5 * rate);
            const size_t frames = is_held ? audio.size() / 2 : last_sound;
            double peak = 0;
            for (size_t i = 0; i < 2 * frames; ++i) peak = std::max(peak, double(std::fabs(audio[i])));
            char name[32];
            std::snprintf(name, sizeof name, "/e%06x.wav", command);
            write_wav(out_dir + name, audio, frames, rate_hz);
            std::fprintf(etsv, "%06x\t%zu\t%d\t%.3f\t%.1f\n", command, frames, is_held ? 1 : 0, frames / rate,
                         20 * std::log10(peak + 1e-12));
            ++sounding; held += is_held;
            if (fm_peak > 0) std::printf("%06x: FM output present (not mixed)\n", command);
        }
        std::fclose(etsv);
        std::printf("effects: %u commands sound, %u still sounding at the cap\n", sounding, held);
        return 0;
    }
    std::FILE *tsv = std::fopen((out_dir + "/music.tsv").c_str(), "w");
    if (!tsv) { std::perror(out_dir.c_str()); return 2; }
    std::fprintf(tsv, "command\ttrack\tframes\tloops\tseconds\tpeak_db\n");
    for (const nm_music_entry_t &m : nm_music_map) {
        if (only && m.command != only) continue;
        Board b(program, pcm1, pcm2);
        double fm_peak = 0;
        boot(b, &fm_peak);
        const uint8_t cmd[3] = {uint8_t(m.command >> 16), uint8_t(m.command >> 8), uint8_t(m.command)};
        b.board.send(cmd, 3);
        std::vector<float> audio;
        // A piece that ends: render until 3 s of silence after sound. A loop:
        // the full time, then find the loop.
        const double chunk = 0.25;
        size_t last_sound = 0;
        bool heard = false;
        for (double t = 0; t < (m.loops ? max_seconds : std::min(max_seconds, 240.0)); t += chunk) {
            const std::vector<float> part = b.run(chunk, &fm_peak);
            for (size_t i = 0; i < part.size(); ++i)
                if (std::fabs(part[i]) > kSilence) { last_sound = (audio.size() + i) / 2 + 1; heard = true; }
            audio.insert(audio.end(), part.begin(), part.end());
            if (!m.loops && heard && audio.size() / 2 > last_sound + size_t(3 * rate)) break;
        }
        if (!heard) { std::printf("%06x: silent\n", m.command); continue; }
        double peak = 0;
        for (float v : audio) peak = std::max(peak, double(std::fabs(v)));
        // A looping piece is rendered whole (MAX seconds); tools/music_loops.py
        // finds its loop and makes the seam.
        const size_t frames = m.loops ? audio.size() / 2 : last_sound;
        char name[32];
        std::snprintf(name, sizeof name, "/t%02u.wav", unsigned(m.track));
        write_wav(out_dir + name, audio, frames, rate_hz);
        std::fprintf(tsv, "%06x\t%u\t%zu\t%u\t%.2f\t%.1f\n", m.command, unsigned(m.track), frames, unsigned(m.loops),
                     frames / rate, 20 * std::log10(peak + 1e-12));
        std::printf("%06x -> t%02u: %.2f s, peak %.1f dBFS%s\n", m.command, unsigned(m.track), frames / rate,
                    20 * std::log10(peak + 1e-12), fm_peak > 0 ? " (FM output present, not mixed!)" : "");
        std::fflush(stdout);
    }
    std::fclose(tsv);
    return 0;
}
