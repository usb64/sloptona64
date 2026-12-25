// gen:: by interpretation: the i960 program runs in upstream's transplant of MAME's interpreter (src/refcore, BSD-3),
// an instruction at a time from the player's own ROM set, with m2recomp's order of events: the boundary check before
// each instruction, the count after it.
#include "refcore/i960_ref.h"
#include "runtime/gen_support.h"

namespace gen {

bool has_code(uint32_t a) { return !(a & 3); } // (elsewhere the board refuses the fetch)
uint64_t native_instructions() { return 0; }

void run(Env &e) {
    rt::I960Ref &c = static_cast<rt::I960Ref &>(e.c); // (GameLoop makes one: the build's copy of game_loop.cpp)
    rt::Lockstep &ls = e.ls;
    if (ls.finished()) return;
    for (;;) {
        if (ls.boundary()) {
            if (ls.finished()) return;
            continue;
        }
        c.execute_one();
        ++ls.count;
    }
}

} // namespace gen
