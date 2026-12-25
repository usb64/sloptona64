#!/usr/bin/env python3
"""The build as a list of steps: what the Makefile and docs/building.md do, for the page and for run_native.py.

  recipe.py OUT.json      the steps, as the page reads them

A step: id, what it says while it runs, its weight (seconds on the page, for the progress bar), its commands and what they
leave (`out`, files or folders; `drop`: those that nothing reads). `ready`: the page carries what it makes. `show`: for the page's
show alone (app.js), nothing of it in the ROM. It starts when every step that makes one of its `needs` is done. A command: ("m2segment",
args), another tool, or ("py", script, args). Paths are the repository's.
"""
import json
import pathlib
import runpy
import sys

R = "build/rom_cache/daytona93"
X = "build/romdata/export"
N = "build/romdata/native"
FS = "build/game/filesystem"
UP = "extern/daytona-arcade-recomp"
DN = UP + "/platform/dreamcast-native"
T = DN + "/tools"
INPUTS = DN + "/recipes/inputs"
TO_END = UP + "/scripts/inputs/race_to_end.txt"
NONE = ["--screens", "4000000", "4000000", "1"]      # no picture is looked at
STEPS = []


def step(name, say, cmds, out, needs=(), weight=5, version=None, ready=False, drop=(), show=False):
    STEPS.append(dict(id=name, say=say, cmds=[[str(a) for a in c] for c in cmds], out=[out] if isinstance(out, str) else out,
                      needs=[needs] if isinstance(needs, str) else list(needs), weight=weight, version=version, ready=ready, drop=list(drop), show=show))


def seg(frames, *args, screens=NONE):
    return ["m2segment", R, frames, *args, *screens]


def segs(*runs):
    """Several of seg()'s that start alike as one run (patch_up.py, --and)."""
    return runs[0] + [a for r in runs[1:] for a in ["--and", *r[2:]]]


# ------------------------------------------------------------------------------------------------ the arcade's program, run
CELLS = {0: "cells240", 1: "cells1", 2: "cells2"}
VIDEO = {0: "video300", 1: "video1", 2: "video2"}
NAMES = {0: "Beginner", 1: "Expert", 2: "Advanced"}
FRAME = {0: 240, 2: 3422, 1: 6602}
WINDOW = {0: (180, 2944), 2: (3362, 6124), 1: (6542, 9304)}
OBJECTS = {0: 300, 2: 3482, 1: 6662}


def cells(c):
    return seg(FRAME[c], "--export-native-cells", f"{X}/{CELLS[c]}", "--race-scenery-lights")


# The attract mode, once, for everything that is read out of it; its first seconds apart (the page's show waits for them).
step("first", "Reading Beginner's scenery and the cars", [segs(cells(0), seg(300, "--dump-video", f"{X}/video300"), seg(528, "--export-native-race-cars", f"{X}/racecars"))],
     [f"{X}/{CELLS[0]}", f"{X}/video300", f"{X}/racecars"])
step("world-lists", "Finding the courses' objects",
     [["py", f"{T}/prepare_world_objects.py", "lists", R, f"{X}/world{c}/lists.txt", "--course", c,
       *(["--extra-models", f"{DN}/recipes/world-object-models.txt"] if c == 0 else [])] for c in (0, 2, 1)], [f"{X}/world{c}/lists.txt" for c in (0, 2, 1)])
step("attract", "Watching the attract mode", [segs(
    seg(9400, "--trace-race", f"{X}/attract/attract9400.trace", "--trace-attract"), cells(2), cells(1),
    *[seg(FRAME[c], "--export-native-sky", f"{X}/sky{c}") for c in (0, 2, 1)],
    *[seg(WINDOW[c][1] + 6, "--dump-2d", f"{X}/attract/c{c}/tiles", WINDOW[c][0], WINDOW[c][1] + 5, 1) for c in (0, 2, 1)],
    *[seg(OBJECTS[c], "--export-native-objects", f"{X}/world{c}/lists.txt", f"{X}/world{c}/objects") for c in (0, 2, 1)])],
    [f"{X}/attract/attract9400.trace", *[f"{X}/{CELLS[c]}" for c in (2, 1)], *[f"{X}/sky{c}" for c in (0, 2, 1)], *[f"{X}/attract/c{c}" for c in (0, 2, 1)],
     *[f"{X}/world{c}/objects" for c in (0, 2, 1)]], [f"{X}/world{c}/lists.txt" for c in (0, 2, 1)])
