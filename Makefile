# sloptona64: Daytona USA for the Nintendo 64.
#
#   make             the self-test ROM (ROM-free; see README.md)
#   make check       build it and run it in ares (tools/run-ares.sh)
#
# Needs N64_INST (libdragon preview toolchain and library) and tiny3d patched
# (patches/tiny3d) and built in extern/tiny3d. See docs/building.md.

BUILD_DIR = build
include $(N64_INST)/include/n64.mk
include extern/tiny3d/t3d.mk
# libdragon fills every uninitialised local with a pattern on each call (n64.mk): a memset of the
# gameplay's per-car arrays several times a tick, 3.7% of the race's CPU in the console's profile.
N64_C_AND_CXX_FLAGS += -ftrivial-auto-var-init=uninitialized

UPSTREAM := extern/daytona-arcade-recomp
DN       := $(UPSTREAM)/platform/dreamcast-native
SF       := extern/softfloat

all: sloptona64-selftest.z64 sloptona64-audiotest.z64
.PHONY: all check clean

# ---------------------------------------------------------------------------
# Float rules.
#
# libdragon compiles everything with -ffast-math. The gameplay is bit-exact to
# the arcade only with IEEE semantics and no contraction, exactly as upstream
# builds it for its host lockstep tests and for the Dreamcast
# (-fno-fast-math -ffp-contract=off). These flags come last on the command line
# of every gameplay object, so they override libdragon's.
STRICT_FP := -fno-fast-math -ffp-contract=off -fno-associative-math -fno-reciprocal-math \
             -fsigned-zeros -fno-finite-math-only -ftrapping-math -fno-math-errno

# ---------------------------------------------------------------------------
# Profile-guided optimisation (docs/building.md, "The profile"; plan row 130). The console's instruction cache is 16 KiB
# and the code a race runs is ten times that: GCC puts the parts of a function that never run in a race out of the way of
# those that do when it knows which they are. tools/native/profile/NAME.gcda holds the counts of build/.../NAME.o, taken
# by tools/native/profile.py from races of a PROFILE=make build. PROFILE=none: without.
PROFILE ?= use
PROFILE_DIR := tools/native/profile
ifeq ($(PROFILE),make)
PROFILE_CFLAGS = -fprofile-arcs -fprofile-update=single -fprofile-info-section=gcov_info
PROFILE_DEFINE := -DGAME_COUNTS
N64_LDFLAGS += -lgcov
else ifneq ($(filter use trace,$(PROFILE)),)
# Loops are not unrolled nor their tails copied for it: more code. What no race ran is compiled as without a profile. No
# -freorder-blocks-and-partition: it puts a function's cold half in a section of its own, and the two halves of an address
# (HI16, LO16) in different ones, which the linker cannot pair: it warns and may get the address wrong.
PROFILE_CFLAGS = $(if $(wildcard $(PROFILE_DIR)/$(basename $(notdir $@)).gcda),-fprofile-use=$(PROFILE_DIR) \
    -fprofile-prefix-path=$(CURDIR)/$(patsubst %/,%,$(dir $@)) -fprofile-correction -fprofile-partial-training -fno-reorder-blocks-and-partition \
    -fno-unroll-loops -fno-peel-loops -fno-tracer -Wno-coverage-mismatch -Wno-error)
