/* #if with macros made of macros, function-like macros, #elif after a
 * taken branch, defined() of a macro whose body is another macro */
#include "t.h"
#define A 1
#define B ((A) || 0)
#define C (B && 1)
#define F(x) ((x) + 1)
#define ZERO 0
#define NOTHING
#define OPT_X ZERO
#define OPT_Y ((OPT_X) || (C))
#if C
long c_ok = 1;
#else
long c_ok = 0;
#endif
#if F(1) == 2 && F(F(2)) == 4
long f_ok = 1;
#else
long f_ok = 0;
#endif
#if 0
long e_ok = 0;
#elif C
long e_ok = 1;
#else
long e_ok = 2;
#endif
#if 1
long g_ok = 1;
#elif UNDEFINED_THING(
long g_ok = 2;
#endif
#if defined(OPT_X) && !OPT_X && OPT_Y && defined NOTHING
long d_ok = 1;
#else
long d_ok = 0;
#endif
#if (3 << 2) == 12 && (12 >> 2) == 3 && (6 & 3) == 2 && (6 | 1) == 7 && (6 ^ 3) == 5 && ~0 == -1
long b_ok = 1;
#else
long b_ok = 0;
#endif
#if -1 > 0u && 0xFFFFFFFFFFFFFFFF == -1 && (1 << 40) == 1099511627776 && -1 >> 63 == -1 && \
    (0x8000000000000000 >> 63) == 1 && 9223372036854775807 + 1 < 0 && (7 % -3) == 1 && -7 / 2 == -3
long u_ok = 1;
#else
long u_ok = 0;
#endif
#if (A ? 5 : 6) == 5 && (ZERO ? 5 : 6) == 6 && UNKNOWN_NAME == 0
long t_ok = 1;
#else
long t_ok = 0;
#endif

/* directives inside a macro call's arguments (gcc and clang take them;
 * GNU screen's layer.c relies on it) */
#define TWICE(x) ((x) + (x))
long inarg(void)
{
    return TWICE(
#ifdef A
        10
#else
        1000
#endif
#if 0
        + 5000
#endif
    );
}

int main(void)
{
    show("directive in args", inarg() == 20);
    show("c", c_ok);
    show("f", f_ok);
    show("elif", e_ok);
    show("skipped elif", g_ok);
    show("defined", d_ok);
    show("bits", b_ok);
    show("ternary", t_ok);
    show("intmax", u_ok);
    return 0;
}
