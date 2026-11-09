# Host build of the MultiPCM engine check (see mpcm_check.cpp). Needs only a
# C/C++ compiler: upstream's MultiPCM is compiled from the submodule.
ROOT := ../..
UPSTREAM := $(ROOT)/extern/daytona-arcade-recomp
FLAGS := -O2 -g -Wall -Wextra -fno-fast-math -ffp-contract=off
mpcm_check: mpcm_check.cpp $(ROOT)/src/audio/mpcm.c $(ROOT)/src/audio/mpcm.h $(UPSTREAM)/src/runtime/multipcm.cpp
	$(CC) $(FLAGS) -std=c11 -c -I$(ROOT)/src/audio -o mpcm.o $(ROOT)/src/audio/mpcm.c
	$(CXX) $(FLAGS) -std=c++20 -I$(UPSTREAM)/src -I$(ROOT)/src/audio -o $@ mpcm_check.cpp \
	  $(UPSTREAM)/src/runtime/multipcm.cpp mpcm.o -lm
	rm -f mpcm.o
clean:
	rm -f mpcm_check mpcm.o
.PHONY: clean