PROFILE_DEFINE := $(if $(filter trace,$(PROFILE)),-DGAME_TRACE)
endif
PROFILE_STAMP := $(BUILD_DIR)/profile.txt
PROFILE_NOW := $(PROFILE) $(shell cat $(PROFILE_DIR)/*.gcda | cksum)
$(shell mkdir -p $(BUILD_DIR); [ "$$(cat $(PROFILE_STAMP) 2>/dev/null)" = "$(PROFILE_NOW)" ] || echo "$(PROFILE_NOW)" > $(PROFILE_STAMP))

# ---------------------------------------------------------------------------
# Berkeley SoftFloat 3e (8086-SSE specialisation) for src/platform/fpu_ieee.c.
SF_PRIMITIVES := s_eq128 s_le128 s_lt128 s_shortShiftLeft128 s_shortShiftRight128 \
  s_shortShiftRightJam64 s_shortShiftRightJam64Extra s_shortShiftRightJam128 \
  s_shortShiftRightJam128Extra s_shiftRightJam32 s_shiftRightJam64 s_shiftRightJam64Extra \
  s_shiftRightJam128 s_shiftRightJam128Extra s_countLeadingZeros8 s_countLeadingZeros16 \
  s_countLeadingZeros32 s_countLeadingZeros64 s_add128 s_sub128 s_mul64ByShifted32To128 \
  s_mul64To128 s_mul128By32 s_approxRecip_1Ks s_approxRecip32_1 s_approxRecipSqrt_1Ks \
  s_approxRecipSqrt32_1
SF_SPECIALIZE := softfloat_raiseFlags s_f32UIToCommonNaN s_commonNaNToF32UI s_propagateNaNF32UI \
  s_f64UIToCommonNaN s_commonNaNToF64UI s_propagateNaNF64UI
SF_OTHERS := s_roundToI32 s_roundToI64 s_normSubnormalF32Sig s_roundPackToF32 s_normRoundPackToF32 \
  s_addMagsF32 s_subMagsF32 s_mulAddF32 s_normSubnormalF64Sig s_roundPackToF64 \
  s_normRoundPackToF64 s_addMagsF64 s_subMagsF64 s_mulAddF64 softfloat_state \
  i32_to_f32 i32_to_f64 i64_to_f32 i64_to_f64 f32_to_i32 f32_to_i64 f32_to_i32_r_minMag \
  f32_to_i64_r_minMag f32_to_f64 f32_roundToInt f32_add f32_sub f32_mul f32_mulAdd f32_div \
  f32_sqrt f32_eq f32_le f32_lt f32_eq_signaling f32_le_quiet f32_lt_quiet f32_isSignalingNaN \
  f64_to_i32 f64_to_i64 f64_to_i32_r_minMag f64_to_i64_r_minMag f64_to_f32 f64_roundToInt \
  f64_add f64_sub f64_mul f64_mulAdd f64_div f64_sqrt f64_eq f64_le f64_lt f64_eq_signaling \
  f64_le_quiet f64_lt_quiet f64_isSignalingNaN
SF_OBJS := $(SF_PRIMITIVES:%=$(BUILD_DIR)/softfloat/%.o) $(SF_SPECIALIZE:%=$(BUILD_DIR)/softfloat/8086-SSE/%.o) \
           $(SF_OTHERS:%=$(BUILD_DIR)/softfloat/%.o)
SF_CFLAGS := -DSOFTFLOAT_FAST_INT64 -DSOFTFLOAT_ROUND_ODD -DINLINE_LEVEL=5 -DSOFTFLOAT_FAST_DIV32TO16 \
             -DSOFTFLOAT_FAST_DIV64TO32 -Isrc/platform/softfloat -I$(SF)/source/8086-SSE -I$(SF)/source/include
$(BUILD_DIR)/softfloat/%.o: $(SF)/source/%.c
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) $(SF_CFLAGS) $(STRICT_FP) -w -o $@ $<
$(BUILD_DIR)/libsoftfloat.a: $(SF_OBJS)
	@echo "    [AR] $@"
	$(N64_AR) -rcs $@ $^

# The FPU trap handler. tools/check_fpu_object.sh verifies it has no FPU code of its own.
PLATFORM_CFLAGS := -Isrc/platform -I$(SF)/source/include -Isrc/platform/softfloat
$(BUILD_DIR)/src/platform/fpu_ieee.o: CFLAGS += $(PLATFORM_CFLAGS) $(STRICT_FP)

# ---------------------------------------------------------------------------
# Upstream gameplay (platform/dreamcast-native/code), unmodified sources.
GAMEPLAY_SRCS := drive.c contact.c road.c path.c visibility.c geometry.c
GAMEPLAY_OBJS := $(GAMEPLAY_SRCS:%.c=$(BUILD_DIR)/gameplay/%.o)
GAMEPLAY_CFLAGS := -I$(DN)/include -I$(DN)/code -G0
# Upstream's printf formats assume uint32_t is unsigned int; on this ABI it is
# unsigned long, the same 32 bits. Not our code: keep the warning, not the error.
UPSTREAM_WARNINGS := -Wno-error=format -Wno-error=stringop-overflow -Wno-error=array-bounds -Wno-error=stringop-overread
$(BUILD_DIR)/gameplay/%.o: $(DN)/code/%.c
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) $(GAMEPLAY_CFLAGS) $(STRICT_FP) $(UPSTREAM_WARNINGS) -o $@ $<

# ---------------------------------------------------------------------------
# Self-test ROM: upstream's ROM-free gameplay tests, the FPU layer's checks and
# a hardware report, run on the console. See selftest/README.md.
# round_i32 and finite_bits walk all 2^32 floats (hours on the VR4300): sampled
# versions of them are in selftest/sampled_bits.c instead.
SELFTEST_UPSTREAM := drive contact road path visibility steer_curve wrong_way slot_machine contact_clear
SELFTEST_UPSTREAM_OBJS := $(SELFTEST_UPSTREAM:%=$(BUILD_DIR)/selftest/upstream/test_%.o)
$(BUILD_DIR)/selftest/upstream/test_%.o: $(DN)/tests/test_%.c selftest/include/assert.h selftest/upstream_shim.h
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) -Iselftest/include $(GAMEPLAY_CFLAGS) -I$(DN)/tests $(STRICT_FP) $(UPSTREAM_WARNINGS) \
	  -include selftest/upstream_shim.h -Dmain=selftest_upstream_$* -o $@ $<

SELFTEST_SRCS := selftest/main.c selftest/fpu_checks.c selftest/sampled_bits.c src/platform/fpu_ieee.c
$(BUILD_DIR)/selftest/main.o: CFLAGS += -Isrc/platform
$(BUILD_DIR)/selftest/fpu_checks.o: CFLAGS += -Isrc/platform $(STRICT_FP)
$(BUILD_DIR)/selftest/sampled_bits.o: CFLAGS += -Isrc/platform $(GAMEPLAY_CFLAGS) $(STRICT_FP) $(UPSTREAM_WARNINGS)

$(BUILD_DIR)/sloptona64-selftest.elf: $(SELFTEST_SRCS:%.c=$(BUILD_DIR)/%.o) $(SELFTEST_UPSTREAM_OBJS) \
    $(GAMEPLAY_OBJS) $(BUILD_DIR)/libsoftfloat.a
sloptona64-selftest.z64: N64_ROM_TITLE = "sloptona64 selftest"

# ---------------------------------------------------------------------------
# Audio test ROM: the MultiPCM engine on the RSP mixer against host references
# (audiotest/main.c). Its inputs come from the host tool tools/mpcm_check:
# synthetic sample ROMs (no game data) and the expected loudness.
MPCM_CHECK := tools/mpcm_check/mpcm_check
$(MPCM_CHECK): tools/mpcm_check/mpcm_check.cpp src/audio/mpcm.c src/audio/mpcm.h
	$(MAKE) -C tools/mpcm_check CC=cc CXX=c++
AUDIOTEST_GEN := $(BUILD_DIR)/audiotest/gen
$(AUDIOTEST_GEN)/audiotest_data.h: $(MPCM_CHECK)
	@mkdir -p $(AUDIOTEST_GEN)/filesystem
	$(MPCM_CHECK) --export $(AUDIOTEST_GEN)/filesystem > /dev/null
	mv $(AUDIOTEST_GEN)/filesystem/audiotest_data.h $@
$(AUDIOTEST_GEN)/filesystem/pcm0.bin: $(AUDIOTEST_GEN)/audiotest_data.h
$(BUILD_DIR)/audiotest.dfs: N64_MKDFS_ROOT = $(AUDIOTEST_GEN)/filesystem
$(BUILD_DIR)/audiotest.dfs: $(AUDIOTEST_GEN)/filesystem/pcm0.bin
$(BUILD_DIR)/audiotest/main.o: $(AUDIOTEST_GEN)/audiotest_data.h
$(BUILD_DIR)/audiotest/main.o: CFLAGS += -Isrc/audio -I$(AUDIOTEST_GEN)
$(BUILD_DIR)/src/audio/%.o: CFLAGS += -Isrc/audio
AUDIOTEST_SRCS := audiotest/main.c src/audio/mpcm.c src/audio/mpcm_mixer.c
$(BUILD_DIR)/sloptona64-audiotest.elf: $(AUDIOTEST_SRCS:%.c=$(BUILD_DIR)/%.o)
sloptona64-audiotest.z64: $(BUILD_DIR)/audiotest.dfs
sloptona64-audiotest.z64: N64_ROM_TITLE = "sloptona64 audiotest"

# ---------------------------------------------------------------------------
# Music codec cost test (musictest/main.c): needs your ROM set's rendered
# music (docs/building.md, build/romdata), so it is not part of `all`.
MUSICTEST_FS := $(BUILD_DIR)/musictest/filesystem
MUSICTEST_TRACK ?= t04
$(MUSICTEST_FS)/m_vadpcm.wav64 $(MUSICTEST_FS)/m_ulc.wav64 $(MUSICTEST_FS)/m_opus.wav64: build/romdata/music-final/$(MUSICTEST_TRACK).wav
	@mkdir -p $(MUSICTEST_FS)/tmp
	$(N64_AUDIOCONV) --wav-compress 1 -o $(MUSICTEST_FS)/tmp $< && mv $(MUSICTEST_FS)/tmp/$(MUSICTEST_TRACK).wav64 $(MUSICTEST_FS)/m_vadpcm.wav64
	$(N64_AUDIOCONV) --wav-compress ulc,quality=70 -o $(MUSICTEST_FS)/tmp $< && mv $(MUSICTEST_FS)/tmp/$(MUSICTEST_TRACK).wav64 $(MUSICTEST_FS)/m_ulc.wav64
	$(N64_AUDIOCONV) --wav-compress 3 -o $(MUSICTEST_FS)/tmp $< && mv $(MUSICTEST_FS)/tmp/$(MUSICTEST_TRACK).wav64 $(MUSICTEST_FS)/m_opus.wav64
	rmdir $(MUSICTEST_FS)/tmp
$(BUILD_DIR)/musictest.dfs: N64_MKDFS_ROOT = $(MUSICTEST_FS)
$(BUILD_DIR)/musictest.dfs: $(MUSICTEST_FS)/m_vadpcm.wav64 $(MUSICTEST_FS)/m_ulc.wav64 $(MUSICTEST_FS)/m_opus.wav64
$(BUILD_DIR)/sloptona64-musictest.elf: $(BUILD_DIR)/musictest/main.o
sloptona64-musictest.z64: $(BUILD_DIR)/musictest.dfs
sloptona64-musictest.z64: N64_ROM_TITLE = "sloptona64 musictest"

# ---------------------------------------------------------------------------
# Sound test ROM (soundtest/main.c): every music piece and every sound the
# game plays, at the player's control. Needs your ROM set's renders in
# build/romdata (docs/building.md); `make soundtest`. Not part of `all`, and
# the ROM must not be distributed: it holds ROM-derived audio.
SOUNDTEST_FS := $(BUILD_DIR)/soundtest/filesystem
$(SOUNDTEST_FS)/index.txt: tools/soundtest_assets.py tools/music_loops.py build/romdata/music/music.tsv build/romdata/effects/effects.tsv
	python3 -I tools/soundtest_assets.py build/romdata $(SOUNDTEST_FS)
$(BUILD_DIR)/soundtest.dfs: N64_MKDFS_ROOT = $(SOUNDTEST_FS)
$(BUILD_DIR)/soundtest.dfs: $(SOUNDTEST_FS)/index.txt
$(BUILD_DIR)/sloptona64-soundtest.elf: $(BUILD_DIR)/soundtest/main.o
sloptona64-soundtest.z64: $(BUILD_DIR)/soundtest.dfs
sloptona64-soundtest.z64: N64_ROM_TITLE = "Daytona sound test"
soundtest: sloptona64-soundtest.z64
.PHONY: soundtest
# The same with scripted button presses, for emulator runs without input.
$(BUILD_DIR)/soundtest-demo/main.o: soundtest/main.c
	@mkdir -p $(dir $@)
	$(CC) -c $(CFLAGS) -DSOUNDTEST_DEMO -o $@ $<
$(BUILD_DIR)/sloptona64-soundtest-demo.elf: $(BUILD_DIR)/soundtest-demo/main.o
sloptona64-soundtest-demo.z64: $(BUILD_DIR)/soundtest.dfs
sloptona64-soundtest-demo.z64: N64_ROM_TITLE = "Daytona sound test"

# ---------------------------------------------------------------------------
# Upstream's host tools (docs/building.md) export what the arcade draws.
# ROM-derived: built locally, never distributed.
UPSTREAM := extern/daytona-arcade-recomp
M2SEGMENT := $(CURDIR)/$(UPSTREAM)/build-clang/m2segment
M2IMAGES := $(CURDIR)/$(UPSTREAM)/build/rom_cache/daytona93
EXPORT := build/romdata/export
# The arcade's COUNTRY setting (test mode > GAME ASSIGNMENTS). The ROM holds two boards, chosen by the options menu's
# LANGUAGE row (game/game_settings.h game_country): INTERNATIONAL is REGION's, USA (mph, the warning screen) or EXPORT
# (km/h); JAPANESE is JPN's. What differs: the select screens' art and the HUD's, each captured from runs with that
# setting in the board's EEPROM (upstream's tools/settings_eeprom.py, m2segment --nvram) into export/COUNTRY; the
# attract demo's text; the race's two country voices.
REGION ?= USA
REGION_COUNTRY_USA := 0
REGION_COUNTRY_JPN := 1
REGION_COUNTRY_EXPORT := 2
ifeq ($(filter USA EXPORT,$(REGION)),)
$(error REGION must be USA or EXPORT, not "$(REGION)": the Japanese board is in every ROM, a row of the options menu)
endif
COUNTRY := $(REGION_COUNTRY_$(REGION))
COUNTRIES := $(REGION) JPN
M2COUNTRY = --nvram $(CURDIR)/$(EXPORT)/$*/nvram
$(COUNTRIES:%=$(EXPORT)/%/nvram/ioboard_eeprom.bin): $(EXPORT)/%/nvram/ioboard_eeprom.bin:
	@mkdir -p $(EXPORT)/$*; rm -rf $(EXPORT)/$*/nvram
	python3 -I $(UPSTREAM)/platform/dreamcast-native/tools/settings_eeprom.py $(M2IMAGES)/program.bin \
	    $(EXPORT)/$*/nvram --country $(if $(filter USA,$*),usa,$(if $(filter JPN,$*),jpn,export))
# What the region changes is rebuilt when it changes: this file holds the REGION last built.
REGION_STAMP := $(BUILD_DIR)/region.txt
$(shell mkdir -p $(BUILD_DIR); [ "$$(cat $(REGION_STAMP) 2>/dev/null)" = "$(REGION)" ] || echo $(REGION) > $(REGION_STAMP))
$(EXPORT)/cells240/manifest.json:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) 240 --export-native-cells $(CURDIR)/$(EXPORT)/cells240 --race-scenery-lights
$(EXPORT)/video300/palram.bin:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) 300 --dump-video $(CURDIR)/$(EXPORT)/video300
$(EXPORT)/sky0/panorama.tga:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) 240 --export-native-sky $(CURDIR)/$(EXPORT)/sky0
# The renderer (src/render/render.c).
RENDER_OBJS := $(BUILD_DIR)/src/render/render.o
$(BUILD_DIR)/src/render/render.o: CFLAGS += $(RENDERFLAGS) $(PROFILE_CFLAGS)
$(BUILD_DIR)/src/render/render.o: $(PROFILE_STAMP) extern/tiny3d/build/libt3d.a   # so a new library links the ROM again