for c in (0, 2, 1):
    W = f"{X}/world{c}"
    step(f"world-sources{c}", f"Sorting {NAMES[c]}'s objects",
         [["py", f"{T}/prepare_world_objects.py", "sources", R, f"{W}/objects", f"{X}/{CELLS[c]}", f"{W}/sources", "--course", c]],
         f"{W}/sources", [f"{W}/objects", f"{X}/{CELLS[c]}"])
RACE = {0: ("games-A.txt", 7500), 2: ("inputs-advanced-finish.txt", 17800), 1: ("inputs-expert-finish.txt", 19100)}
START = {c: seg(2950, "--inputs", f"{INPUTS}/{RACE[c][0]}", "--trace-objects", f"{X}/start{c}/objects.trace", 2300, 2949,
                "--trace-objects-models", f"{X}/start{c}/models") for c in (1, 2)}


def hud_map(tag, inputs, frames, first):       # first: the trace's first frame; no picture before it is looked at
    return seg(frames, "--inputs", f"{INPUTS}/{inputs}", "--trace-hud", f"{X}/hud-trace{tag}", 250, screens=["--screens", first - 4, 4000000, 1])


for c in (1, 2, 0):      # with its start and, on Expert, the leader's mark on the map
    more = ([START[c]] if c else []) + ([hud_map("-lead", RACE[1][0], 13000, 2367)] if c == 1 else [])
    step(f"race{c}", f"Driving a race on {NAMES[c]}", [segs(seg(RACE[c][1], "--inputs", f"{INPUTS}/{RACE[c][0]}", "--trace-race", f"{X}/race{c}.trace"), *more)],
         [f"{X}/race{c}.trace"] + ([f"{X}/start{c}"] if c else []) + ([f"{X}/hud-trace-lead"] if c == 1 else []))
for c, inputs, frames, first in ((1, "inputs-expert-timeout.txt", 9100, 2367), (2, "inputs-advanced-timeout.txt", 8000, 2327)):
    step(f"map{c}", f"Driving over {NAMES[c]}'s map", [segs(hud_map(c, inputs, frames, first), seg(4000, "--inputs", f"{INPUTS}/{inputs}", "--dump-video", f"{X}/{VIDEO[c]}"))],
         [f"{X}/hud-trace{c}", f"{X}/{VIDEO[c]}"])
for country, name in (("USA", "usa"), ("JPN", "jpn")):
    step(f"nvram-{country}", "Setting the board's country",
         [["py", f"{T}/settings_eeprom.py", f"{R}/program.bin", f"{X}/{country}/nvram", "--country", name]], f"{X}/{country}/nvram")
    nv = ["--nvram", f"{X}/{country}/nvram"]
    for kind, frames, inputs in (("rte", 2600, TO_END), ("adv", 1700, f"{INPUTS}/course_advanced.txt"), ("exp", 1740, f"{INPUTS}/course_expert.txt")):
        step(f"select-{kind}-{country}", "Reading the course select",
             [seg(frames, *nv, "--inputs", inputs, "--export-native-select", f"{X}/{country}/select-{kind}", screens=["--screens", 1000, 4000000, 1])],
             f"{X}/{country}/select-{kind}", f"{X}/{country}/nvram")
    step(f"hud-{country}", "Driving a race for the HUD",
         [seg(13300, *nv, "--inputs", f"{INPUTS}/inputs-finish-fast.txt", "--trace-hud", f"{X}/{country}/hud-trace", 250, screens=["--screens", 2575, 4000000, 1])],
         f"{X}/{country}/hud-trace", f"{X}/{country}/nvram")
