#!/usr/bin/env python3
"""The builder's changes to its copy of upstream (stage.sh makes it): a run draws only the pictures something reads.

  patch_up.py UP
"""
import pathlib, sys
up = pathlib.Path(sys.argv[1])

def edit(path, *pairs):
    p = up / path
    t = p.read_text()
    for old, new in pairs:
        assert t.count(old) == 1, (path, old, t.count(old))
        t = t.replace(old, new)
    p.write_text(t)

edit("src/runtime/video.h", ("    int width() const { return W + 2 * margin_; }", """    int width() const { return W + 2 * margin_; }
    bool compose = true; // false: the tables are kept, no picture is drawn (sloptona64's builder)"""))
edit("src/runtime/video.cpp", ("    profile_.tile_cache = ticks() - before;\n#ifndef M2_VITA_RENDER_OPT\n",
    "    profile_.tile_cache = ticks() - before;\n    if (!compose) return;\n#ifndef M2_VITA_RENDER_OPT\n"))
edit("platform/dreamcast-native/tools/m2segment.cpp",
("""        std::string video_dump, nvram_dir, save_nvram_dir;
""", """        std::string video_dump, nvram_dir, save_nvram_dir;
        // --screens FIRST LAST EVERY (sloptona64's builder): pictures are drawn for these frames only (and the two before
        // each); the exports read few or none.
        uint64_t screens_first = 0, screens_last = UINT64_MAX, screens_every = 1;
"""),
("""            else if (!std::strcmp(argv[i], "--dump-video") && i + 1 < argc) video_dump = argv[++i];
""", """            else if (!std::strcmp(argv[i], "--dump-video") && i + 1 < argc) video_dump = argv[++i];
            else if (!std::strcmp(argv[i], "--pictures")) tools::dreamcast::write_pictures = true;
            else if (!std::strcmp(argv[i], "--screens") && i + 3 < argc) {
                screens_first = number(argv[++i], "first screen"), screens_last = number(argv[++i], "last screen");
                screens_every = std::max<uint64_t>(number(argv[++i], "screen step"), 1);
            }
"""),
("""            game.run_frame(input);
            if (race_trace.file)""", """            game.board().video().compose = consumed_frame + 2 >= screens_first && consumed_frame <= screens_last &&
                (consumed_frame + 2) % screens_every <= 2 && (!hud_trace.file || hud_trace.due());
            game.run_frame(input);
            if (race_trace.file)"""))
# The materials' pictures: the N64's converters read the indexed form (.m2t) beside each, a quarter of the size.
edit("platform/dreamcast-native/tools/dreamcast_assets.h",
("inline void export_texture_materials(", "inline bool write_pictures = false; // m2segment --pictures\ninline void export_texture_materials("),
("        write_tga(directory / name, image);\n        const auto state", "        if (write_pictures) write_tga(directory / name, image);\n        const auto state"),
("""    for (uint32_t color : image.pixels) {
        const uint8_t bgra[] = {uint8_t(color), uint8_t(color >> 8), uint8_t(color >> 16), uint8_t(color >> 24)};
        out.write(reinterpret_cast<const char *>(bgra), sizeof bgra);
    }
""", """    out.write(reinterpret_cast<const char *>(image.pixels.data()), std::streamsize(image.pixels.size() * 4)); // (little-endian)
"""))
# What a return observer is told: the return's own address, as the recompiled code tells it.
edit("src/refcore/i960_ref.cpp", ("do_ret();", "m_IP = m_PIP; do_ret();"))
# The HUD's traces look at a picture every so many rows from the race's start.
edit("platform/dreamcast-native/tools/trace_hud.hpp", ("    uint64_t rows = 0, snapshot_every = 0;", """    uint64_t rows = 0, snapshot_every = 0;
    bool due() const { return !snapshot_every || (rows + 2) % snapshot_every <= 2; } // within three rows"""),
("&& baked < 64)", "&& baked < 0)")) # (their textures' pictures: nothing reads them)
# The two traces of text keep the fields that the converters read, and no others: a race's is 201 MB with all of them.
(up / "platform/dreamcast-native/tools/sieve.hpp").write_text("""// Rows of "TAG key=value ..." on their way to a file, less the fields not in `want` (sloptona64's builder).
#pragma once
#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
namespace tools {
struct Sieve { std::FILE *to; std::set<std::string> want; std::string rest; };
inline std::FILE *sieve(std::FILE *to, std::set<std::string> want) {
    if (!to) return to;
    cookie_io_functions_t io{};
    io.write = [](void *cookie, const char *data, size_t size) -> ssize_t {
        auto &s = *static_cast<Sieve *>(cookie);
        s.rest.append(data, size);
        std::string kept;
        size_t at = 0;
        for (size_t end; (end = s.rest.find('\\n', at)) != std::string::npos; at = end + 1) {
            const std::string row = s.rest.substr(at, end - at);
            if (row[0] == '#') { kept += row + '\\n'; continue; }
            for (size_t from = 0, to; from <= row.size(); from = to + 1) {
                to = std::min(row.find(' ', from), row.size());
                const std::string field = row.substr(from, to - from);
                if (!from) kept += field;
                else if (s.want.count(field.substr(0, field.find('=')))) kept += ' ' + field;
            }
            kept += '\\n';
        }
        s.rest.erase(0, at);
        return std::fwrite(kept.data(), 1, kept.size(), s.to) == kept.size() ? ssize_t(size) : 0;
    };
    io.close = [](void *cookie) -> int {
        auto *s = static_cast<Sieve *>(cookie);
        const int bad = std::fclose(s->to);
        delete s;
        return bad;
    };
    return fopencookie(new Sieve{to, std::move(want), {}}, "w", io);
}
}
""")
FIELDS = {"race": "n frame phase course x y z view cells focus",       # camera_path.py, convert_start.py, convert_cells.py
          "hud": "frame active remaining lap rank x z yaw rpm2 best leader_id lx lz lyaw pd6 cars overlay zoom leader player needle rpanel ricons"}