check: sloptona64-selftest.z64 sloptona64-audiotest.z64
	tools/check_fpu_object.sh $(BUILD_DIR)/src/platform/fpu_ieee.o
	tools/run-ares.sh sloptona64-selftest.z64 --timeout 300 --until "SELFTEST END"
	tools/run-ares.sh sloptona64-audiotest.z64 --timeout 900 --until "AUDIOTEST END"

clean:
	rm -rf $(BUILD_DIR) *.z64

-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d $(BUILD_DIR)/*/*/*.d $(BUILD_DIR)/*/*/*/*.d)

# ---------------------------------------------------------------------------
# Race test ROM (racetest/main.c): upstream's native race on the VR4300, its
# trace hashed. Needs the gameplay packs and headers of upstream's asset
# recipe in build/romdata/native (docs/building.md, "Native gameplay").
NATIVE := build/romdata/native
# Its headers of tables come from the ROM set. The code includes them with the tables only declared; the tables are an object
# of their own (tools/native/arcade_tables.py): race_tables.o, and the game's game_tables.o.
TABLES := $(BUILD_DIR)/tables
RACE_TABLES := $(addprefix $(NATIVE)/headers/,intro/intro_drive_data.h podium-data/podium_data.h race-start-data/race_start_data.h \
    record-data/race_record_data.h name/name_entry_data.h intent-data/race_intent_data.h result-data/result_actor_data.h)
RACE_DECLARED := $(addprefix $(TABLES)/,$(notdir $(RACE_TABLES)))
NATIVE_HEADERS := $(addprefix -I,$(dir $(RACE_TABLES)))   # with the tables in them: this machine's own programs
$(RACE_DECLARED) $(TABLES)/race_tables.c &: tools/native/arcade_tables.py $(RACE_TABLES)
	python3 -I tools/native/arcade_tables.py $(TABLES) race_tables $(RACE_TABLES)
# SIMFLAGS: extra flags for the simulation's objects. -O3 is 8% faster a tick
# than libdragon's -O2 and still bit-exact (the race test's hash).
SIMFLAGS ?= -O3
NATIVE_CFLAGS := $(GAMEPLAY_CFLAGS) -I$(TABLES) -DNM_PACK_LOW_BYTE=0 $(STRICT_FP) $(UPSTREAM_WARNINGS) $(SIMFLAGS)
RACE_SRCS := drive.c contact.c road.c path.c visibility.c meshpack.c render/scene/damage_bodies.c props.c props_scene.c expert_actors.c
RACE_OBJS := $(RACE_SRCS:%.c=$(BUILD_DIR)/native/%.o)
$(RACE_OBJS): NATIVE_CFLAGS += $(PROFILE_CFLAGS)
$(RACE_OBJS): $(PROFILE_STAMP) $(RACE_DECLARED)
$(TABLES)/%.o: $(TABLES)/%.c
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) $(GAME_CFLAGS) -fdata-sections -o $@ $<
# The loaders of the data packs, which the game's ROM holds packed (GAME_PACKED).
PACK_LOADERS := $(patsubst %,$(BUILD_DIR)/native/%.o,drive contact road path visibility)
$(PACK_LOADERS): NATIVE_CFLAGS += -include src/platform/packed_fopen.h
$(PACK_LOADERS): src/platform/packed_fopen.h
$(BUILD_DIR)/native/%.o: $(DN)/code/%.c
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) $(NATIVE_CFLAGS) -o $@ $<
$(BUILD_DIR)/racetest/trace_race_native.o: $(DN)/tests/trace_race_native.c racetest/shim.h $(RACE_DECLARED)
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) -c $(CFLAGS) $(NATIVE_CFLAGS) -include racetest/shim.h -Dmain=trace_race_main -o $@ $<
$(BUILD_DIR)/racetest/main.o: CFLAGS += -Isrc/platform
RACETEST_FS := $(BUILD_DIR)/racetest/filesystem
$(RACETEST_FS)/drive.dnd: tools/native/convert_packs.py tools/native/pack_types.c $(wildcard $(NATIVE)/packs/*)
	python3 tools/native/convert_packs.py $(NATIVE)/packs $(RACETEST_FS)
$(BUILD_DIR)/racetest.dfs: N64_MKDFS_ROOT = $(RACETEST_FS)
$(BUILD_DIR)/racetest.dfs: $(RACETEST_FS)/drive.dnd
$(BUILD_DIR)/sloptona64-racetest.elf: $(BUILD_DIR)/racetest/main.o $(BUILD_DIR)/racetest/trace_race_native.o \
    $(RACE_OBJS) $(TABLES)/race_tables.o $(BUILD_DIR)/src/platform/fpu_ieee.o $(BUILD_DIR)/libsoftfloat.a
sloptona64-racetest.z64: $(BUILD_DIR)/racetest.dfs
sloptona64-racetest.z64: N64_ROM_TITLE = "Daytona race test"
racetest: sloptona64-racetest.z64
.PHONY: racetest

# ---------------------------------------------------------------------------
# The game (game/): upstream's native game on the renderer. Needs the arcade's
# exports (above) and the native packs (docs/building.md).
GAME_FS := $(BUILD_DIR)/game/filesystem
# Made here: several of the rules below write into it at once (make -j).
$(shell mkdir -p $(GAME_FS))
COURSES := 0 1 2
$(EXPORT)/racecars/instances.txt:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) 528 --export-native-race-cars $(CURDIR)/$(EXPORT)/racecars
# The race cars' catalogue, with the standing start's signal (tools/scene/convert_start.py merge) after it.
# Then the courses' world objects the race chooses a mesh of (tools/scene/world_actors.py; their tables worldN.obj).
# Then the frame-counter animations of Advanced and Expert (tools/scene/world_clock.py; their tables clockN.clk).
# &: one run makes them all, and runs again when any is gone (an emptied build/game kept its exports: a ROM without the tables).
WORLD_TABLES := $(COURSES:%=$(GAME_FS)/world%.obj) $(COURSES:%=$(GAME_FS)/clock%.clk)
$(BUILD_DIR)/game.dfs: $(WORLD_TABLES)
$(EXPORT)/carsignal/instances.txt $(WORLD_TABLES) &: tools/scene/convert_start.py tools/scene/world_actors.py tools/scene/world_clock.py \
    $(EXPORT)/racecars/instances.txt $(EXPORT)/start2/objects.trace $(COURSES:%=$(EXPORT)/world%/sources/objects.txt)
	python3 -I tools/scene/convert_start.py merge $(EXPORT)/racecars $(EXPORT)/start2/models $(EXPORT)/start2/objects.trace \
	    $(EXPORT)/carsignal
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/world_actors.py $(EXPORT)/carsignal $(COURSES:%=$(EXPORT)/world%) --tables $(GAME_FS)/world
	python3 -I tools/scene/world_clock.py $(DN)/tools $(EXPORT)/carsignal $(COURSES:%=$(EXPORT)/world%) --tables $(GAME_FS)/clock
# --tunnel: the windows' twins with Advanced's tunnel texture (from its race's texture RAM).
$(GAME_FS)/cars.act: tools/scene/convert_actors.py tools/scene/convert_cells.py $(EXPORT)/carsignal/instances.txt $(EXPORT)/video300/palram.bin \
    $(EXPORT)/video2/palram.bin
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_actors.py --catalog $(EXPORT)/carsignal $(EXPORT)/video300 $@ $(GAME_FS)/cars.cat \
	    --tunnel $(EXPORT)/video2
$(GAME_FS)/drive.dnd: tools/native/convert_packs.py tools/native/pack_types.c $(wildcard $(NATIVE)/packs/*)
	python3 tools/native/convert_packs.py $(NATIVE)/packs $(GAME_FS)
# The courses, numbered as the game numbers them: Beginner 0, Expert 1, Advanced 2. Beginner's cells, palettes and
# sky from the attract; Advanced's and Expert's from the frame each course's race starts on.
CELLS_0 := cells240
VIDEO_0 := video300
CELLS_1 := cells1
VIDEO_1 := video1
CELLS_2 := cells2
VIDEO_2 := video2
COURSE_FRAME_2 := 3422
COURSE_FRAME_1 := 6602
COURSE_INPUTS := $(UPSTREAM)/platform/dreamcast-native/recipes/inputs
COURSE_INPUTS_2 := inputs-advanced-timeout.txt
COURSE_INPUTS_1 := inputs-expert-timeout.txt
$(EXPORT)/cells1/manifest.json $(EXPORT)/cells2/manifest.json: $(EXPORT)/cells%/manifest.json:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) $(COURSE_FRAME_$*) --export-native-cells $(CURDIR)/$(EXPORT)/cells$* --race-scenery-lights
$(EXPORT)/video1/palram.bin $(EXPORT)/video2/palram.bin: $(EXPORT)/video%/palram.bin:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) 4000 --inputs $(CURDIR)/$(COURSE_INPUTS)/$(COURSE_INPUTS_$*) --dump-video $(CURDIR)/$(EXPORT)/video$*
$(EXPORT)/sky1/panorama.tga $(EXPORT)/sky2/panorama.tga: $(EXPORT)/sky%/panorama.tga:
	@mkdir -p $(EXPORT)
	$(M2SEGMENT) $(M2IMAGES) $(COURSE_FRAME_$*) --export-native-sky $(CURDIR)/$(EXPORT)/sky$*
# The attract, as the arcade plays it without inputs (frames 179..9400): per course, in the arcade's order
# Beginner, Advanced, Expert, its cinematic, ranking and V.R. demo (phases 3..7: ATTRACT_WINDOW), then the title.
# Each window's objects and their meshes, and its tile RAM (the sky's scroll).
ATTRACT := $(EXPORT)/attract
ATTRACT_WINDOW_0 := 180 2944
ATTRACT_WINDOW_2 := 3362 6124
ATTRACT_WINDOW_1 := 6542 9304
$(ATTRACT)/attract9400.trace:
	@mkdir -p $(ATTRACT)
	$(M2SEGMENT) $(M2IMAGES) 9400 --trace-race $(CURDIR)/$@ --trace-attract > /dev/null
$(ATTRACT)/c0/objects.trace $(ATTRACT)/c1/objects.trace $(ATTRACT)/c2/objects.trace: $(ATTRACT)/c%/objects.trace:
	rm -rf $(ATTRACT)/c$*; mkdir -p $(ATTRACT)/c$*/tiles
	$(M2SEGMENT) $(M2IMAGES) $$(( $(word 2,$(ATTRACT_WINDOW_$*)) + 6 )) \
	    --trace-objects $(CURDIR)/$@ $(ATTRACT_WINDOW_$*) --trace-objects-models $(CURDIR)/$(ATTRACT)/c$*/models \
	    --dump-2d $(CURDIR)/$(ATTRACT)/c$*/tiles $(word 1,$(ATTRACT_WINDOW_$*)) $$(( $(word 2,$(ATTRACT_WINDOW_$*)) + 5 )) 1 \
	    > /dev/null