step("freeplay", "Setting the board to free play", [["py", "tools/native/freeplay_eeprom.py", f"{R}/program.bin", 0, f"{X}/USA/freeplay"]], f"{X}/USA/freeplay")
step("title", "Reading the title", [seg(3120, "--nvram", f"{X}/USA/freeplay", "--export-native-2d", f"{X}/USA/title", screens=["--screens", 3118, 3120, 1])],
     f"{X}/USA/title", f"{X}/USA/freeplay")
step("warning", "Reading the warning screen",
     [seg(3486, "--nvram", f"{X}/USA/nvram", "--dump-frames", f"{X}/USA/warning", 3485, 3485, 1, screens=["--screens", 3484, 3486, 1])],
     f"{X}/USA/warning", f"{X}/USA/nvram")
POST = f"{X}/post"
step("post", "Reading the results' pictures", [
    ["write", f"{POST}/photo-lists.txt", "288cb94\n"],
    segs(seg(240, "--export-native-result-models", f"{POST}/result-models", "--pictures"), seg(240, "--export-native-finish-models", f"{POST}/finish-models", "--pictures"),
         seg(240, "--export-native-name-models", f"{POST}/name-models"), seg(300, "--export-native-objects", f"{POST}/photo-lists.txt", f"{POST}/podium-photo", "--pictures")),
    seg(240, "--export-result-label-colors", f"{POST}/result-colours.txt", "--export-name-label-colors", f"{POST}/name-colours.txt")], POST)
step("selcars", "Reading the transmission screen's cars", [
    segs(seg(1735, "--inputs", TO_END, "--trace-objects", f"{X}/selcars/objects.trace", 1700, 1730, "--trace-objects-models", f"{X}/selcars/models"),
         seg(1701, "--inputs", TO_END, "--dump-video", f"{X}/selcars/video"))], f"{X}/selcars")

# ------------------------------------------------------------------------------------------------ the race's data
P = f"{N}/packs"
H = f"{N}/headers"
step("packs", "Converting the cars' handling and the roads", [["py", f"{T}/prepare_drive.py", R, f"{P}/drive.dnd"]] + [cmd for c in (0, 1, 2) for cmd in [
    ["py", f"{T}/prepare_contact.py", R, c, f"{P}/course{c}.dnc"], ["py", f"{T}/prepare_road.py", R, c, f"{P}/course{c}.dnr"],
    *[["py", f"{T}/prepare_path.py", R, c, r, f"{P}/course{c}-route{r}.dnp"] for r in range(8)]]],
    [f"{P}/drive.dnd"] + [f"{P}/course{c}{e}" for c in (0, 1, 2) for e in (".dnc", ".dnr", *[f"-route{r}.dnp" for r in range(8)])])
VIS = {0: "scenery.dnv", 1: "course1.dnv", 2: "course2.dnv"}
for c in (0, 1, 2):
    step(f"visibility{c}", f"Working out what {NAMES[c]} shows", [["py", f"{T}/prepare_visibility.py", R, c, f"{X}/{CELLS[c]}", f"{P}/{VIS[c]}"]],
         f"{P}/{VIS[c]}", f"{X}/{CELLS[c]}")
