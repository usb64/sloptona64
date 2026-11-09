/* Force-included into every upstream test compiled for the self-test ROM.
 * Their main() is renamed (-Dmain=selftest_upstream_NAME) and called by the
 * runner with argc 1: the ROM-free cases only. exit() and abort() return to the
 * runner, which reports them as failures with the exit code. */
#ifndef SLOPTONA64_SELFTEST_UPSTREAM_SHIM_H
#define SLOPTONA64_SELFTEST_UPSTREAM_SHIM_H
#include <stdlib.h>
void selftest_exit(int code) __attribute__((noreturn));
#define exit(code) selftest_exit(code)
#define abort() selftest_exit(134)
#endif