.SECONDEXPANSION:
# The world objects outside the scenery table (the courses' actor tables: sign towers, the stand's glazing, the gantry
# board, props), as upstream builds them (recipes/build_assets.sh): their lists, their models from the frame upstream
# uses, then the cells plus one world-space mesh per group (sources/objects.txt). convert_cells.py --world.
OBJECTS_FRAME_0 := 300
OBJECTS_FRAME_2 := 3482
OBJECTS_FRAME_1 := 6662
$(COURSES:%=$(EXPORT)/world%/sources/objects.txt): $(EXPORT)/world%/sources/objects.txt: $(EXPORT)/$$(CELLS_$$*)/manifest.json
	rm -rf $(EXPORT)/world$*; mkdir -p $(EXPORT)/world$*
	python3 $(DN)/tools/prepare_world_objects.py lists $(M2IMAGES) $(EXPORT)/world$*/lists.txt --course $* \
	    $(if $(filter 0,$*),--extra-models $(DN)/recipes/world-object-models.txt)
	$(M2SEGMENT) $(M2IMAGES) $(OBJECTS_FRAME_$*) --export-native-objects $(CURDIR)/$(EXPORT)/world$*/lists.txt \
	    $(CURDIR)/$(EXPORT)/world$*/objects > /dev/null
	python3 $(DN)/tools/prepare_world_objects.py sources $(M2IMAGES) $(EXPORT)/world$*/objects $(EXPORT)/$(CELLS_$*) \
	    $(EXPORT)/world$*/sources --course $* > $(EXPORT)/world$*/report.json
# The attract's camera path: not in the ROM (the attract runs live); the views convert_cells.py lights faces by.
$(COURSES:%=$(ATTRACT)/intro%.cam): $(ATTRACT)/intro%.cam: tools/scene/camera_path.py $(ATTRACT)/attract9400.trace \
    $(ATTRACT)/c%/objects.trace
	@mkdir -p $(ATTRACT)
	python3 -I tools/scene/camera_path.py $(ATTRACT)/attract9400.trace $@ --phase 3,4,5,6,7 --course $* --tiles $(ATTRACT)/c$*/tiles
# A scripted race per course (its inputs, its frames): the cars' positions, the views for the light side of a face.
RACE_0 := games-A.txt 7500
RACE_2 := inputs-advanced-finish.txt 17800
RACE_1 := inputs-expert-finish.txt 19100
$(COURSES:%=$(EXPORT)/race%.trace): $(EXPORT)/race%.trace:
	@mkdir -p $(EXPORT); rm -f $@
	$(M2SEGMENT) $(M2IMAGES) $(word 2,$(RACE_$*)) --inputs $(CURDIR)/$(COURSE_INPUTS)/$(word 1,$(RACE_$*)) \
	    --trace-race $(CURDIR)/$@ > /dev/null
# The cameras of whole races, simulated on this PC, and which scenery needs the depth buffer in their pictures (plan row 117).
$(BUILD_DIR)/autopilot_race: tools/native/autopilot_race.c game/autopilot.h
	@mkdir -p $(BUILD_DIR)
	gcc -O2 -w -Igame -I$(DN)/include -I$(DN)/code $(NATIVE_HEADERS) $< $(addprefix $(DN)/code/,drive.c contact.c road.c path.c \
	    visibility.c render/scene/damage_bodies.c) -o $@ -lm
$(BUILD_DIR)/draw_order: tools/scene/draw_order.c
	@mkdir -p $(BUILD_DIR)
	gcc -O3 -march=native -fopenmp -Wall -Wextra $< -o $@ -lm