step("headers", "Converting the race's tables", [
    ["py", f"{T}/prepare_intro.py", R, f"{H}/intro/intro_drive_data.h", "--race-cars"],
    ["py", f"{T}/prepare_intro.py", R, f"{H}/podium-data/podium_data.h", "--podium", "--courses", "0,1,2"],
    ["py", f"{T}/prepare_intro.py", R, f"{H}/race-start-data/race_start_data.h", "--race-start", "--courses", "0,1,2"],
    ["py", f"{T}/prepare_race_records.py", f"{R}/program.bin", f"{H}/record-data/race_record_data.h", "--name-output", f"{H}/name/name_entry_data.h"],
    ["py", f"{T}/prepare_race_intents.py", f"{R}/program.bin", f"{H}/intent-data/race_intent_data.h"],
    ["py", f"{T}/prepare_result_actor.py", f"{R}/program.bin", f"{H}/result-data/result_actor_data.h"],
    ["py", "tools/native/player_wheels.py", f"{R}/program.bin", "build/game/gen/player_wheels.h"]],
    [f"{H}/{d}" for d in ("intro", "podium-data", "race-start-data", "record-data", "name", "intent-data", "result-data")] + ["build/game/gen/player_wheels.h"])
ALL_PACKS = [f"{P}/{VIS[c]}" for c in (0, 1, 2)]
step("race-data", "Converting the race's data for the N64", [["py", "tools/native/convert_packs.py", P, FS]],
     [f"{FS}/drive.dnd"] + [f"{FS}/{VIS[c]}" for c in (0, 1, 2)] + [f"{FS}/course{c}{e}" for c in (0, 1, 2) for e in (".dnc", ".dnr", *[f"-route{r}.dnp" for r in range(8)])],
     [f"{P}/drive.dnd"] + ALL_PACKS + [f"{P}/course{c}{e}" for c in (0, 1, 2) for e in (".dnc", ".dnr", *[f"-route{r}.dnp" for r in range(8)])])

# ------------------------------------------------------------------------------------------------ scenery, cars, pictures
CARSIGNAL = f"{X}/carsignal"
WORLDS = [f"{X}/world{c}" for c in (0, 1, 2)]
step("catalogue", "Putting the cars and moving objects together", [
    ["py", "tools/scene/convert_start.py", "merge", f"{X}/racecars", f"{X}/start2/models", f"{X}/start2/objects.trace", CARSIGNAL],
    ["py", "tools/scene/world_actors.py", CARSIGNAL, *WORLDS, "--tables", f"{FS}/world"],
    ["py", "tools/scene/world_clock.py", T, CARSIGNAL, *WORLDS, "--tables", f"{FS}/clock"]],
    [CARSIGNAL] + [f"{FS}/world{c}.obj" for c in (0, 1, 2)] + [f"{FS}/clock{c}.clk" for c in (0, 1, 2)],
    [f"{X}/racecars", f"{X}/start2"] + [f"{X}/world{c}/{d}" for c in (0, 1, 2) for d in ("objects", "sources")])
step("cars", "Converting the cars", [["py", "tools/scene/convert_actors.py", "--catalog", CARSIGNAL, f"{X}/video300", f"{FS}/cars.act", f"{FS}/cars.cat",
     "--tunnel", f"{X}/video2"]], [f"{FS}/cars.act", f"{FS}/cars.cat", f"{FS}/cars.vtx", f"{FS}/cars.anm"], [CARSIGNAL, f"{X}/video300", f"{X}/video2"])
