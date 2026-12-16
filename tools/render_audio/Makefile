# Host build of render_audio against upstream's host build (python3
# scripts/recompile.py --set daytona93 in extern/daytona-arcade-recomp, with
# patches/upstream applied and -DM2_DAYTONA93_REVA_SOUND: see docs/building.md).
ROOT := ../..
UP := $(ROOT)/extern/daytona-arcade-recomp
UPBUILD ?= $(UP)/build
SND_GEN := $(UPBUILD)/gen/daytona93_snd/snd_gen.cpp
CXXFLAGS := -O2 -std=c++20 -fno-fast-math -ffp-contract=off -I$(UP)/src -I$(UP)/extern/ymfm/src \
            -I$(UP)/platform/dreamcast-native/include -DM2_DAYTONA93_REVA_SOUND
LIBS := $(UPBUILD)/libruntime.a $(UPBUILD)/libm68k.a $(UPBUILD)/libymfm.a $(UPBUILD)/libtrace.a \
        $(UPBUILD)/libi960.a $(UPBUILD)/librefcore.a $(UPBUILD)/libsoftfloat.a
render_audio: render_audio.o snd_gen.o multipcm_unclamped.o
	$(CXX) -o $@ $^ -Wl,--start-group $(LIBS) -Wl,--end-group -lpthread
# The MultiPCM without its 16-bit output clamp (MAME's put_int_clamp): the voices' sum clipped flat in the
# music (up to 0.15% of samples) and the announcer (up to 15%), heard as crackle. Linked ahead of libruntime.a,
# so the archive's own multipcm.o is not used; soundtest_assets.py limits the rare peaks above full scale.
multipcm_unclamped.cpp: $(UP)/src/runtime/multipcm.cpp
	sed 's/float(clamp16(smp\([lr]\)))/float(smp\1)/' $< > $@
	grep -q 'float(smpl) / 32768' $@
multipcm_unclamped.o: multipcm_unclamped.cpp
	$(CXX) $(CXXFLAGS) -I$(UP)/src/runtime -Wno-unused-function -c -o $@ $<
render_audio.o: render_audio.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<
snd_gen.o: $(SND_GEN)
	$(CXX) $(CXXFLAGS) -Wno-unused-label -c -o $@ $<
# engine_layers: the engine's layers and tables (game/sound.c) through upstream's sequencer alone.
engine_layers: engine_layers.o native_sound_sequencer.o
	$(CXX) -o $@ $^
engine_layers.o: engine_layers.cpp
	$(CXX) $(CXXFLAGS) -DM2_DC_NATIVE_HOST -c -o $@ $<
native_sound_sequencer.o: $(UP)/src/runtime/native_sound_sequencer.cpp
	$(CXX) $(CXXFLAGS) -DM2_DC_NATIVE_HOST -c -o $@ $<
clean:
	rm -f render_audio engine_layers *.o multipcm_unclamped.cpp
.PHONY: clean
