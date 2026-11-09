/* The self-test's <assert.h>, found before newlib's (-Iselftest/include) by the
 * upstream test files only: a failed assertion records where it failed and
 * returns to the runner (selftest/main.c) instead of stopping the console, so
 * one failing test does not hide the others. No include guard, as the standard
 * header: each inclusion redefines assert for the current NDEBUG. */
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#ifdef __cplusplus
extern "C"
#endif
void selftest_assert_fail(const char *file, int line, const char *func, const char *expr)
    __attribute__((noreturn));
#define assert(e) ((e) ? (void)0 : selftest_assert_fail(__FILE__, __LINE__, __func__, #e))
#endif
#if !defined(__cplusplus) && !defined(static_assert)
#define static_assert _Static_assert
#endif