for c in (0, 2, 1):
    step(f"camera{c}", f"Following {NAMES[c]}'s cameras", [["py", "tools/scene/camera_path.py", f"{X}/attract/attract9400.trace", f"{X}/attract/intro{c}.cam",
         "--phase", "3,4,5,6,7", "--course", c, "--tiles", f"{X}/attract/c{c}/tiles"]], f"{X}/attract/intro{c}.cam", [f"{X}/attract/attract9400.trace", f"{X}/attract/c{c}"])
    step(f"course{c}", f"Converting {NAMES[c]}'s scenery", [["py", "tools/scene/convert_cells.py", f"{X}/{CELLS[c]}", f"{X}/{VIDEO[c]}", f"{X}/attract/intro{c}.cam",
         f"{FS}/course{c}.scn", "--world", f"{X}/world{c}/sources", f"{X}/world{c}/objects", "--race", f"{X}/race{c}.trace",
         "--order", "build/draw_order", f"{X}/course{c}.view", *(["--strict-order"] if c == 0 else []),
         *(["--tunnel", f"{R}/program.bin", 2] if c == 2 else [])]], [f"{FS}/course{c}.scn", f"{FS}/course{c}.vtx"],
         [f"{X}/{CELLS[c]}", f"{X}/{VIDEO[c]}", f"{X}/attract/intro{c}.cam", f"{X}/world{c}/sources", f"{X}/world{c}/objects", f"{X}/race{c}.trace"])
    step(f"sky-art{c}", f"Converting {NAMES[c]}'s sky", [["py", "tools/scene/convert_sky.py", f"{X}/sky{c}", f"{FS}/sky{c}.sky"]], f"{FS}/sky{c}.sky", f"{X}/sky{c}")
    step(f"overhead{c}", f"Finding what stands over {NAMES[c]}'s road", [["py", "tools/scene/convert_overhead.py", f"{X}/{CELLS[c]}", f"{X}/{VIDEO[c]}", f"{X}/race{c}.trace",
         f"{P}/course{c}", f"{FS}/course{c}.ovr"]], f"{FS}/course{c}.ovr", [f"{X}/{CELLS[c]}", f"{X}/{VIDEO[c]}", f"{X}/race{c}.trace", f"{P}/course{c}.dnr", f"{P}/course{c}-route0.dnp"])
for c in (1, 2):
    step(f"signal{c}", f"Timing {NAMES[c]}'s start", [["py", "tools/scene/convert_start.py", "table", f"{X}/start{c}/objects.trace", f"{X}/race{c}.trace", f"{FS}/start{c}.sig"]],
         f"{FS}/start{c}.sig", [f"{X}/start{c}", f"{X}/race{c}.trace"])
step("title-art", "Converting the title", [["py", "tools/scene/convert_title.py", f"{X}/USA/title", f"{R}/program.bin", f"{FS}/title.t2d"]], f"{FS}/title.t2d", f"{X}/USA/title")
step("warning-art", "Converting the warning screen", [["py", "tools/scene/convert_warning.py", f"{X}/USA/warning/frame_03485.rgb", f"{FS}/warning.t2d"]], f"{FS}/warning.t2d", f"{X}/USA/warning")
for country, out in (("USA", FS), ("JPN", f"{FS}/jp")):
    sel = [f"{X}/{country}/select-{k}" for k in ("rte", "adv", "exp")]
    step(f"select-art-{country}", "Converting the course select", [["py", "tools/scene/convert_select.py", *sel, f"{out}/select.t2d"]], f"{out}/select.t2d", sel)
step("results-art", "Converting the results", [["py", "tools/scene/convert_results.py", R, POST, f"{FS}/results.t2d"],
     ["py", "tools/scene/convert_results.py", "--finish", POST, f"{FS}/finish.t2d"]], [f"{FS}/results.t2d", f"{FS}/podium.t2d", f"{FS}/finish.t2d"], POST)
step("name-art", "Converting the name entry", [
    ["py", f"{T}/prepare_models.py", f"{POST}/name-models", f"{N}/name-layout/name.dnm", "--name-models", R, "--name-header", f"{H}/name-layout/name_data.h", "--share-positions"],
    ["py", "tools/scene/convert_name.py", R, POST, f"{FS}/name.t2d", f"{FS}/name.nms"]], [f"{H}/name-layout", f"{FS}/name.t2d", f"{FS}/name.nms"], POST)
step("attract-art", "Converting the attract mode's lettering", [["py", "tools/scene/convert_attract_2d.py", R, f"{X}/attract/c0/tiles/pens_00180.bin", f"{X}/attract/a2d",
     f"{H}/attract-2d/attract_2d_data.h", f"{FS}/attract2d.t2d"]], [f"{H}/attract-2d", f"{FS}/attract2d.t2d"], f"{X}/attract/c0")
