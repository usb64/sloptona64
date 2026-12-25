# libdragon's converters (audioconv64, mkasset, mkdfs, n64tool, n64elfcompress) and tools/render_audio/engine_layers,
# as WebAssembly: ../wasm.sh.
TD ?= $(LIBDRAGON)/tools
RA := ../../tools/render_audio
UP ?= ../../build/builder/up
OUT ?= ../../build/builder/wasm
CF := -MMD $(OPT) -DMSYS2_RUNTIME_PACMAN_AGE=0 -DLIBDRAGON_VERSION_STR='"preview"' -I$(TD)/../include -I$(TD) -w $(EXTRA)
ASSET := assetcomp.o lz4_compress.o aplib_compress.o shrinkler_compress.o
TOOLS := audioconv64 mkasset mkdfs n64tool n64elfcompress ed64romconfig engine_layers
all: $(TOOLS:%=$(OUT)/%.js)
O := $(OUT)/n64
audioconv64_O := audioconv64 conv_wav64 conv_xm64 conv_ym64 conv_sf64 conv_mid64 libvadpcm libopus libsamplerate liblzh5 libxm libulc binout $(ASSET:.o=)
mkasset_O := mkasset $(ASSET:.o=)
mkdfs_O := mkdfs
n64tool_O := n64tool
ed64romconfig_O := ed64romconfig
n64elfcompress_O := n64elfcompress $(ASSET:.o=)
engine_layers_O := engine_layers native_sound_sequencer
vpath %.c $(TD) $(TD)/audioconv64 $(TD)/common $(TD)/mkasset $(TD)/mkdfs $(TD)/n64elfcompress
vpath %.cpp $(TD) $(TD)/audioconv64 $(TD)/common $(RA) $(UP)/src/runtime
$(O)/libvadpcm.o: CF += -I$(TD)/audioconv64/vadpcm -ffp-contract=off -fno-fast-math
$(O)/engine_layers.o $(O)/native_sound_sequencer.o: CF := -MMD $(OPT) -w -I$(UP)/src -I$(UP)/platform/dreamcast-native/include \
    -DM2_DAYTONA93_REVA_SOUND -DM2_DC_NATIVE_HOST -fno-fast-math -ffp-contract=off $(EXTRA)
$(O)/%.o: %.c
	@mkdir -p $(O)
	$(CC) -std=gnu11 $(CF) -c -o $@ $<
$(O)/%.o: %.cpp
	@mkdir -p $(O)
	$(CXX) -std=gnu++20 -Wno-c++11-narrowing -include stdlib.h $(CF) -c -o $@ $<
# (WebAssembly's assembler has no .incbin as incbin.h writes it.)
$(O)/n64elfcompress.o: $(TD)/n64elfcompress/n64elfcompress.c
	@mkdir -p $(O)
	sed -E 's|^INCBIN\((mips_decomp_l.), "(.*)"\);|static const unsigned char g_\1_data[] = {\n#embed <\2>\n}; static const unsigned g_\1_size = sizeof g_\1_data;|' $< > $(O)/n64elfcompress.c
	$(CC) -std=gnu2x $(CF) -I$(TD)/n64elfcompress --embed-dir=$(TD) -c -o $@ $(O)/n64elfcompress.c
.SECONDEXPANSION:
$(TOOLS:%=$(OUT)/%.js): $(OUT)/%.js: $$(addprefix $(O)/,$$(addsuffix .o,$$($$*_O)))
	$(CXX) $(OPT) $(subst @NAME@,$(basename $(@F)),$(LINK)) -o $@ $^
-include $(wildcard $(O)/*.d)