$(COURSES:%=$(EXPORT)/course%.view): $(EXPORT)/course%.view: $(BUILD_DIR)/autopilot_race $(wildcard $(NATIVE)/packs/*)
	$< $(NATIVE)/packs $* $@
$(COURSES:%=$(GAME_FS)/course%.scn): $(GAME_FS)/course%.scn: tools/scene/convert_cells.py $(BUILD_DIR)/draw_order $(EXPORT)/course%.view \
    $(EXPORT)/$$(CELLS_$$*)/manifest.json $(EXPORT)/$$(VIDEO_$$*)/palram.bin $(ATTRACT)/intro%.cam $(EXPORT)/world%/sources/objects.txt $(EXPORT)/race%.trace
	python3 -I tools/scene/convert_cells.py $(EXPORT)/$(CELLS_$*) $(EXPORT)/$(VIDEO_$*) $(ATTRACT)/intro$*.cam $@ \
	    --world $(EXPORT)/world$*/sources $(EXPORT)/world$*/objects --race $(EXPORT)/race$*.trace \
	    --order $(BUILD_DIR)/draw_order $(EXPORT)/course$*.view $(if $(filter 0,$*),--strict-order) $(if $(filter 2,$*),--tunnel $(M2IMAGES)/program.bin 2)
$(COURSES:%=$(GAME_FS)/sky%.sky): $(GAME_FS)/sky%.sky: tools/scene/convert_sky.py $(EXPORT)/sky%/panorama.tga
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_sky.py $(EXPORT)/sky$* $@
# What stands over each course: where rain, snow and leaves cannot fall, and the trees leaves come from (weather).
$(COURSES:%=$(GAME_FS)/course%.ovr): $(GAME_FS)/course%.ovr: tools/scene/convert_overhead.py tools/scene/convert_cells.py \
    $(EXPORT)/$$(CELLS_$$*)/manifest.json $(EXPORT)/$$(VIDEO_$$*)/palram.bin $(EXPORT)/race%.trace $(NATIVE)/packs/course%.dnr
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_overhead.py $(EXPORT)/$(CELLS_$*) $(EXPORT)/$(VIDEO_$*) $(EXPORT)/race$*.trace \
	    $(NATIVE)/packs/course$* $@
$(BUILD_DIR)/game.dfs: $(COURSES:%=$(GAME_FS)/course%.scn) $(COURSES:%=$(GAME_FS)/course%.ovr) $(COURSES:%=$(GAME_FS)/sky%.sky) \
    $(GAME_FS)/start1.sig $(GAME_FS)/start2.sig
# The standing start's signal (Advanced, Expert): each course's countdown traced in its scripted race, cut into a
# table by race tick (tools/scene/convert_start.py table).
$(EXPORT)/start1/objects.trace $(EXPORT)/start2/objects.trace: $(EXPORT)/start%/objects.trace:
	rm -rf $(EXPORT)/start$*; mkdir -p $(EXPORT)/start$*
	$(M2SEGMENT) $(M2IMAGES) 2950 --inputs $(CURDIR)/$(COURSE_INPUTS)/$(word 1,$(RACE_$*)) \
	    --trace-objects $(CURDIR)/$@ 2300 2949 --trace-objects-models $(CURDIR)/$(EXPORT)/start$*/models > /dev/null
$(GAME_FS)/start1.sig $(GAME_FS)/start2.sig: $(GAME_FS)/start%.sig: tools/scene/convert_start.py \
    $(EXPORT)/start%/objects.trace $(EXPORT)/race%.trace
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_start.py table $(EXPORT)/start$*/objects.trace $(EXPORT)/race$*.trace $@
# The title from a board set to free play, as the N64 is (its footer reads FREEPLAY, not CREDIT 0/3): the same
# in every country.
$(EXPORT)/$(REGION)/freeplay/ioboard_eeprom.bin: tools/native/freeplay_eeprom.py
	rm -rf $(dir $@)
	python3 -I tools/native/freeplay_eeprom.py $(M2IMAGES)/program.bin $(COUNTRY) $(dir $@)
$(EXPORT)/$(REGION)/title/layers.txt: $(EXPORT)/$(REGION)/freeplay/ioboard_eeprom.bin
	rm -rf $(dir $@)
	$(M2SEGMENT) $(M2IMAGES) 3120 --nvram $(CURDIR)/$(EXPORT)/$(REGION)/freeplay --export-native-2d $(CURDIR)/$(dir $@)
$(GAME_FS)/title.t2d: tools/scene/convert_title.py $(EXPORT)/$(REGION)/title/layers.txt
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_title.py $(EXPORT)/$(REGION)/title $(M2IMAGES)/program.bin $@
# USA's warning screen after the title (attract phase 11, frames 3363..3682 on a USA board): one still frame.
ifeq ($(REGION),USA)
$(EXPORT)/USA/warning/frame_03485.rgb: $(EXPORT)/USA/nvram/ioboard_eeprom.bin
	rm -rf $(dir $@); mkdir -p $(dir $@)
	$(M2SEGMENT) $(M2IMAGES) 3486 --nvram $(CURDIR)/$(EXPORT)/USA/nvram --dump-frames $(CURDIR)/$(dir $@) 3485 3485 1 > $(dir $@)log
$(GAME_FS)/warning.t2d: tools/scene/convert_warning.py tools/scene/convert_title.py $(EXPORT)/USA/warning/frame_03485.rgb
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_warning.py $(EXPORT)/USA/warning/frame_03485.rgb $@
$(BUILD_DIR)/game.dfs: $(GAME_FS)/warning.t2d
endif
# The course and transmission select: three runs through the arcade's select (upstream's inputs: the cursor
# on each course), as upstream's prepare_select.py takes them.
SELECT_INPUTS := $(CURDIR)/$(UPSTREAM)/platform/dreamcast-native/recipes/inputs
$(COUNTRIES:%=$(EXPORT)/%/select-rte/course/frame.txt): $(EXPORT)/%/select-rte/course/frame.txt: $(EXPORT)/%/nvram/ioboard_eeprom.bin
	rm -rf $(EXPORT)/$*/select-rte
	$(M2SEGMENT) $(M2IMAGES) 2600 $(M2COUNTRY) --inputs $(CURDIR)/$(UPSTREAM)/scripts/inputs/race_to_end.txt \
	    --export-native-select $(CURDIR)/$(EXPORT)/$*/select-rte > $(EXPORT)/$*/select-rte.log
$(COUNTRIES:%=$(EXPORT)/%/select-adv/course_cursor1/frame.txt): $(EXPORT)/%/select-adv/course_cursor1/frame.txt: \
    $(EXPORT)/%/nvram/ioboard_eeprom.bin
	rm -rf $(EXPORT)/$*/select-adv
	$(M2SEGMENT) $(M2IMAGES) 1700 $(M2COUNTRY) --inputs $(SELECT_INPUTS)/course_advanced.txt \
	    --export-native-select $(CURDIR)/$(EXPORT)/$*/select-adv > $(EXPORT)/$*/select-adv.log
$(COUNTRIES:%=$(EXPORT)/%/select-exp/course_cursor2/frame.txt): $(EXPORT)/%/select-exp/course_cursor2/frame.txt: \
    $(EXPORT)/%/nvram/ioboard_eeprom.bin
	rm -rf $(EXPORT)/$*/select-exp
	$(M2SEGMENT) $(M2IMAGES) 1740 $(M2COUNTRY) --inputs $(SELECT_INPUTS)/course_expert.txt \
	    --export-native-select $(CURDIR)/$(EXPORT)/$*/select-exp > $(EXPORT)/$*/select-exp.log
SELECT_FRAMES := select-rte/course select-adv/course_cursor1 select-exp/course_cursor2
SELECT_COUNTRY = $(REGION)
$(GAME_FS)/select.t2d: $(REGION_STAMP) $(SELECT_FRAMES:%=$(EXPORT)/$(REGION)/%/frame.txt)
$(GAME_FS)/jp/select.t2d: $(SELECT_FRAMES:%=$(EXPORT)/JPN/%/frame.txt)
$(GAME_FS)/jp/select.t2d: SELECT_COUNTRY = JPN
$(GAME_FS)/select.t2d $(GAME_FS)/jp/select.t2d: tools/scene/convert_select.py tools/scene/convert_title.py
	@mkdir -p $(dir $@)
	python3 -I tools/scene/convert_select.py $(EXPORT)/$(SELECT_COUNTRY)/select-rte $(EXPORT)/$(SELECT_COUNTRY)/select-adv \
	    $(EXPORT)/$(SELECT_COUNTRY)/select-exp $@
# The results and the podium's screen: upstream's label, photo and GAME OVER exports (its recipe steps
# export_ui and podium_screen), read by tools/scene/convert_results.py through upstream's own tools.
POST := $(EXPORT)/post
$(POST)/result-colours.txt:
	@mkdir -p $(POST)
	$(M2SEGMENT) $(M2IMAGES) 240 --export-result-label-colors $(CURDIR)/$@
$(POST)/name-colours.txt:
	@mkdir -p $(POST)
	$(M2SEGMENT) $(M2IMAGES) 240 --export-name-label-colors $(CURDIR)/$@
$(POST)/result-models/instances.txt:
	@mkdir -p $(POST); rm -rf $(POST)/result-models
	$(M2SEGMENT) $(M2IMAGES) 240 --export-native-result-models $(CURDIR)/$(POST)/result-models
$(POST)/podium-photo/mesh_0.txt:
	@mkdir -p $(POST); rm -rf $(POST)/podium-photo
	echo 288cb94 > $(POST)/photo-lists.txt
	$(M2SEGMENT) $(M2IMAGES) 300 --export-native-objects $(CURDIR)/$(POST)/photo-lists.txt $(CURDIR)/$(POST)/podium-photo
$(GAME_FS)/results.t2d: tools/scene/convert_results.py tools/scene/convert_title.py $(POST)/result-colours.txt \
    $(POST)/name-colours.txt $(POST)/result-models/instances.txt $(POST)/podium-photo/mesh_0.txt
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_results.py $(M2IMAGES) $(POST) $@
# The attract's 2D layer: upstream's tools/prepare_attract_2d.py (its data header, the atlas of its characters
# coloured by the pens of an attract frame), the atlas made linear (tools/scene/convert_attract_2d.py).
$(NATIVE)/headers/attract-2d/attract_2d_data.h $(GAME_FS)/attract2d.t2d &: tools/scene/convert_attract_2d.py tools/scene/extra_font.py $(ATTRACT)/c0/objects.trace
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_attract_2d.py $(M2IMAGES) $(ATTRACT)/c0/tiles/pens_00180.bin $(ATTRACT)/a2d \
	    $(NATIVE)/headers/attract-2d/attract_2d_data.h \
	    $(GAME_FS)/attract2d.t2d
$(BUILD_DIR)/game.dfs: $(GAME_FS)/attract2d.t2d
# The finish's GOAL: its four letters (upstream's export_ui step).
$(POST)/finish-models/instances.txt:
	@mkdir -p $(POST); rm -rf $(POST)/finish-models
	$(M2SEGMENT) $(M2IMAGES) 240 --export-native-finish-models $(CURDIR)/$(POST)/finish-models
$(GAME_FS)/finish.t2d: tools/scene/convert_results.py $(POST)/finish-models/instances.txt
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_results.py --finish $(POST) $@
# The name entry: its models (upstream's export_ui step) and the layout header upstream's prepare_models.py
# derives from them; its 2D art and models for the RDP (tools/scene/convert_name.py).
$(POST)/name-models/instances.txt:
	@mkdir -p $(POST); rm -rf $(POST)/name-models
	$(M2SEGMENT) $(M2IMAGES) 240 --export-native-name-models $(CURDIR)/$(POST)/name-models
$(NATIVE)/headers/name-layout/name_data.h: $(POST)/name-models/instances.txt
	rm -rf $(NATIVE)/headers/name-layout $(NATIVE)/name-layout; mkdir -p $(NATIVE)/name-layout $(NATIVE)/headers/name-layout
	cd $(UPSTREAM)/platform/dreamcast-native && python3 tools/prepare_models.py $(CURDIR)/$(POST)/name-models \
	    $(CURDIR)/$(NATIVE)/name-layout/name.dnm --name-models $(M2IMAGES) \
	    --name-header $(CURDIR)/$(NATIVE)/headers/name-layout/name_data.h --share-positions > /dev/null
$(GAME_FS)/name.t2d: tools/scene/convert_name.py tools/scene/convert_results.py $(POST)/name-colours.txt \
    $(POST)/name-models/instances.txt
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_name.py $(M2IMAGES) $(POST) $@ $(GAME_FS)/name.nms
# The transmission screen's two turning cars: every object the arcade draws there (frames 1700..1730 of a
# run through the select), for tools/scene/convert_select_cars.py.
$(EXPORT)/selcars/objects.trace:
	@mkdir -p $(EXPORT); rm -rf $(EXPORT)/selcars; mkdir -p $(EXPORT)/selcars
	$(M2SEGMENT) $(M2IMAGES) 1735 --inputs $(CURDIR)/$(UPSTREAM)/scripts/inputs/race_to_end.txt \
	    --trace-objects $(CURDIR)/$@ 1700 1730 --trace-objects-models $(CURDIR)/$(EXPORT)/selcars/models > /dev/null
# Their colours: the video tables as the transmission screen has them (the attract's differ).
$(EXPORT)/selcars/video/palram.bin: $(EXPORT)/selcars/objects.trace
	$(M2SEGMENT) $(M2IMAGES) 1701 --inputs $(CURDIR)/$(UPSTREAM)/scripts/inputs/race_to_end.txt \
	    --dump-video $(CURDIR)/$(EXPORT)/selcars/video > /dev/null
$(GAME_FS)/selcars.act: tools/scene/convert_select_cars.py tools/scene/convert_actors.py $(EXPORT)/selcars/objects.trace \
    $(EXPORT)/selcars/video/palram.bin
	@mkdir -p $(GAME_FS)
	python3 -I tools/scene/convert_select_cars.py $(EXPORT)/selcars/objects.trace $(EXPORT)/selcars/models \
	    $(EXPORT)/selcars/video $(EXPORT)/selcars/catalog $@ $(GAME_FS)/selcars.scr
$(BUILD_DIR)/game.dfs: $(GAME_FS)/title.t2d $(GAME_FS)/select.t2d $(GAME_FS)/jp/select.t2d $(GAME_FS)/results.t2d \
    $(GAME_FS)/name.t2d $(GAME_FS)/selcars.act $(GAME_FS)/finish.t2d
# The files as the ROM holds them: GAME_FS's, those that are read whole behind a loading screen packed by libdragon's
# mkasset (level 1, LZ4: as fast to load as plain, or faster). Never what is read during a race (the vertices, .vtx and
# .anm, the sound) or found by its text in the ROM (test.opt). 16 KB is what unpacking takes in memory, for that time.
GAME_PACKED := $(BUILD_DIR)/game/packed
PACK := *.t2d *.act *.cat *.scn *.sky *.ovr *.sig *.obj *.clk *.nms *.scr *.eng *.dnd *.dnc *.dnr *.dnp *.dnv jp/*.t2d hud/* jp/hud/*
$(BUILD_DIR)/game.dfs:
	@echo "    [DFS] $@"
	rm -rf $(GAME_PACKED)
	cp -al $(GAME_FS) $(GAME_PACKED)
	cd $(GAME_FS) && for f in $(PACK); do rm $(CURDIR)/$(GAME_PACKED)/$$f && \
	    $(N64_INST)/bin/mkasset -c 1 -w 16 -o $(CURDIR)/$(GAME_PACKED)/$$(dirname $$f) $$f > /dev/null || exit 1; done
	$(N64_MKDFS) $@ $(GAME_PACKED) > /dev/null
# The recordings of the sound test (`make soundtest`), linked in.
# The engine's ten looping layers and their tables (game/sound.c), through upstream's sound sequencer.
tools/render_audio/engine_layers: tools/render_audio/engine_layers.cpp
	$(MAKE) -C tools/render_audio engine_layers
$(GAME_FS)/engine.eng: tools/render_audio/engine_layers
	@mkdir -p $(GAME_FS)
	tools/render_audio/engine_layers $(M2IMAGES) $@
# The rain weather's loop, synthesized from noise (no ROM data).
$(GAME_FS)/rain.wav64: tools/rain_sound.py
	python3 -I tools/rain_sound.py $(N64_AUDIOCONV) $(GAME_FS) rain
$(GAME_FS)/tornado.wav64: tools/rain_sound.py
	python3 -I tools/rain_sound.py $(N64_AUDIOCONV) $(GAME_FS) tornado
# The pause's drum loop (game/sound.c sound_pause), one of the MultiPCM's samples.
$(GAME_FS)/pause.raw: tools/pause_loop.py
	@mkdir -p $(GAME_FS)
	python3 -I tools/pause_loop.py $(M2IMAGES) $@
$(BUILD_DIR)/game.dfs: $(GAME_FS)/pause.raw
# Its race pieces with their repeats stored once (tools/music_repeats.py), four at a time.
REPEATS := $(BUILD_DIR)/repeats
REPEAT_PIECES := $(patsubst %,$(REPEATS)/t0%.jmp,3 4 5 6)
$(REPEAT_PIECES): $(REPEATS)/%.jmp: tools/music_repeats.py $(SOUNDTEST_FS)/index.txt
	OPENBLAS_NUM_THREADS=1 python3 -I tools/music_repeats.py build/romdata $(SOUNDTEST_FS)/music $(REPEATS) $*
$(GAME_FS)/index.txt: tools/sound_names.py $(SOUNDTEST_FS)/index.txt $(REPEAT_PIECES)
	@mkdir -p $(GAME_FS)
	rm -rf $(GAME_FS)/music $(GAME_FS)/sfx
	cp -al $(SOUNDTEST_FS)/music $(SOUNDTEST_FS)/sfx $(GAME_FS)/
	cp -al --remove-destination $(REPEATS)/. $(GAME_FS)/music/
	python3 -I tools/sound_names.py $(M2IMAGES)/program.bin $(SOUNDTEST_FS)/index.txt $@
# The options menu's own pictures: the controller, the sound test's cube.
$(GAME_FS)/pad.t2d: tools/menu_art.py tools/scene/convert_title.py
	@mkdir -p $(GAME_FS)
	python3 -I tools/menu_art.py pad $@
$(GAME_FS)/cat.t2d: tools/menu_art.py tools/scene/convert_title.py game/art/cat.png
	@mkdir -p $(GAME_FS)
	python3 -I tools/menu_art.py cat game/art/cat.png $@
$(BUILD_DIR)/game.dfs: $(GAME_FS)/pad.t2d $(GAME_FS)/cat.t2d
# The HUD art of both countries: upstream's tools/prepare_hud.py with the program's entries for that country
# (tools/native/prepare_hud_region.py: TRAFFIC, REVERSE, and USA's mph), from a race traced with its EEPROM (the layer
# the tool checks the art against shows that country's) and the map traces, the same in all (docs/building.md).
$(COUNTRIES:%=$(EXPORT)/%/hud-trace/hud.trace): $(EXPORT)/%/hud-trace/hud.trace: $(EXPORT)/%/nvram/ioboard_eeprom.bin
	rm -rf $(dir $@)
	$(M2SEGMENT) $(M2IMAGES) 13300 $(M2COUNTRY) --inputs $(CURDIR)/$(DN)/recipes/inputs/inputs-finish-fast.txt \
	    --trace-hud $(CURDIR)/$(dir $@) 250 > $(EXPORT)/$*/hud-trace.log
# Its course maps: upstream's steps trace_hud2, trace_hud1 and trace_hud_lead (recipes/build_assets.sh).
HUD_MAPS := 2 1 -lead
HUD_RACE_2 := inputs-advanced-timeout.txt 8000
HUD_RACE_1 := inputs-expert-timeout.txt 9100
HUD_RACE_-lead := inputs-expert-finish.txt 13000
$(HUD_MAPS:%=$(EXPORT)/hud-trace%/hud.trace): $(EXPORT)/hud-trace%/hud.trace:
	rm -rf $(dir $@)
	$(M2SEGMENT) $(M2IMAGES) $(word 2,$(HUD_RACE_$*)) --inputs $(CURDIR)/$(DN)/recipes/inputs/$(word 1,$(HUD_RACE_$*)) \
	    --trace-hud $(CURDIR)/$(dir $@) 250 > /dev/null
HUD_MAP_TRACES := $(HUD_MAPS:%=$(EXPORT)/hud-trace%/hud.trace)
$(COUNTRIES:%=$(EXPORT)/%/hud/hud/hud.dp): $(EXPORT)/%/hud/hud/hud.dp: $(EXPORT)/%/hud-trace/hud.trace \
    tools/native/prepare_hud_region.py $(HUD_MAP_TRACES)
	rm -rf $(EXPORT)/$*/hud
	python3 -I tools/native/prepare_hud_region.py $(REGION_COUNTRY_$*) $(M2IMAGES) $(EXPORT)/$*/hud-trace $(EXPORT)/$*/hud \
	    --course-map 2 $(EXPORT)/hud-trace2 --course-map 1 $(EXPORT)/hud-trace1 --second-marker 1 $(EXPORT)/hud-trace-lead \
	    --first-bank 60 --max-banks 4 > $(EXPORT)/$*/hud.log
HUD_ART := $(EXPORT)/$(REGION)/hud
$(HUD_ART)/hud_data.h: $(HUD_ART)/hud/hud.dp
# The Japanese HUD's tables beside the other's (game/hud.c): its sprites, its sheets' sizes and palettes, where REVERSE
# goes. The rest of the header is the same.
$(BUILD_DIR)/game/gen/hud_data_jp.h: tools/native/hud_tables_jp.sed $(EXPORT)/JPN/hud/hud/hud.dp
	@mkdir -p $(dir $@)
	sed -n -f $< $(EXPORT)/JPN/hud/hud_data.h > $@
$(GAME_FS)/hud/hud.dp: $(HUD_ART)/hud/hud.dp $(REGION_STAMP)
	@mkdir -p $(GAME_FS)/hud
	cp $(HUD_ART)/hud/* $(GAME_FS)/hud/
$(GAME_FS)/jp/hud/hud.dp: $(EXPORT)/JPN/hud/hud/hud.dp
	@mkdir -p $(GAME_FS)/jp/hud
	cp $(EXPORT)/JPN/hud/hud/* $(GAME_FS)/jp/hud/
$(BUILD_DIR)/game.dfs: $(GAME_FS)/jp/hud/hud.dp
# The controls of a scripted race for the test switch script=1 (docs/building.md, Watch mode).
$(GAME_FS)/watch.scr: tools/native/race_script.py tools/native/watch_race.txt
	@mkdir -p $(dir $@)
	python3 -I $< tools/native/watch_race.txt 2584 $@
$(BUILD_DIR)/game.dfs: $(GAME_FS)/watch.scr
# The runtime test switches (game/testopt.h): every one off; tools/test_opts.py sets them in a built ROM.
$(GAME_FS)/test.opt:
	@mkdir -p $(GAME_FS)
	printf '%-255s\n' TESTOPT1 > $@
$(BUILD_DIR)/game.dfs: $(GAME_FS)/test.opt
$(BUILD_DIR)/game.dfs: $(GAME_FS)/cars.act $(GAME_FS)/drive.dnd $(GAME_FS)/course0.scn $(GAME_FS)/index.txt $(GAME_FS)/engine.eng $(GAME_FS)/rain.wav64 $(GAME_FS)/tornado.wav64 $(GAME_FS)/hud/hud.dp
GAME_GEN := $(BUILD_DIR)/game/gen
$(GAME_GEN)/player_wheels.h: tools/native/player_wheels.py
	@mkdir -p $(dir $@)
	python3 -I tools/native/player_wheels.py $(M2IMAGES)/program.bin $@
GAME_TABLES := $(NATIVE)/headers/name-layout/name_data.h $(NATIVE)/headers/attract-2d/attract_2d_data.h $(HUD_ART)/hud_data.h \
    $(GAME_GEN)/hud_data_jp.h $(GAME_GEN)/player_wheels.h
GAME_DECLARED := $(addprefix $(TABLES)/,$(notdir $(GAME_TABLES)))
$(GAME_DECLARED) $(TABLES)/game_tables.c &: tools/native/arcade_tables.py $(GAME_TABLES)
	python3 -I tools/native/arcade_tables.py $(TABLES) game_tables $(GAME_TABLES)
# Opponents far from the player (15 road profiles ahead, 5 behind) step fully one tick in 4 and coast between
# (patches/upstream/0006): a close approximation of the arcade, not bit-exact, so the race test (NATIVE_CFLAGS alone)
# keeps the exact path. FAR_OPPONENTS= restores the arcade's steps in the game.
FAR_OPPONENTS ?= -DNM_FAR_OPPONENT_PERIOD=4 -DNM_FAR_OPPONENT_BEHIND=5 -DNM_OPPONENT_TIERS_EXTERN -DNM_RACE_SOLO_EXTERN -DNM_RACE_PACE_EXTERN -DNM_RACE_DUO_EXTERN -DNM_RACE_UNSEEN_EXTERN
# The FPU's divide, square root and an interpolated sine instead of the arcade's 64 KiB tables (patch 0008): the game
# only, switched at run time (race_set_native_math); the race test keeps the tables.
NATIVE_MATH ?= -DNM_NATIVE_MATH
GAME_CFLAGS = -Isrc/render -Isrc/platform $(NATIVE_CFLAGS) -DGAME_COUNTRY=$(COUNTRY) $(FAR_OPPONENTS) $(NATIVE_MATH)
$(patsubst %,$(BUILD_DIR)/game/%.o,attract_layer race hud main select_screen): $(REGION_STAMP)
# The commit built, on the benchmark's screen (game/main.c recorder_draw): a photo says which ROM it is of.
BUILD_STAMP := $(BUILD_DIR)/commit.txt
COMMIT := $(shell git rev-parse --short=7 HEAD 2>/dev/null || echo unknown)
$(shell [ "$$(cat $(BUILD_STAMP) 2>/dev/null)" = "$(COMMIT)" ] || echo $(COMMIT) > $(BUILD_STAMP))
$(BUILD_DIR)/game/main.o: $(BUILD_STAMP)
$(BUILD_DIR)/game/main.o: CFLAGS += -DGAME_BUILD='"$(COMMIT)"'
$(BUILD_DIR)/game/%.o: CFLAGS += $(GAME_CFLAGS) $(GAMEFLAGS)
# The HUD small (plan row 73): nearly all of it runs once a frame or a tick, and at -O3 its drawing alone was 16 KiB of
# code, the whole instruction cache.
$(BUILD_DIR)/game/hud.o: SIZE_CFLAGS := -Os
$(BUILD_DIR)/game/%.o: CFLAGS += $(SIZE_CFLAGS) $(PROFILE_CFLAGS)
# The per-tick simulation at -O3 (game/race_sim.c, plan row 54: -Os was 12% slower on the console).
RACE_SIM_OBJS := $(BUILD_DIR)/game/race_sim_o3.o
$(RACE_SIM_OBJS): $(BUILD_DIR)/game/race_sim_%.o: game/race_sim.c $(REGION_STAMP)
	@mkdir -p $(dir $@)
	@echo "    [CC] $< (-O$(subst o,,$*))"
	$(CC) -c $(CFLAGS) -O$(subst o,,$*) -DRACE_SIM_NAME=race_sim_$* -o $@ $<
GAME_OBJS := $(BUILD_DIR)/game/race.o $(RACE_SIM_OBJS) $(BUILD_DIR)/game/sound.o $(BUILD_DIR)/game/room_reverb.o $(BUILD_DIR)/game/hud.o $(BUILD_DIR)/game/testopt.o \
    $(BUILD_DIR)/game/title_screen.o \
    $(BUILD_DIR)/game/screen2d.o $(BUILD_DIR)/game/select_screen.o $(BUILD_DIR)/game/results_screen.o \
    $(BUILD_DIR)/game/name_screen.o $(BUILD_DIR)/native/gameplay/name_scene.o $(BUILD_DIR)/game/save.o $(BUILD_DIR)/game/game_settings.o \
    $(BUILD_DIR)/game/quad3d.o $(BUILD_DIR)/game/attract_layer.o $(BUILD_DIR)/game/rumble.o $(BUILD_DIR)/game/reset.o $(BUILD_DIR)/game/controls.o $(BUILD_DIR)/game/resize.o $(BUILD_DIR)/game/sound_test.o \
    $(BUILD_DIR)/game/sampler.o
ifneq ($(PROFILE_DEFINE),)
GAME_OBJS += $(BUILD_DIR)/src/platform/profile_dump.o
$(BUILD_DIR)/src/platform/profile_dump.o $(BUILD_DIR)/game/main.o: CFLAGS += $(PROFILE_DEFINE)
endif
$(GAME_OBJS) $(BUILD_DIR)/game/main.o: $(PROFILE_STAMP) $(RACE_DECLARED) $(GAME_DECLARED)
# The order of the code in memory (plan row 131): tools/native/layout.txt's pieces first, one after another, in the
# linker's script. A piece that is not there any more is passed over.
LAYOUT := tools/native/layout.txt
ifneq ($(and $(filter use trace,$(PROFILE)),$(wildcard $(LAYOUT))),)
$(BUILD_DIR)/game.ld: $(LAYOUT) $(N64_LIBDIR)/n64.ld tools/native/profile.py $(PROFILE_STAMP)
	python3 tools/native/profile.py script $(LAYOUT) $(N64_LIBDIR)/n64.ld > $@
$(BUILD_DIR)/sloptona64.elf: $(BUILD_DIR)/game.ld
$(BUILD_DIR)/sloptona64.elf: N64_LDFLAGS := $(subst -Tn64.ld,-T$(BUILD_DIR)/game.ld,$(N64_LDFLAGS))
endif
GAME_TABLE_OBJS := $(TABLES)/race_tables.o $(TABLES)/game_tables.o
$(BUILD_DIR)/sloptona64.elf: $(BUILD_DIR)/game/main.o $(GAME_OBJS) $(RENDER_OBJS) \
    $(RACE_OBJS) $(GAME_TABLE_OBJS) $(BUILD_DIR)/src/platform/fpu_ieee.o $(BUILD_DIR)/libsoftfloat.a
sloptona64.z64: $(BUILD_DIR)/game.dfs
# The sampling profiler's function table (game/sampler.c): the ELF's functions by address, packed into the ROM.
$(BUILD_DIR)/%.elf.fns: $(BUILD_DIR)/%.elf
	$(N64_GCCPREFIX_TRIPLET)nm -n --defined-only $< | awk '$$2 ~ /^[tTW]$$/ { print $$1, $$3 }' > $@
sloptona64.z64: $(BUILD_DIR)/sloptona64.elf.fns
sloptona64.z64: N64_TOOLFILES += $(BUILD_DIR)/sloptona64.elf.fns
sloptona64-demo.z64: $(BUILD_DIR)/sloptona64-demo.elf.fns
sloptona64-demo.z64: N64_TOOLFILES += $(BUILD_DIR)/sloptona64-demo.elf.fns
sloptona64.z64: N64_ROM_TITLE = "Daytona USA 64"
sloptona64.z64: N64_ROM_SAVETYPE = eeprom16k
# No flash cart takes more than 64 MB.
fits = @test $$(stat -c %s $(1)) -le 67108864 || { echo "$(1) is over 64 MB: ask the author what goes (CLAUDE.md)"; exit 1; }
game: sloptona64.z64
	$(call fits,$<)
.PHONY: game
# The second version, with the Saturn's soundtrack beside the arcade's: the same program (its ELF is a copy) and the same
# files, plus saturn/ and its lines in index.txt; the program shows the SOUNDTRACK row when the folder is there. The music
# comes from a disc image (tools/saturn_disc.py: .cue and .bin, or .iso).
SATURN_DISC ?= $(HOME)/roms/saturn
SATURN_WAVS := build/romdata/saturn
SATURN_FS := $(BUILD_DIR)/saturn/filesystem
$(SATURN_WAVS)/s22.wav: tools/saturn_disc.py
	python3 -I tools/saturn_disc.py "$(SATURN_DISC)" $(SATURN_WAVS)
$(SATURN_FS)/index.txt: tools/saturn_assets.py $(SATURN_WAVS)/s22.wav $(GAME_FS)/index.txt
	@mkdir -p $(SATURN_FS)
	python3 -I tools/saturn_assets.py $(SATURN_WAVS) build/romdata/soundtest-work $(GAME_FS)/index.txt $(SATURN_FS)
$(BUILD_DIR)/game-saturn.dfs: $(BUILD_DIR)/game.dfs $(SATURN_FS)/index.txt
	rm -rf $(BUILD_DIR)/game/filesystem-saturn
	cp -al $(GAME_PACKED) $(BUILD_DIR)/game/filesystem-saturn
	cp -al --remove-destination $(SATURN_FS)/. $(BUILD_DIR)/game/filesystem-saturn/
	$(N64_MKDFS) $@ $(BUILD_DIR)/game/filesystem-saturn >/dev/null
$(BUILD_DIR)/sloptona64-saturn.elf: $(BUILD_DIR)/sloptona64.elf
	cp $< $@
sloptona64-saturn.z64: $(BUILD_DIR)/game-saturn.dfs $(BUILD_DIR)/sloptona64.elf.fns
sloptona64-saturn.z64: N64_TOOLFILES += $(BUILD_DIR)/sloptona64.elf.fns
sloptona64-saturn.z64: N64_ROM_TITLE = "Daytona USA 64"
sloptona64-saturn.z64: N64_ROM_SAVETYPE = eeprom16k
game-saturn: sloptona64-saturn.z64
	$(call fits,$<)
.PHONY: game-saturn
# The same driving itself (throttle held), for emulator runs without input.
$(BUILD_DIR)/game-demo/main.o: game/main.c
	@mkdir -p $(dir $@)
	$(CC) -c $(CFLAGS) $(GAME_CFLAGS) -DGAME_DEMO $(DEMOFLAGS) -o $@ $<
$(BUILD_DIR)/sloptona64-demo.elf: $(BUILD_DIR)/game-demo/main.o $(GAME_OBJS) $(RENDER_OBJS) \
    $(RACE_OBJS) $(GAME_TABLE_OBJS) $(BUILD_DIR)/src/platform/fpu_ieee.o $(BUILD_DIR)/libsoftfloat.a
sloptona64-demo.z64: $(BUILD_DIR)/game.dfs
sloptona64-demo.z64: N64_ROM_TITLE = "Daytona USA 64"
sloptona64-demo.z64: N64_ROM_SAVETYPE = eeprom16k