step("selcars-art", "Converting the transmission screen's cars", [["py", "tools/scene/convert_select_cars.py", f"{X}/selcars/objects.trace", f"{X}/selcars/models", f"{X}/selcars/video",
     f"{X}/selcars/catalog", f"{FS}/selcars.act", f"{FS}/selcars.scr"]], [f"{FS}/selcars.act", f"{FS}/selcars.anm", f"{FS}/selcars.vtx", f"{FS}/selcars.scr"], f"{X}/selcars")
MAPS = [f"{X}/hud-trace{t}" for t in ("2", "1", "-lead")]
for country, number, out in (("USA", 0, f"{FS}/hud"), ("JPN", 1, f"{FS}/jp/hud")):
    step(f"hud-art-{country}", "Converting the HUD", [["py", "tools/native/prepare_hud_region.py", number, R, f"{X}/{country}/hud-trace", f"{X}/{country}/hud",
         "--course-map", 2, MAPS[0], "--course-map", 1, MAPS[1], "--second-marker", 1, MAPS[2], "--first-bank", 60, "--max-banks", 4],
         ["copy", f"{X}/{country}/hud/hud", out]], [f"{X}/{country}/hud", out], [f"{X}/{country}/hud-trace", *MAPS])
step("menu-art", "Drawing the menus' pictures", [["py", "tools/menu_art.py", "pad", f"{FS}/pad.t2d"], ["py", "tools/menu_art.py", "cat", "game/art/cat.png", f"{FS}/cat.t2d"],
     ["py", "tools/native/race_script.py", "tools/native/watch_race.txt", 2584, f"{FS}/watch.scr"],
     ["write", f"{FS}/test.opt", "%-255s\n" % "TESTOPT1"]], [f"{FS}/pad.t2d", f"{FS}/cat.t2d", f"{FS}/watch.scr", f"{FS}/test.opt"], ready=True)

# ------------------------------------------------------------------------------------------------ sound
D = "build/romdata"
ST = "build/soundtest/filesystem"
REPEATS = "build/repeats"
MUSIC = {"ae1001": 2, "ae1002": 15, "ae1003": 8, "ae1004": 4, "ae1005": 16, "ae1006": 7, "ae1007": 3, "ae1008": 1, "ae1009": 5, "ae100a": 9,
         "ae100b": 12, "ae100c": 11, "ae100d": 13, "ae100e": 6, "ae1010": 17, "ae1011": 10, "ae1012": 14, **{f"ae1{0x013 + i:03x}": 18 + i for i in range(12)},
         **{f"ae1{0x020 + i:03x}": 30 + i for i in range(6)}, "ae1026": 40, "ae1027": 36, "ae1028": 37, "ae1029": 38, "ae102a": 39, "ae102b": 45,
         "ae102c": 44, "ae102d": 42, "ae102e": 41, "ae102f": 43}     # the command that plays each piece (music_map.h)
COMMAND = {t: c for c, t in MUSIC.items()}
# A race's song alone, the others a few together, about as long each.
SONGS = [[5], [3], [4], [6], [1, 2, 16, 45], [11, 41], [12, 13], [14, 44, 42, 43, 22], [7, 8, 9, 10, 15, 40, 38, 36, 37, 39, 35], [*range(17, 22), *range(23, 35)]]
LOOPS = json.loads((pathlib.Path(__file__).resolve().parent / "data/loops.json").read_text())     # loops.py: the race songs' loops
PARTS = []
for k, tracks in enumerate(SONGS):
    race = tracks[0] in (3, 4, 5, 6)
    part = ",".join(map(str, tracks))
    PARTS.append(f"{D}/index/{k}.txt")
    step(f"music{k}", "Playing the arcade's music", [["render_audio", R, f"{D}/music", "--seconds", LOOPS[f"t{t:02d}"]["seconds"] if race else 900, "--only", COMMAND[t]] for t in tracks],
         [f"{D}/music/t{t:02d}.wav" for t in tracks])
    step(f"songs{k}", "Looping a race song" if race else "Converting the music", [["py", "tools/soundtest_assets.py", D, ST, part, PARTS[-1]]],
         [PARTS[-1]] + [p for t in tracks for p in (f"{ST}/music/t{t:02d}.wav64", f"{D}/soundtest-work/t{t:02d}.wav")], [f"{D}/music/t{t:02d}.wav" for t in tracks])
