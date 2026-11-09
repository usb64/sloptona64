/* Runs the x86-64 reference grid of selftest/fpu_cases.h on the VR4300's FPU
 * (with src/platform/fpu_ieee.c installed) and compares every result bit for
 * bit. Compiled with the gameplay's strict float flags, so each C operation is
 * one FPU instruction, as in the gameplay code. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "fpu_cases.h"
#include "selftest.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static float f(uint32_t v) { float x; memcpy(&x, &v, 4); return x; }
static double d(uint64_t v) { double x; memcpy(&x, &v, 8); return x; }
static uint32_t fb(float x) { uint32_t v; memcpy(&v, &x, 4); return v; }
static uint64_t db(double x) { uint64_t v; memcpy(&v, &x, 8); return v; }

static unsigned failures, reported;
static void mismatch(const char *what, uint64_t a, uint64_t b, uint64_t got, uint64_t want) {
    ++failures;
    if (reported++ < 12)
        selftest_log("  fpu mismatch %s a=%016llx b=%016llx got=%016llx want=%016llx",
                     what, (unsigned long long)a, (unsigned long long)b,
                     (unsigned long long)got, (unsigned long long)want);
}

/* One FPU instruction in a branch delay slot, branch taken or not: the trap
 * handler must evaluate the branch itself. Returns the add's result bits and
 * whether the branch went where the hardware would have sent it. */
static uint32_t delay_slot_add(uint32_t a, uint32_t b, int take, int *path_ok) {
    float x = f(a), y = f(b), r;
    uint32_t path;
    if (take) {
        __asm__ volatile(".set push\n\t.set noreorder\n\t"
                         "li %1, 0\n\t"
                         "beq $zero, $zero, 1f\n\t"
                         "add.s %0, %2, %3\n\t"
                         "li %1, 2\n\t"          /* skipped when the branch is taken */
                         "1: addiu %1, %1, 1\n\t"
                         ".set pop"
                         : "=&f"(r), "=&r"(path) : "f"(x), "f"(y));
    } else {
        __asm__ volatile(".set push\n\t.set noreorder\n\t"
                         "li %1, 0\n\t"
                         "bne $zero, $zero, 1f\n\t"
                         "add.s %0, %2, %3\n\t"
                         "li %1, 2\n\t"          /* runs when the branch falls through */
                         "1: addiu %1, %1, 1\n\t"
                         ".set pop"
                         : "=&f"(r), "=&r"(path) : "f"(x), "f"(y));
    }
    *path_ok = path == (take ? 1u : 3u);
    return fb(r);
}

