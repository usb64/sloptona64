// sndgen:: by interpretation: the sound board's 68000 program, decoded by upstream's src/m68k from the player's own ROM
// set (each address once) and run with the semantics of upstream's tools/m2sndrecomp (its emitter, here at run time).
#include "m68k/decode.h"
#include "runtime/snd_gen_support.h"

#include <memory>
#include <vector>

namespace sndgen {
namespace {

using m68k::Ea;
using m68k::Insn;
using m68k::Mode;
using m68k::Op;

struct Machine {
    snd::Cpu68k &c;
    snd::Sched &s;
    uint32_t *const D = c.d, *const A = c.a;

    uint32_t xreg(const Ea &e) const {
        const uint32_t r = e.xreg >= 8 ? A[e.xreg & 7] : D[e.xreg & 7];
        return e.xlong ? r : uint32_t(int32_t(int16_t(r)));
    }
    uint32_t addr(const Ea &e, unsigned size) {
        const unsigned step = (size == 1 && e.reg == 7) ? 2 : size;
        switch (e.mode) {
        case Mode::Ind: return A[e.reg];
        case Mode::PostInc: { const uint32_t t = A[e.reg]; A[e.reg] += step; return t; }
        case Mode::PreDec: return A[e.reg] -= step;
        case Mode::Disp: return A[e.reg] + uint32_t(e.disp);
        case Mode::Index: return A[e.reg] + uint32_t(e.disp) + xreg(e);
        case Mode::AbsW: case Mode::AbsL: case Mode::PcDisp: return e.addr;
        case Mode::PcIndex: return e.addr + xreg(e);
        default: c.fatal("not a memory operand");
        }
    }
    static uint32_t mask(unsigned size) { return size == 1 ? 0xffu : size == 2 ? 0xffffu : 0xffffffffu; }
    uint32_t rd(uint32_t a, unsigned size) { return size == 1 ? c.r8(a) : size == 2 ? c.r16(a) : c.r32(a); }
    void wr(uint32_t a, unsigned size, uint32_t v) { if (size == 1) c.w8(a, v); else if (size == 2) c.w16(a, v); else c.w32(a, v); }

    struct Operand { const Ea *e; unsigned size; uint32_t a; };
    Operand operand(const Ea &e, unsigned size) { return {&e, size, e.is_mem() ? addr(e, size) : 0}; }
    uint32_t value(const Operand &o) {
        switch (o.e->mode) {
        case Mode::Dn: return D[o.e->reg] & mask(o.size);
        case Mode::An: return A[o.e->reg] & mask(o.size);
        case Mode::Imm: return o.e->imm;
        default: return rd(o.a, o.size);
        }
    }
    void write(const Operand &o, uint32_t v) {
        switch (o.e->mode) {
        case Mode::Dn: D[o.e->reg] = (D[o.e->reg] & ~mask(o.size)) | (v & mask(o.size)); break;
        case Mode::An: A[o.e->reg] = v; break;
        default: wr(o.a, o.size, v);
        }
    }
    uint32_t sext(unsigned size, uint32_t v) { return size == 1 ? snd::sext<1>(v) : size == 2 ? snd::sext<2>(v) : v; }
#define SIZED(name, ...) (sz == 1 ? snd::name<1>(__VA_ARGS__) : sz == 2 ? snd::name<2>(__VA_ARGS__) : snd::name<4>(__VA_ARGS__))

