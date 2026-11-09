/* IEEE-754 results with x86-SSE semantics on the VR4300: see fpu_ieee.h.
 *
 * This file must not contain floating-point code of its own: the handler runs
 * with the interrupted program's values live in the FPU registers, and only
 * reload_fprs() writes them. SoftFloat works on integer representations.
 * tools/check_fpu_ieee_object.sh checks the object for FPU instructions. */
#include <libdragon.h>
#include <stddef.h>
#include <string.h>
#include "softfloat.h"
#include "fpu_ieee.h"

#define CAUSE_BD          0x80000000u
#define FCR31_RM          0x00000003u
#define FCR31_CAUSE       0x0003f000u
#define FCR31_FLAGS       0x0000007cu
#define FCR31_COND        0x00800000u
#define FCR31_FS          0x01000000u
#define FCR31_ENABLES     0x00000f80u

enum { FMT_S = 16, FMT_D = 17, FMT_W = 20, FMT_L = 21 };

static exception_handler_t previous_handler;
static fpu_ieee_stats_t stats;

fpu_ieee_stats_t fpu_ieee_stats(void) { return stats; }

static uint32_t fetch(uint32_t address) { return *(volatile const uint32_t *)(uintptr_t)address; }

static uint_fast8_t rounding(uint32_t fcr31) {
    switch (fcr31 & FCR31_RM) {
    case 0: return softfloat_round_near_even;
    case 1: return softfloat_round_minMag;
    case 2: return softfloat_round_max;
    default: return softfloat_round_min;
    }
}