for name, opened in (("race", 'std::fopen(path.c_str(), "w");\n        if (!file) throw std::runtime_error("cannot create race trace");'),
                     ("hud", 'std::fopen((directory / "hud.trace").c_str(), "w");')):
    call, rest = opened.split(";", 1)
    edit(f"platform/dreamcast-native/tools/trace_{name}.hpp", ("#pragma once\n", '#pragma once\n#include "sieve.hpp"\n'),
         ("file = " + opened, "file = ::tools::sieve(" + call + ", {" + ", ".join(f'"{f}"' for f in FIELDS[name].split()) + "});" + rest))
# Of a frame's tile memory only the four scroll registers, which camera_path.py reads (scripts.py): 64 KB each, 2,768 a course.
edit("platform/dreamcast-native/tools/m2segment.cpp",
     ("for (uint32_t a = 0; a < 0x10000; ++a) std::fputc(b.read_byte(0x01000000 + a), d);", "for (uint32_t a = 0xa000; a < 0xa010; ++a) std::fputc(b.read_byte(0x01000000 + a), d);"))
# Several scenarios on one run: "m2segment IMAGES FRAMES ... --and FRAMES ... --and ...". Each is main() as it was, as a coroutine
# that waits at every frame for the others; they must start alike (the same --inputs and --nvram). Their observers all see the frame.
edit("platform/dreamcast-native/tools/m2segment.cpp",
("#include <cinttypes>\n", "#include <cinttypes>\n#include <coroutine>\n#include <exception>\n"),
("""} // namespace

int main(int argc, char **argv) {
    if (argc < 3) { usage(); return 2; }
""", """struct Job {
    struct promise_type {
        int code = 0;
        Job get_return_object() { return {std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_always initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_value(int value) { code = value; }
        void unhandled_exception() { std::terminate(); }
    };
    std::coroutine_handle<promise_type> at;
    rt::Cpu::CallObserver call = nullptr; void *call_data = nullptr;
    rt::Cpu::ReturnObserver back = nullptr; void *back_data = nullptr;
    decltype(rt::Geo::object_observer) object = nullptr; void *object_data = nullptr;
    bool pushes = false, compose = false, pictures = false;
};
struct SharedGame : rt::GameLoop {
    using rt::GameLoop::GameLoop;
    Job *now = nullptr;
    rt::Inputs input;
    void set_call_observer(rt::Cpu::CallObserver f, void *data) { now->call = f; now->call_data = data; }
    void set_return_observer(rt::Cpu::ReturnObserver f, void *data) { now->back = f; now->back_data = data; }
};
std::vector<Job> jobs;
Job *current = nullptr;
void all_calls(void *, const rt::Cpu &cpu, uint32_t target, int type) { for (Job &j : jobs) if (j.call) j.call(j.call_data, cpu, target, type); }
void all_returns(void *, const rt::Cpu &cpu, uint32_t source) { for (Job &j : jobs) if (j.back) j.back(j.back_data, cpu, source); }
void all_objects(void *, const rt::Geo::geo_state &state, const rt::Geo::ObjectSource &source, std::span<const uint32_t> words) {
    for (Job &j : jobs) if (j.object) j.object(j.object_data, state, source, words);
}
std::unique_ptr<SharedGame> shared;
std::string shared_start;

Job job(int argc, char **argv);

} // namespace

int main(int argc, char **argv) {
    std::vector<std::vector<char *>> args(1);
    for (int i = 0; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--and")) args.push_back({argv[0], argv[1]}); else args.back().push_back(argv[i]);
    }
    for (auto &a : args) jobs.push_back(job(int(a.size()), a.data()));
    for (size_t left = jobs.size(); left;) {
        for (Job &j : jobs) {
            if (j.at.done()) continue;
            if (shared) {
                auto &geo = shared->board().geometry();
                shared->now = &j;
                geo.object_observer = j.object; geo.object_observer_data = j.object_data; geo.record_pushes = j.pushes;
            }
            current = &j;
            tools::dreamcast::write_pictures = j.pictures;
            j.at.resume();
            j.pictures = tools::dreamcast::write_pictures;
            if (j.at.done()) {
                --left;
                if (j.at.promise().code) return j.at.promise().code;
                j.call = nullptr; j.back = nullptr; j.object = nullptr; j.pushes = j.compose = false;
                continue;
            }
            auto &geo = shared->board().geometry();
            j.object = geo.object_observer; j.object_data = geo.object_observer_data; j.pushes = geo.record_pushes;
            j.compose = shared->board().video().compose;
        }
        if (!left) break;
        bool call = false, back = false, object = false, pushes = false, compose = false;
        for (const Job &j : jobs) call |= !!j.call, back |= !!j.back, object |= !!j.object, pushes |= j.pushes, compose |= j.compose;
        auto &geo = shared->board().geometry();
        geo.object_observer = object ? all_objects : nullptr;
        geo.object_observer_data = nullptr; geo.record_pushes = pushes;
        shared->board().video().compose = compose;
        shared->rt::GameLoop::set_call_observer(call ? all_calls : nullptr, nullptr);
        shared->rt::GameLoop::set_return_observer(back ? all_returns : nullptr, nullptr);
        shared->run_frame(shared->input);
    }
    return 0;
}

namespace {
Job job(int argc, char **argv) {
    if (argc < 3) { usage(); co_return 2; }
"""),
("            else { usage(); return 2; }\n", "            else { usage(); co_return 2; }\n"),
("""        rt::GameLoop game(load_images(images), false);
        if (!nvram_dir.empty()) tools::load_nvram(game, nvram_dir);
""", """        if (!shared) {
            shared = std::make_unique<SharedGame>(load_images(images), false);
            shared->now = current;
            shared_start = inputs + '|' + nvram_dir;
            if (!nvram_dir.empty()) tools::load_nvram(*shared, nvram_dir);
        } else if (shared_start != inputs + '|' + nvram_dir) throw std::runtime_error("--and needs the same --inputs and --nvram");
        SharedGame &game = *shared;
"""),
("            game.run_frame(input);\n", "            game.input = input;\n            co_await std::suspend_always{};\n"),
("""        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "m2segment: %s\\n", error.what());
        return 1;
    }
}""", """        co_return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "m2segment: %s\\n", error.what());
        co_return 1;
    }
}
} // namespace"""))
# The sky's export runs the arcade's own code on the board: what that changes is put back for the scenarios beside it. Its check of
# every heading against the original (512 of them, most of its time) was done when it was written: 8 are left.
edit("platform/dreamcast-native/tools/export_sky.hpp",
("    // Poison the two planes first:", """    struct Kept {       // work RAM and tile RAM
        rt::M2Board &board; std::vector<uint32_t> words;
        static uint32_t at(uint32_t i) { return i < 0x40000 ? 0x500000 + 4 * i : 0x1000000 + 4 * (i - 0x40000); }
        explicit Kept(rt::M2Board &b) : board(b), words(0x44000) { for (uint32_t i = 0; i < words.size(); ++i) words[i] = b.read_dword(at(i)); }
        ~Kept() { for (uint32_t i = 0; i < words.size(); ++i) board.write_dword(at(i), words[i]); }
    } kept(board);
    // Poison the two planes first:"""),
("i<512;++i) {\n        const uint16_t heading", "i<512;i+=64) {\n        const uint16_t heading"))
# The board's memories read in one go: 83 MB a character at a time took a second or more of every run.
edit("platform/dreamcast-native/tools/m2segment.cpp",
("    return {std::istreambuf_iterator<char>(f), {}};\n}\n\n// The game's images", """    f.seekg(0, std::ios::end);
    std::vector<uint8_t> data(size_t(f.tellg()));
    f.seekg(0);
    f.read(reinterpret_cast<char *>(data.data()), std::streamsize(data.size()));
    return data;
}

// The game's images"""))