    void step(const Insn &in) {
        const uint32_t next = in.addr + in.length;
        const unsigned sz = in.size;
        uint32_t to = next; // where control goes
        bool jumped = false; // c.pc already set
        auto binop = [&](auto fn) {
            const uint32_t sv = value(operand(in.src, sz));
            const Operand dst = operand(in.dst, sz);
            write(dst, fn(sv, value(dst)));
        };
        switch (in.op) {
        case Op::Move: { const uint32_t v = SIZED(logic, c, value(operand(in.src, sz))); write(operand(in.dst, sz), v); break; }
        case Op::Movea: { const uint32_t v = sext(sz, value(operand(in.src, sz))); A[in.dst.reg] = v; break; }
        case Op::Moveq: D[in.dst.reg] = snd::logic<4>(c, in.src.imm); break;
        case Op::Lea: { const uint32_t v = addr(in.src, 4); A[in.dst.reg] = v; break; }
        case Op::Pea: c.push32(addr(in.src, 4)); break;
        case Op::Clr: { const Operand dst = operand(in.dst, sz); write(dst, SIZED(logic, c, 0)); break; }
        case Op::Tst: { const uint32_t v = value(operand(in.src, sz)); (void)SIZED(logic, c, v); break; }
        case Op::Not: { const Operand dst = operand(in.dst, sz); const uint32_t v = value(dst); write(dst, SIZED(logic, c, ~v)); break; }
        case Op::Neg: { const Operand dst = operand(in.dst, sz); const uint32_t v = value(dst); write(dst, SIZED(neg, c, v)); break; }
        case Op::Negx: { const Operand dst = operand(in.dst, sz); const uint32_t v = value(dst); write(dst, SIZED(negx, c, v)); break; }
        case Op::Ext: {
            uint32_t &r = D[in.dst.reg];
            if (sz == 2) r = (r & 0xffff0000u) | snd::logic<2>(c, snd::sext<1>(r));
            else r = snd::logic<4>(c, snd::sext<2>(r));
            break;
        }
        case Op::Swap: { uint32_t &r = D[in.dst.reg]; r = snd::logic<4>(c, (r << 16) | (r >> 16)); break; }
        case Op::And: case Op::Andi: binop([&](uint32_t a, uint32_t b) { return SIZED(logic, c, a & b); }); break;
        case Op::Or: case Op::Ori: binop([&](uint32_t a, uint32_t b) { return SIZED(logic, c, a | b); }); break;
        case Op::Eor: case Op::Eori: binop([&](uint32_t a, uint32_t b) { return SIZED(logic, c, a ^ b); }); break;
        case Op::Add: case Op::Addi: binop([&](uint32_t a, uint32_t b) { return SIZED(add, c, a, b); }); break;
        case Op::Sub: case Op::Subi: binop([&](uint32_t a, uint32_t b) { return SIZED(sub, c, a, b); }); break;
        case Op::Addx: binop([&](uint32_t a, uint32_t b) { return SIZED(addx, c, a, b); }); break;
        case Op::Subx: binop([&](uint32_t a, uint32_t b) { return SIZED(subx, c, a, b); }); break;
        case Op::Addq: case Op::Subq:
            if (in.dst.mode == Mode::An) A[in.dst.reg] += in.op == Op::Addq ? in.src.imm : 0u - in.src.imm;
            else if (in.op == Op::Addq) binop([&](uint32_t a, uint32_t b) { return SIZED(add, c, a, b); });
            else binop([&](uint32_t a, uint32_t b) { return SIZED(sub, c, a, b); });
            break;
        case Op::Adda: { const uint32_t v = sext(sz, value(operand(in.src, sz))); A[in.dst.reg] += v; break; }
        case Op::Suba: { const uint32_t v = sext(sz, value(operand(in.src, sz))); A[in.dst.reg] -= v; break; }
        case Op::Cmp: case Op::Cmpi: case Op::Cmpm: {
            const uint32_t sv = value(operand(in.src, sz));
            const uint32_t dv = value(operand(in.dst, sz));
            SIZED(cmp, c, sv, dv);
            break;
        }
        case Op::Cmpa: { const uint32_t v = sext(sz, value(operand(in.src, sz))); snd::cmp<4>(c, v, A[in.dst.reg]); break; }
        case Op::Mulu: { const uint32_t v = value(operand(in.src, 2)); uint32_t &r = D[in.dst.reg]; r = snd::logic<4>(c, (r & 0xffffu) * v); break; }
        case Op::Muls: {
            const uint32_t v = value(operand(in.src, 2));
            uint32_t &r = D[in.dst.reg];
            r = snd::logic<4>(c, uint32_t(int32_t(int16_t(r)) * int32_t(int16_t(v))));
            break;
        }
        case Op::Divu: case Op::Divs: {
            const uint32_t dv = value(operand(in.src, 2));
            uint32_t &r = D[in.dst.reg];
            if (!dv) c.fatal("divide by zero");
            if (in.op == Op::Divu) {
                const uint32_t q = r / dv, m = r % dv;
                c.c = 0;
                if (q > 0xffffu) { c.v = 1; c.n = 1; } else { r = (m << 16) | q; snd::logic<2>(c, q); }
            } else {
                const int32_t n = int32_t(r), d = int16_t(dv);
                const int64_t q = int64_t(n) / d, m = int64_t(n) % d;
                c.c = 0;
                if (q > 32767 || q < -32768) { c.v = 1; c.n = 1; }
                else { r = (uint32_t(m) << 16) | (uint32_t(q) & 0xffffu); snd::logic<2>(c, uint32_t(q)); }
            }
            break;
        }
        case Op::Exg: {
            uint32_t &p = in.src.mode == Mode::Dn ? D[in.src.reg] : A[in.src.reg], &q = in.dst.mode == Mode::Dn ? D[in.dst.reg] : A[in.dst.reg];
            const uint32_t t = p; p = q; q = t;
            break;
        }
        case Op::Btst: case Op::Bchg: case Op::Bclr: case Op::Bset: {
            const bool reg = in.dst.mode == Mode::Dn;
            const uint32_t nb = (in.src.mode == Mode::Imm ? in.src.imm : D[in.src.reg]) & (reg ? 31u : 7u);
            const Operand dst = operand(in.dst, reg ? 4 : 1);
            const uint32_t v = value(dst);
            c.z = ((v >> nb) & 1) ? 0 : 1;
            if (in.op == Op::Bchg) write(dst, v ^ (1u << nb));
            if (in.op == Op::Bclr) write(dst, v & ~(1u << nb));
            if (in.op == Op::Bset) write(dst, v | (1u << nb));
            break;
        }
        case Op::Asl: case Op::Asr: case Op::Lsl: case Op::Lsr: case Op::Roxl: case Op::Roxr: case Op::Rol: case Op::Ror: {
            const bool mem = in.src.mode == Mode::None; // memory: a word, by one
            const unsigned n = mem ? 1 : in.src.mode == Mode::Imm ? in.src.imm : D[in.src.reg] & 63u;
            const Operand dst = operand(in.dst, mem ? 2 : sz);
            const uint32_t v = value(dst);
            uint32_t r;
            switch (in.op) {
            case Op::Asl: r = SIZED(asl, c, v, n); break;
            case Op::Asr: r = SIZED(asr, c, v, n); break;
            case Op::Lsl: r = SIZED(lsl, c, v, n); break;
            case Op::Lsr: r = SIZED(lsr, c, v, n); break;
            case Op::Roxl: r = SIZED(roxl, c, v, n); break;
            case Op::Roxr: r = SIZED(roxr, c, v, n); break;
            case Op::Rol: r = SIZED(rol, c, v, n); break;
            default: r = SIZED(ror, c, v, n); break;
            }
            write(dst, r);
            break;
        }
        case Op::Scc: { const Operand dst = operand(in.dst, 1); write(dst, snd::cond(c, in.cond) ? 0xffu : 0u); break; }
        case Op::Dbcc:
            if (!snd::cond(c, in.cond)) {
                uint32_t &r = D[in.dst.reg];
                const uint32_t w = (r - 1) & 0xffffu;
                r = (r & 0xffff0000u) | w;
                if (w != 0xffffu) to = in.target;
            }
            break;
        case Op::Bcc: if (snd::cond(c, in.cond)) to = in.target; break;
        case Op::Bra: to = in.target; break;
        case Op::Bsr: c.push32(next); to = in.target; break;
        case Op::Jmp: case Op::Jsr: {
            const uint32_t a = m68k::is_indirect(in) ? addr(in.src, 4) : in.src.addr;
            if (in.op == Op::Jsr) c.push32(next);
            to = a;
            break;
        }
        case Op::Rts: to = c.pop32(); break;
        case Op::Rtr: { const uint16_t cc = c.pop16(); to = c.pop32(); c.set_ccr(cc); break; }
        case Op::Rte: {
            if (!(c.sys & 0x2000)) c.fatal("privilege violation");
            const uint16_t sr = c.pop16();
            c.pc = c.pop32();
            jumped = true;
            c.set_sr(sr);
            s.poke();
            break;
        }
        case Op::MoveToSr: {
            if (!(c.sys & 0x2000)) c.fatal("privilege violation");
            c.set_sr(value(operand(in.src, 2)));
            s.poke();
            break;
        }
        case Op::MoveFromSr: { const Operand dst = operand(in.dst, 2); write(dst, c.sr()); break; }
        case Op::MoveToCcr: c.set_ccr(value(operand(in.src, 2)) & 0xffu); break;
        case Op::AndiSr: case Op::OriSr: case Op::EoriSr:
            if (!(c.sys & 0x2000)) c.fatal("privilege violation");
            c.set_sr(in.op == Op::AndiSr ? c.sr() & in.src.imm : in.op == Op::OriSr ? c.sr() | in.src.imm : c.sr() ^ in.src.imm);
            s.poke();
            break;
        case Op::AndiCcr: c.set_ccr((c.sr() & in.src.imm) & 0xffu); break;
        case Op::OriCcr: c.set_ccr((c.sr() | in.src.imm) & 0xffu); break;
        case Op::EoriCcr: c.set_ccr((c.sr() ^ in.src.imm) & 0xffu); break;
        case Op::Movem: {
            const unsigned n = sz;
            auto reg = [&](int i) -> uint32_t & { return i < 8 ? D[i] : A[i & 7]; };
            if (in.to_mem) {
                if (in.dst.mode == Mode::PreDec) { // mask bit 0 is A7; registers stored from A7 down
                    uint32_t a = A[in.dst.reg];
                    for (int bit = 0; bit < 16; ++bit)
                        if (in.mask & (1u << bit)) { a -= n; wr(a, n, reg(15 - bit)); }
                    A[in.dst.reg] = a;
                } else {
                    uint32_t a = addr(in.dst, n);
                    for (int i = 0; i < 16; ++i)
                        if (in.mask & (1u << i)) { wr(a, n, reg(i)); a += n; }
                }
            } else {
                const bool post = in.src.mode == Mode::PostInc;
                uint32_t a = post ? A[in.src.reg] : addr(in.src, n);
                for (int i = 0; i < 16; ++i)
                    if (in.mask & (1u << i)) { reg(i) = n == 2 ? snd::sext<2>(c.r16(a)) : c.r32(a); a += n; }
                if (post) A[in.src.reg] = a;
            }
            break;
        }
        case Op::Link: { uint32_t &r = A[in.dst.reg]; c.push32(r); r = A[7]; A[7] += in.data; break; }
        case Op::Unlk: { uint32_t &r = A[in.dst.reg]; A[7] = r; r = c.pop32(); break; }
        case Op::Nop: break;
        default: c.pc = in.addr; c.fatal("an instruction the player does not run: " + m68k::format_mame(in));
        }
        ++s.count;
        if (!jumped) c.pc = to;
    }
};

// The program's instructions, decoded when first reached. (One program a process: the ROM the board was made with.)
const Insn &insn(const snd::Cpu68k &c, uint32_t pc) {
    static std::vector<std::unique_ptr<Insn>> cache(0x40000 / 2 + 0x20000 / 2);
    const bool mirror = pc >= 0x80000;
    std::unique_ptr<Insn> &p = cache[(mirror ? pc - 0x80000 + 0x40000 : pc) / 2];
    if (!p) {
        p = std::make_unique<Insn>();
        const uint8_t *const rom = c.rom;
        const m68k::ReadWord read = [rom](uint32_t a) -> std::optional<uint16_t> {
            a &= 0xffffff;
            if (a >= 0x80000 && a < 0xa0000) a -= 0x60000;
            if (a + 1 >= 0x40000) return std::nullopt;
            return uint16_t(rom[a] << 8 | rom[a + 1]);
        };
        if (!m68k::decode(pc, read, *p)) c.fatal("an instruction outside the program");
    }
    return *p;
}

} // namespace

bool has_code(uint32_t a) { return !(a & 1) && (a < 0x40000 || (a >= 0x80000 && a < 0xa0000)); }
uint64_t native_instructions() { return 0; }

void run(Env &e) {
    Machine m{e.c, e.s};
    if (e.s.finished()) return;
    for (;;) {
        if (e.s.boundary()) {
            if (e.s.finished()) return;
        } else m.step(insn(e.c, e.c.pc));
        if (!has_code(e.c.pc)) return;
    }
}

} // namespace sndgen