int selftest_fpu_ieee(void) {
    failures = reported = 0;
    for (size_t i = 0; i < COUNT(fpu_cases_f32); ++i) {
        const fpu_case_f32_t *c = &fpu_cases_f32[i];
        volatile float vx = f(c->a), vy = f(c->b);
        const float x = vx, y = vy;
        uint32_t r;
        if ((r = fb(x + y)) != c->add) mismatch("add.s", c->a, c->b, r, c->add);
        if ((r = fb(x - y)) != c->sub) mismatch("sub.s", c->a, c->b, r, c->sub);
        if ((r = fb(x * y)) != c->mul) mismatch("mul.s", c->a, c->b, r, c->mul);
        if ((r = fb(x / y)) != c->div) mismatch("div.s", c->a, c->b, r, c->div);
        if ((x < y) != c->lt) mismatch("c.lt.s", c->a, c->b, x < y, c->lt);
        if ((x <= y) != c->le) mismatch("c.le.s", c->a, c->b, x <= y, c->le);
        if ((x == y) != c->eq) mismatch("c.eq.s", c->a, c->b, x == y, c->eq);
    }
    for (size_t i = 0; i < COUNT(fpu_cases_f64); ++i) {
        const fpu_case_f64_t *c = &fpu_cases_f64[i];
        volatile double vx = d(c->a), vy = d(c->b);
        const double x = vx, y = vy;
        uint64_t r;
        if ((r = db(x + y)) != c->add) mismatch("add.d", c->a, c->b, r, c->add);
        if ((r = db(x - y)) != c->sub) mismatch("sub.d", c->a, c->b, r, c->sub);
        if ((r = db(x * y)) != c->mul) mismatch("mul.d", c->a, c->b, r, c->mul);
        if ((r = db(x / y)) != c->div) mismatch("div.d", c->a, c->b, r, c->div);
        if ((x < y) != c->lt) mismatch("c.lt.d", c->a, c->b, x < y, c->lt);
        if ((x <= y) != c->le) mismatch("c.le.d", c->a, c->b, x <= y, c->le);
        if ((x == y) != c->eq) mismatch("c.eq.d", c->a, c->b, x == y, c->eq);
    }
    for (size_t i = 0; i < COUNT(fpu_unary_f32); ++i) {
        const fpu_unary_f32_t *c = &fpu_unary_f32[i];
        volatile float vx = f(c->a);
        const float x = vx;
        float s;
        __asm__ volatile("sqrt.s %0, %1" : "=f"(s) : "f"(x));
        if (fb(s) != c->sqrt) mismatch("sqrt.s", c->a, 0, fb(s), c->sqrt);
        volatile int32_t t = (int32_t)x;
        if ((uint32_t)t != c->to_i32) mismatch("trunc.w.s", c->a, 0, (uint32_t)t, c->to_i32);
        volatile int64_t t64 = (int64_t)x;
        if ((uint64_t)t64 != c->to_i64) mismatch("trunc.l.s", c->a, 0, (uint64_t)t64, c->to_i64);
        if (db((double)x) != c->to_f64) mismatch("cvt.d.s", c->a, 0, db((double)x), c->to_f64);
    }
    for (size_t i = 0; i < COUNT(fpu_unary_f64); ++i) {
        const fpu_unary_f64_t *c = &fpu_unary_f64[i];
        volatile double vx = d(c->a);
        const double x = vx;
        double s;
        __asm__ volatile("sqrt.d %0, %1" : "=f"(s) : "f"(x));
        if (db(s) != c->sqrt) mismatch("sqrt.d", c->a, 0, db(s), c->sqrt);
        volatile int32_t t = (int32_t)x;
        if ((uint32_t)t != c->to_i32) mismatch("trunc.w.d", c->a, 0, (uint32_t)t, c->to_i32);
        volatile int64_t t64 = (int64_t)x;
        if ((uint64_t)t64 != c->to_i64) mismatch("trunc.l.d", c->a, 0, (uint64_t)t64, c->to_i64);
        if (fb((float)x) != c->to_f32) mismatch("cvt.s.d", c->a, 0, fb((float)x), c->to_f32);
    }
    /* Delay slots: a MIPS-quiet NaN operand (traps on the VR4300) and a normal
     * add (does not trap), with the branch taken and not taken. */
    static const struct { uint32_t a, b, want; } slot[] = {
        { 0x7f800001u, 0x3f800000u, 0x7fc00001u },  /* x86: quieted operand */
        { 0x00000001u, 0x00000001u, 0x00000002u },  /* denormal + denormal */
        { 0x3f800000u, 0x3f800000u, 0x40000000u },  /* 1 + 1, no trap */
    };
    for (unsigned take = 0; take < 2; ++take)
        for (size_t i = 0; i < COUNT(slot); ++i) {
            int path_ok;
            const uint32_t r = delay_slot_add(slot[i].a, slot[i].b, (int)take, &path_ok);
            if (r != slot[i].want) mismatch(take ? "add.s in taken delay slot" : "add.s in delay slot", slot[i].a, slot[i].b, r, slot[i].want);
            if (!path_ok) mismatch("branch after delay slot", slot[i].a, take, 0, 1);
        }
    const unsigned cases = (unsigned)(COUNT(fpu_cases_f32) * 7 + COUNT(fpu_cases_f64) * 7 +
                                      COUNT(fpu_unary_f32) * 4 + COUNT(fpu_unary_f64) * 4 + 2 * COUNT(slot) * 2);
    selftest_log("  fpu: %u results compared with x86-64, %u differ", cases, failures);
    return failures == 0;
}
