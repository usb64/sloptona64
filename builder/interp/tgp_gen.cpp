// rt::tgpgen by interpretation: runs the TGP program the game uploads, one word at a time, with the semantics of
// upstream's tools/m2tgprecomp (its decode(), here at run time). Holds nothing of the game's program: the words come
// from the player's own ROM set.
#include "tgp_rt.h"

namespace rt::tgpgen {

const uint32_t program_crc32 = 0xd6d611ddu; // (upstream's rom_import.cpp, kTgpCrc)
const uint32_t program_words = 2024;

namespace {
inline bool is_rep(uint32_t o) { return (o >> 26) == 0x0f && ((o >> 17) & 7) == 2; }
}

void run(Tgp &base, uint64_t budget) {
    TgpRt &t = static_cast<TgpRt &>(base);
    uint32_t pc = t.pc;
    uint64_t count = t.count;
#define STALL(reg) \
    if (((reg) & 0x3f) == 0x21 && t.stall) { t.stall = false; t.pc = uint16_t(pc); t.count = count; return; }
#define UNKNOWN() t.fatal(uint16_t(pc), "word is not an instruction MAME implements")
    for (;;) {
        if (count >= budget) { t.pc = uint16_t(pc); t.count = count; return; }
        if (pc >= program_words) t.fatal(uint16_t(pc), "control outside the program");
        const uint32_t o = t.prog[pc], type = o >> 26;
        uint32_t next = pc + 1;
        switch (type) {
        case 0x00: case 0x07: {
            const uint32_t r1 = o & 0x1ff, r2 = (o >> 9) & 0x1ff, alu = (o >> 21) & 0x1f, op = (o >> 18) & 7;
            if (!Tgp::alu_known(alu)) UNKNOWN();
            t.alu_pre(alu);
            if (type == 0x00) { // lab
                uint32_t v1, v2;
                if (op == 0 || op == 1) { v1 = t.data_r(t.ea_pre_0(r1)); v2 = t.io_r(t.ea_pre_1(r2)); }
                else if (op == 3) { v1 = t.data_r(t.ea_pre_0(r1)); v2 = t.data_r(uint16_t(t.ea_pre_1(r2) + 0x200)); }
                else if (op == 4) { v1 = t.data_r(uint16_t(t.ea_pre_0(r1) + 0x200)); v2 = t.data_r(t.ea_pre_1(r2)); }
                else UNKNOWN();
                t.ea_post_0(r1); t.ea_post_1(r2);
                t.a = v1; t.b = v2;
                t.alu_post_1(alu); t.alu_post_2(alu);
                break;
            }
            uint32_t v;
            switch (op) {
            case 0: case 1:
                v = t.data_r(t.ea_pre_0(r1)); t.ea_post_0(r1); t.alu_post_1(alu); t.write_mem_io_1(r2, v); break;
            case 2: v = t.io_r(t.ea_pre_0(r1)); t.ea_post_0(r1); t.alu_post_1(alu); t.write_mem_internal_1(r2, v, false); break;
            case 3: v = t.data_r(t.ea_pre_0(r1)); t.ea_post_0(r1); t.alu_post_1(alu); t.write_mem_internal_1(r2, v, true); break;
            case 4:
                v = t.data_r(uint16_t(t.ea_pre_0(r1) + 0x200)); t.ea_post_0(r1); t.alu_post_1(alu);
                t.write_mem_internal_1(r2, v, false);
                break;
            case 5: v = t.prog_r(t.ea_pre_0(r1)); t.ea_post_0(r1); t.alu_post_1(alu); t.write_mem_internal_1(r2, v, false); break;
            case 7:
                switch (r2 >> 6) {
                case 0: v = t.read_reg(r2); STALL(r2) t.alu_post_1(alu); t.write_mem_internal_1(r1, v, false); break;
                case 1: v = t.read_reg(r2); STALL(r2) t.alu_post_1(alu); t.write_mem_io_1(r1, v); break;
                case 2:
                    v = t.data_r(uint16_t(t.ea_pre_1(r1) + 0x200)); t.ea_post_1(r1); t.alu_post_1(alu); t.write_reg(r2, v);
                    break;
                case 3: v = t.data_r(t.ea_pre_1(r1)); t.ea_post_1(r1); t.alu_post_1(alu); t.write_reg(r2, v); break;
                case 4: v = t.io_r(t.ea_pre_1(r1)); t.ea_post_1(r1); t.alu_post_1(alu); t.write_reg(r2, v); break;
                case 5: v = t.prog_r(t.ea_pre_0(r1)); t.ea_post_0(r1); t.alu_post_1(alu); t.write_reg(r2, v); break;
                case 6: v = t.read_reg(r1); STALL(r1) t.alu_post_1(alu); t.write_reg(r2, v); break;
                default: UNKNOWN();
                }
                break;
            default: UNKNOWN();
            }
            t.alu_post_2(alu);
            break;
        }
        case 0x0d:
            if (((o >> 17) & 7) != 5) UNKNOWN();
            t.m = uint16_t(o); // stmh
            break;
        case 0x0e: {
            const uint32_t s = Tgp::sext24(o);
            switch ((o >> 24) & 3) {
            case 0: t.p = (t.p & 0xff000000u) | (o & 0xffffff); break; // lipl
            case 1: t.a = s; break;
            case 2: t.b = s; break;
            case 3: t.d = s; break;
            }
            break;
        }
        case 0x0f: {
            const uint32_t alu = (o >> 20) & 0x1f;
            if (!Tgp::alu_known(alu)) UNKNOWN();
            t.alu_pre(alu);
            switch ((o >> 17) & 7) {
            case 0: // clr0
                if (o & 0x0004) t.a = 0;
                if (o & 0x0008) t.b = 0;
                if (o & 0x0010) t.d = 0;
                t.alu_post_1(alu);
                break;
            case 1: case 3: t.alu_post_1(alu); break; // clr1, set: MAME does nothing (flag mapping unknown)
            case 2: // rep: no ALU post
                if (o & 0x8000) { const uint8_t n = uint8_t(t.read_reg(o & 0x3f)); STALL(o) t.r = n; }
                else t.r = uint8_t(o);
                break;
            default: UNKNOWN();
            }
            break;
        }
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
        case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: // ldi
            t.write_reg((o >> 24) & 0x3f, Tgp::sext24(o));
            break;
        case 0x2f: case 0x3f: {
            const uint32_t cond = (o >> 20) & 0x1f, sub = (o >> 17) & 7, ea = o & 0x1ff;
            if (!Tgp::cond_known(cond)) UNKNOWN();
            const bool c = t.cond(cond) != bool(o & 0x40000000);
            switch (sub) {
            case 0: if (c) next = o & 0xffff; break;
            case 2: if (c) { t.pc = uint16_t(pc + 1); t.pcs_push(); next = o & 0xffff; } break;
            case 1: case 3:
                if (c) {
                    uint32_t v;
                    if (o & 0x4000) { v = t.read_reg(o & 0x3f); STALL(o) }
                    else { v = t.data_r(t.ea_pre_0(ea)); t.ea_post_0(ea); }
                    if (sub == 3) { t.pc = uint16_t(pc + 1); t.pcs_push(); }
                    next = uint16_t(v);
                }
                break;
            case 5: if (c) { t.pcs_pop(); next = t.pc; } break; // rtif
            case 6: // ldif
                if (c) { const uint32_t v = t.data_r(t.ea_pre_0(ea)); t.ea_post_0(ea); t.write_reg((o >> 9) & 0x3f, v); }
                break;
            default: UNKNOWN();
            }
            if (sub < 2) t.count_down(cond);
            break;
        }
        default: UNKNOWN();
        }
        ++count;
        if (t.r != 1 && pc && is_rep(t.prog[pc - 1])) { t.r--; continue; } // the instruction a rep repeats
        pc = next;
    }
}

} // namespace rt::tgpgen