for t in (3, 4, 5, 6):
    step(f"repeats{t}", "Cutting a race song's repeats", [["py", "tools/music_repeats.py", D, f"{ST}/music", REPEATS, f"t0{t}"]],
         [f"{REPEATS}/t0{t}.jmp", f"{REPEATS}/t0{t}.wav64"], [f"{ST}/music/t0{t}.wav64", f"{D}/soundtest-work/t0{t}.wav"])
USED = runpy.run_path(str(pathlib.Path(__file__).resolve().parent.parent / "tools/soundtest_assets.py"))
EFFECTS = sorted({c for c, _ in USED["used_effects"]() if c not in USED["CROWDS"]})
step("effects", "Playing the arcade's sounds", [["render_audio", R, f"{D}/effects", "--effects", "--only", ",".join(EFFECTS)]], f"{D}/effects")
PARTS.append(f"{D}/index/effects.txt")
step("sounds", "Converting the sounds", [["py", "tools/soundtest_assets.py", D, ST, "effects", PARTS[-1]]], [PARTS[-1], f"{ST}/sfx"], f"{D}/effects")
step("engine", "Reading the engine's sound", [["engine_layers", R, f"{FS}/engine.eng"]], f"{FS}/engine.eng")
step("rain", "Making the rain", [["py", "tools/rain_sound.py", "audioconv64", FS, "rain"], ["py", "tools/rain_sound.py", "audioconv64", FS, "tornado"]],
     [f"{FS}/rain.wav64", f"{FS}/tornado.wav64"], ready=True)
step("pause", "Reading the pause's drums", [["py", "tools/pause_loop.py", R, f"{FS}/pause.raw"]], f"{FS}/pause.raw")
step("sound-index", "Listing the sounds", [["py", "tools/builder_index.py", f"{ST}/index.txt", "none", *PARTS],
     ["py", "tools/sound_names.py", f"{R}/program.bin", f"{ST}/index.txt", f"{FS}/index.txt"]], f"{FS}/index.txt", PARTS)

# ------------------------------------------------------------------------------------------------ the Saturn's soundtrack
SW, SF = "build/romdata/saturn", "build/saturn/filesystem"
DISC = {1: 3, 2: 5, 3: 6, 4: 7, 5: 8, 6: 9, 7: 10, 8: 11, 9: 12, 10: 13, 11: 14, 12: 15, 13: 16, 14: 17, 15: 18, 16: 19, 45: 4, 46: 2}   # saturn_assets.py TRACKS
SPARTS = []
for k, tracks in enumerate([[5], [3], [4], [6], [1, 2, 7, 8, 9, 10], [11, 12, 13, 14], [15, 16, 45, 46]]):
    SPARTS.append(f"{SW}/index/{k}.txt")
    step(f"saturn{k}", "Converting the Saturn's music", [["py", "tools/saturn_assets.py", SW, f"{D}/soundtest-work", f"{FS}/index.txt", SF, ",".join(map(str, tracks)), SPARTS[-1]]],
         [SPARTS[-1]] + [f"{SF}/saturn/t{t:02d}.wav64" for t in tracks],
         [f"{FS}/index.txt"] + [f"{SW}/s{DISC[t]:02d}.wav" for t in tracks] + [f"{D}/soundtest-work/t{t:02d}.wav" for t in tracks if t != 46], version="saturn")
step("saturn-index", "Listing the Saturn's music", [["py", "tools/builder_index.py", f"{SF}/index.txt", f"{FS}/index.txt", *SPARTS]], f"{SF}/index.txt", [f"{FS}/index.txt", *SPARTS], version="saturn")

