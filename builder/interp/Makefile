# The converters that play the arcade's program, built with interpreters in place of the code recompiled from the ROM
# set (interp/*.cpp), so that nothing here holds anything of the game. Two builds from one list:
#   make OUT=../../build/builder/native            (the host's compiler: the check against the exports)
#   make OUT=... CXX=em++ CC=emcc EXE=.mjs ...     (../wasm.mk)
UP ?= ../../build/builder/up
DN := $(UP)/platform/dreamcast-native
OUT ?= ../../build/builder/native
EXE ?=
OPT ?= -O2
CXX ?= g++
CC ?= gcc
FP := -fno-fast-math -ffp-contract=off
# (no ThreadLocal needed: one thread)
SF_DEFS := -DSOFTFLOAT_FAST_INT64 -DLITTLEENDIAN=1 -DTHREAD_LOCAL=
INC := -I$(OUT) -I. -I$(UP)/src -I$(DN)/include -I$(UP)/extern/ymfm/src -I$(UP)/extern/softfloat/source/include -I$(UP)/src/runtime
COMMON := -MMD $(OPT) $(FP) $(SF_DEFS) $(INC) -DM2_ROMSET='"daytona93"' -DM2_DAYTONA93_REVA_SOUND $(EXTRA)
CXXFLAGS := $(COMMON) -std=c++20 -w -D_Static_assert=static_assert
CFLAGS := $(COMMON) -std=gnu11 -w
RUNTIME := cpu tgp m2_tgp_board geo raster video m2_board zip rom_import archive m2_replay_bus lockstep \
           enhance comm_board snd_cpu multipcm sound_board
SF := $(shell sed -n 's|.*{SOFTFLOAT_DIR}/source/\(.*\)\.c$$|\1|p' $(UP)/cmake/softfloat_sources.cmake)
# m2segment: the runtime with its host hooks, the sound board stubbed as upstream does.
HOST := $(addprefix $(OUT)/host/,$(RUNTIME:=.o) game_loop.o i960_ref.o trace.o isa.o decode.o reach.o fp.o i960_gen.o \
        tgp_gen.o m2segment.o no_sound.o drive.o contact.o path.o road.o expert_actors.o \
        ymfm_opn.o ymfm_adpcm.o ymfm_ssg.o)
SFO := $(addprefix $(OUT)/sf/,$(SF:=.o))
all: $(OUT)/m2segment$(EXE) $(OUT)/render_audio$(EXE)
$(OUT)/tgp_rt.h: make_tgp_rt.py $(UP)/src/runtime/tgp.h
	@mkdir -p $(OUT)/host $(OUT)/snd $(dir $(SFO))
	python3 $^ $@
$(OUT)/game_loop.cpp: $(UP)/src/runtime/game_loop.cpp
	@mkdir -p $(OUT)
	sed -e 's/std::make_unique<Cpu>/std::make_unique<I960Ref>/' -e '1i #include "refcore/i960_ref.h"' $< > $@
	grep -q 'make_unique<I960Ref>' $@
vpath %.cpp $(UP)/extern/ymfm/src $(UP)/src/runtime $(UP)/src/refcore $(UP)/src/trace $(UP)/src/i960 $(DN)/tools .
vpath %.c $(DN)/code
$(OUT)/host/%.o: %.cpp | $(OUT)/tgp_rt.h
	$(CXX) $(CXXFLAGS) -DM2_DC_NATIVE_HOST -c -o $@ $<
$(OUT)/host/game_loop.o: $(OUT)/game_loop.cpp | $(OUT)/tgp_rt.h
	$(CXX) $(CXXFLAGS) -DM2_DC_NATIVE_HOST -c -o $@ $<
$(OUT)/host/%.o: %.c | $(OUT)/tgp_rt.h
	$(CC) $(CFLAGS) -DM2_DC_NATIVE_HOST -c -o $@ $<
$(OUT)/sf/%.o: $(UP)/extern/softfloat/source/%.c | $(OUT)/tgp_rt.h
	$(CC) $(CFLAGS) -I$(UP)/cmake/softfloat-portable -I$(UP)/extern/softfloat/source/8086-SSE \
	  -DSOFTFLOAT_ROUND_ODD -DSOFTFLOAT_FAST_DIV32TO16 -DSOFTFLOAT_FAST_DIV64TO32 -c -o $@ $<
$(OUT)/m2segment$(EXE): $(HOST) $(SFO)
	$(CXX) $(OPT) $(subst @NAME@,$(basename $(@F)),$(LINK)) -o $@ $^
# render_audio: the sound board alone (the MultiPCM without its clamp: tools/render_audio/Makefile).
SND := $(addprefix $(OUT)/snd/,snd_cpu.o sound_board.o cpu.o snd_gen.o multipcm_unclamped.o render_audio.o \
       ymfm_opn.o ymfm_adpcm.o ymfm_ssg.o m68k_decode.o)
$(OUT)/snd/multipcm_unclamped.cpp: $(UP)/src/runtime/multipcm.cpp | $(OUT)/tgp_rt.h
	sed 's/float(clamp16(smp\([lr]\)))/float(smp\1)/' $< > $@
	grep -q 'float(smpl) / 32768' $@
$(OUT)/snd/%.o: $(OUT)/snd/%.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/snd/m68k_decode.o: $(UP)/src/m68k/decode.cpp | $(OUT)/tgp_rt.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<
# (its sound's room set aside at once: growing it copies hundreds of megabytes)
$(OUT)/snd/render_audio.cpp: ../../tools/render_audio/render_audio.cpp | $(OUT)/tgp_rt.h
	sed 's|^        // A piece that ends: render until 3 s.*|        if (m.loops) audio.reserve(size_t((max_seconds + 1) * rate * 2));|' $< > $@
	grep -q audio.reserve $@
$(OUT)/snd/%.o: $(UP)/extern/ymfm/src/%.cpp | $(OUT)/tgp_rt.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/snd/%.o: %.cpp | $(OUT)/tgp_rt.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/render_audio$(EXE): $(SND)
	$(CXX) $(OPT) $(subst @NAME@,$(basename $(@F)),$(LINK)) -o $@ $^
-include $(wildcard $(OUT)/host/*.d $(OUT)/snd/*.d $(OUT)/sf/*.d)