static int f32_nan(uint32_t v) { return (v & 0x7fffffffu) > 0x7f800000u; }
static int f64_nan(uint64_t v) { return (v & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }

/* The FPU part of one COP1 instruction. Writes the destination register (or
 * the condition bit) into the register block; returns 0 for anything that is
 * not an arithmetic, conversion or compare instruction this emulates. */
static int emulate(reg_block_t *r, uint32_t insn, uint32_t *fcr31) {
    if ((insn >> 26) != 0x11) return 0;
    const unsigned fmt = (insn >> 21) & 31, ft = (insn >> 16) & 31, fs = (insn >> 11) & 31,
                   fd = (insn >> 6) & 31, funct = insn & 63;
    const uint64_t a = r->fpr[fs], b = r->fpr[ft];
    const uint_fast8_t rm = rounding(*fcr31);
    softfloat_roundingMode = rm;
    softfloat_exceptionFlags = 0;
    /* reg_block_t is a packed struct: write the destination through a copy. */
    uint64_t out = r->fpr[fd];
#define SET32(v) (out = (out & 0xffffffff00000000ull) | (uint32_t)(v), r->fpr[fd] = out)
#define SET64(v) (out = (uint64_t)(v), r->fpr[fd] = out)
    if (fmt == FMT_S) {
        const float32_t x = { (uint32_t)a }, y = { (uint32_t)b };
        switch (funct) {
        case 0x00: SET32(f32_add(x, y).v); return 1;
        case 0x01: SET32(f32_sub(x, y).v); return 1;
        case 0x02: SET32(f32_mul(x, y).v); return 1;
        case 0x03: SET32(f32_div(x, y).v); return 1;
        case 0x04: SET32(f32_sqrt(x).v); return 1;
        /* abs, mov and neg are bit operations on x86 (andps/movaps/xorps). */
        case 0x05: SET32(x.v & 0x7fffffffu); return 1;
        case 0x06: SET32(x.v); return 1;
        case 0x07: SET32(x.v ^ 0x80000000u); return 1;
        case 0x08: SET64((uint64_t)f32_to_i64(x, softfloat_round_near_even, false)); return 1;
        case 0x09: SET64((uint64_t)f32_to_i64(x, softfloat_round_minMag, false)); return 1;
        case 0x0a: SET64((uint64_t)f32_to_i64(x, softfloat_round_max, false)); return 1;
        case 0x0b: SET64((uint64_t)f32_to_i64(x, softfloat_round_min, false)); return 1;
        case 0x0c: SET32((uint32_t)f32_to_i32(x, softfloat_round_near_even, false)); return 1;
        case 0x0d: SET32((uint32_t)f32_to_i32(x, softfloat_round_minMag, false)); return 1;
        case 0x0e: SET32((uint32_t)f32_to_i32(x, softfloat_round_max, false)); return 1;
        case 0x0f: SET32((uint32_t)f32_to_i32(x, softfloat_round_min, false)); return 1;
        case 0x21: SET64(f32_to_f64(x).v); return 1;
        case 0x24: SET32((uint32_t)f32_to_i32(x, rm, false)); return 1;
        case 0x25: SET64((uint64_t)f32_to_i64(x, rm, false)); return 1;
        default:
            if (funct >= 0x30) {
                const int unordered = f32_nan(x.v) || f32_nan(y.v);
                const int cond = ((funct & 1) && unordered) || ((funct & 2) && f32_eq(x, y)) ||
                                 ((funct & 4) && f32_lt(x, y));
                *fcr31 = cond ? (*fcr31 | FCR31_COND) : (*fcr31 & ~FCR31_COND);
                return 1;
            }
            return 0;
        }
    }
    if (fmt == FMT_D) {
        const float64_t x = { a }, y = { b };
        switch (funct) {
        case 0x00: SET64(f64_add(x, y).v); return 1;
        case 0x01: SET64(f64_sub(x, y).v); return 1;
        case 0x02: SET64(f64_mul(x, y).v); return 1;
        case 0x03: SET64(f64_div(x, y).v); return 1;
        case 0x04: SET64(f64_sqrt(x).v); return 1;
        case 0x05: SET64(x.v & 0x7fffffffffffffffull); return 1;
        case 0x06: SET64(x.v); return 1;
        case 0x07: SET64(x.v ^ 0x8000000000000000ull); return 1;
        case 0x08: SET64((uint64_t)f64_to_i64(x, softfloat_round_near_even, false)); return 1;
        case 0x09: SET64((uint64_t)f64_to_i64(x, softfloat_round_minMag, false)); return 1;
        case 0x0a: SET64((uint64_t)f64_to_i64(x, softfloat_round_max, false)); return 1;
        case 0x0b: SET64((uint64_t)f64_to_i64(x, softfloat_round_min, false)); return 1;
        case 0x0c: SET32((uint32_t)f64_to_i32(x, softfloat_round_near_even, false)); return 1;
        case 0x0d: SET32((uint32_t)f64_to_i32(x, softfloat_round_minMag, false)); return 1;
        case 0x0e: SET32((uint32_t)f64_to_i32(x, softfloat_round_max, false)); return 1;
        case 0x0f: SET32((uint32_t)f64_to_i32(x, softfloat_round_min, false)); return 1;
        case 0x20: SET32(f64_to_f32(x).v); return 1;
        case 0x24: SET32((uint32_t)f64_to_i32(x, rm, false)); return 1;
        case 0x25: SET64((uint64_t)f64_to_i64(x, rm, false)); return 1;
        default:
            if (funct >= 0x30) {
                const int unordered = f64_nan(x.v) || f64_nan(y.v);
                const int cond = ((funct & 1) && unordered) || ((funct & 2) && f64_eq(x, y)) ||
                                 ((funct & 4) && f64_lt(x, y));
                *fcr31 = cond ? (*fcr31 | FCR31_COND) : (*fcr31 & ~FCR31_COND);
                return 1;
            }
            return 0;
        }
    }
    if (fmt == FMT_W) {
        const int32_t x = (int32_t)(uint32_t)a;
        if (funct == 0x20) { SET32(i32_to_f32(x).v); return 1; }
        if (funct == 0x21) { SET64(i32_to_f64(x).v); return 1; }
        return 0;
    }
    if (fmt == FMT_L) {
        const int64_t x = (int64_t)a;
        if (funct == 0x20) { SET32(i64_to_f32(x).v); return 1; }
        if (funct == 0x21) { SET64(i64_to_f64(x).v); return 1; }
        return 0;
    }
#undef SET32
#undef SET64
    return 0;
}

/* Where execution continues after the instruction in the delay slot of the
 * branch at pc, and the link register the branch writes (0: none). Returns 0
 * for an instruction that is not a branch this knows. Nothing is written. */
static int branch(const reg_block_t *r, uint32_t pc, uint32_t fcr31, uint32_t *next, unsigned *link) {
    const uint32_t insn = fetch(pc);
    const unsigned op = insn >> 26, rs = (insn >> 21) & 31, rt = (insn >> 16) & 31, rd = (insn >> 11) & 31;
    const int64_t vs = (int64_t)r->gpr[rs], vt = (int64_t)r->gpr[rt];
    const uint32_t relative = pc + 4 + ((uint32_t)(int32_t)(int16_t)(insn & 0xffffu) << 2);
    int taken;
    *link = 0;
    switch (op) {
    case 0x00:
        if ((insn & 63) == 0x08) { *next = (uint32_t)vs; return 1; }           /* jr */
        if ((insn & 63) == 0x09) { *next = (uint32_t)vs; *link = rd; return 1; } /* jalr */
        return 0;
    case 0x01:
        switch (rt) {
        case 0x00: case 0x02: taken = vs < 0; break;                         /* bltz, bltzl */
        case 0x01: case 0x03: taken = vs >= 0; break;                        /* bgez, bgezl */
        case 0x10: case 0x12: taken = vs < 0; *link = 31; break;             /* bltzal(l) */
        case 0x11: case 0x13: taken = vs >= 0; *link = 31; break;            /* bgezal(l) */
        default: return 0;
        }
        break;
    case 0x02: case 0x03:                                                    /* j, jal */
        *next = ((pc + 4) & 0xf0000000u) | ((insn & 0x03ffffffu) << 2);
        if (op == 0x03) *link = 31;
        return 1;
    case 0x04: case 0x14: taken = vs == vt; break;                           /* beq(l) */
    case 0x05: case 0x15: taken = vs != vt; break;                           /* bne(l) */
    case 0x06: case 0x16: taken = vs <= 0; break;                            /* blez(l) */
    case 0x07: case 0x17: taken = vs > 0; break;                             /* bgtz(l) */
    case 0x11:
        if (rs != 0x08) return 0;                                            /* bc1f/t(l) */
        taken = ((fcr31 & FCR31_COND) != 0) == (rt & 1);
        break;
    default: return 0;
    }
    *next = taken ? relative : pc + 8;
    return 1;
}

/* libdragon's critical-exception path restores FCR31, the GPRs and EPC from
 * the frame on return, but not the FPU data registers: write them back here,
 * last thing before returning. */
static void __attribute__((noinline)) reload_fprs(const uint64_t *f) {
    __asm__ volatile(
        "ldc1 $f0,0(%0)\n\t"   "ldc1 $f1,8(%0)\n\t"   "ldc1 $f2,16(%0)\n\t"  "ldc1 $f3,24(%0)\n\t"
        "ldc1 $f4,32(%0)\n\t"  "ldc1 $f5,40(%0)\n\t"  "ldc1 $f6,48(%0)\n\t"  "ldc1 $f7,56(%0)\n\t"
        "ldc1 $f8,64(%0)\n\t"  "ldc1 $f9,72(%0)\n\t"  "ldc1 $f10,80(%0)\n\t" "ldc1 $f11,88(%0)\n\t"
        "ldc1 $f12,96(%0)\n\t" "ldc1 $f13,104(%0)\n\t" "ldc1 $f14,112(%0)\n\t" "ldc1 $f15,120(%0)\n\t"
        "ldc1 $f16,128(%0)\n\t" "ldc1 $f17,136(%0)\n\t" "ldc1 $f18,144(%0)\n\t" "ldc1 $f19,152(%0)\n\t"
        "ldc1 $f20,160(%0)\n\t" "ldc1 $f21,168(%0)\n\t" "ldc1 $f22,176(%0)\n\t" "ldc1 $f23,184(%0)\n\t"
        "ldc1 $f24,192(%0)\n\t" "ldc1 $f25,200(%0)\n\t" "ldc1 $f26,208(%0)\n\t" "ldc1 $f27,216(%0)\n\t"
        "ldc1 $f28,224(%0)\n\t" "ldc1 $f29,232(%0)\n\t" "ldc1 $f30,240(%0)\n\t" "ldc1 $f31,248(%0)\n\t"
        :: "r"(f) : "memory");
}

static void handler(exception_t *ex) {
    reg_block_t *r = ex->regs;
    if (ex->code == EXCEPTION_CODE_FLOATING_POINT) {
        const int delay = (r->cr & CAUSE_BD) != 0;
        const uint32_t pc = r->epc, fcr31_before = r->fc31;
        uint32_t next = pc + 4, fcr31 = fcr31_before;
        unsigned link = 0;
        if ((!delay || branch(r, pc, fcr31_before, &next, &link)) &&
            emulate(r, fetch(delay ? pc + 4 : pc), &fcr31)) {
            if (link) r->gpr[link] = (uint64_t)(int64_t)(int32_t)(pc + 8);
            r->fc31 = fcr31 & ~FCR31_CAUSE;
            r->epc = next;
            ++stats.emulated;
            stats.delay_slot += (uint32_t)delay;
            /* The frame is 8-byte aligned on the exception stack (inthandler.S), so
             * its FPR array is too, as ldc1 requires. */
            reload_fprs((const uint64_t *)((uintptr_t)r + offsetof(reg_block_t, fpr)));
            return;
        }
    }
    if (ex->code == EXCEPTION_CODE_FLOATING_POINT) ++stats.unhandled;
    previous_handler(ex);
}

void fpu_ieee_init(void) {
    uint32_t fcr31 = C1_FCR31();
    fcr31 &= ~(FCR31_FS | FCR31_ENABLES | FCR31_CAUSE | FCR31_FLAGS | FCR31_RM);
    fcr31 |= C1_ENABLE_INVALID_OP;  /* x86 results for invalid operations and MIPS-signalling NaNs */
    softfloat_detectTininess = softfloat_tininess_afterRounding;  /* as SSE */
    previous_handler = register_exception_handler(handler);
    C1_WRITE_FCR31(fcr31);
}