# ------------------------------------------------------------------------------------------------ the page's show (app.js)
CALLS = ("eae2100", "eae2105", "eae2106", "eae2107", "eae2108")    # start your engines; seven, five, two laps to go; the last lap
step("calls", "Warming up the announcer", [["render_audio", R, f"{D}/calls", "--effects", "--only", ",".join(c[1:] for c in CALLS)]],
     [f"{D}/calls/{c}.wav" for c in CALLS], show=True)
step("show", "Rolling out the car", [["py", "tools/show.py", f"{X}/racecars", f"{X}/{CELLS[0]}", f"{X}/video300", "build/show/show.bin"]], "build/show/show.bin",
     [f"{X}/racecars", f"{X}/{CELLS[0]}", f"{X}/video300"], show=True)

# ------------------------------------------------------------------------------------------------ the program and the ROM
PROGRAM, O = "build/program", "build/out"      # PROGRAM: what the page carries of it (program.py)
JP_HUD = f"{X}/JPN/hud/hud_data.h"
step("program", "Putting the arcade's tables into the game's program", [["py", "tools/fill_program.py", f"{PROGRAM}/sloptona64.elf", f"{PROGRAM}/tables.json", f"{O}/program.elf",
     f"{H}/intro/intro_drive_data.h", f"{H}/podium-data/podium_data.h", f"{H}/race-start-data/race_start_data.h", f"{H}/record-data/race_record_data.h",
     f"{H}/name/name_entry_data.h", f"{H}/intent-data/race_intent_data.h", f"{H}/result-data/result_actor_data.h", f"{H}/name-layout/name_data.h",
     f"{H}/attract-2d/attract_2d_data.h", f"{X}/USA/hud/hud_data.h", JP_HUD, "build/game/gen/player_wheels.h"]], f"{O}/program.elf",
     [H, "build/game/gen/player_wheels.h", f"{X}/USA/hud", f"{X}/JPN/hud"])
PACK = ("*.t2d *.act *.cat *.scn *.sky *.ovr *.sig *.obj *.clk *.nms *.scr *.eng *.dnd *.dnc *.dnr *.dnp *.dnv jp/*.t2d hud/* jp/hud/*").split()  # the Makefile's
PACKED = "build/game/packed"
for version, tag, saturn in (("arcade", "", []), ("saturn", "-saturn", [["copy", SF, PACKED]])):
    rom, elf = f"sloptona64{tag}", f"{O}/sloptona64{tag}.elf"
    step(f"rom{tag}", "Putting the ROM together", [
        ["copy", FS, PACKED], ["copy", f"{ST}/music", f"{PACKED}/music"], ["copy", f"{ST}/sfx", f"{PACKED}/sfx"], ["copy", REPEATS, f"{PACKED}/music"],
        ["pack", FS, PACKED, *PACK], *saturn, ["mkdfs", f"{O}/game{tag}.dfs", PACKED],
        ["copy", f"{O}/program.elf", f"{elf}.stripped"], ["copy", f"{PROGRAM}/sloptona64.elf.sym", f"{elf}.sym"],
        ["n64elfcompress", "-o", O, "-c", 1, f"{elf}.stripped"],
        ["n64tool", "--toc", "--title", "Daytona USA 64", "--category", "N", "--output", f"{O}/{rom}.z64", "--align", 256, f"{elf}.stripped", f"{elf}.sym",
         f"{O}/game{tag}.dfs", f"{PROGRAM}/libdragon.version", f"{PROGRAM}/toolchain.version", f"{PROGRAM}/sloptona64.elf.fns"],
        ["ed64romconfig", "--savetype", "eeprom16k", "--expansionpak", "unspecified", "--regionfree", f"{O}/{rom}.z64"]],
        f"{O}/{rom}.z64", [FS, ST, REPEATS, f"{O}/program.elf"] + ([SF] if tag else []), version=version)

if __name__ == "__main__":
    json.dump(STEPS, open(sys.argv[1], "w"), indent=1)
    print(len(STEPS), "steps")
