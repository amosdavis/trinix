/* targets: trivm */
/* bfconv.c - the IEEE conversions trc folds riscv64's constants with
 * (tools/trc/bfconv.c) give the same bits when trc itself runs on trivm
 * (27-trit longs) as under the host cc. tests/rv64/cc checks them
 * against the host's own IEEE arithmetic. */
#include "t.h"
#ifdef __trivm__
typedef unsigned long size_t;
void *memmove(void *d, void *s, size_t n)
{
    char *a = d, *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
size_t strlen(char *s) { size_t n = 0; while (s[n]) n++; return n; }
#else
#include <string.h>
#endif
#include "../../tools/trc/bfconv.c"

static long seed = 12345;

static long r16(void)
{
    seed = (seed * 75 + 74) % 65537;
    return seed % 65536;
}

static long r32(void) { return r16() * 65536 + r16(); }

static void pair(char *l, long lo, long hi) { pstr(l); putchar(' '); pnum(lo); putchar(' '); pnum(hi); putchar('\n'); }

static void dec(char *d, long e, int sign)
{
    long lo, hi;
    __bf_from_dec(d, (int)strlen(d), e, sign, 1, &lo, &hi);
    pair(d, lo, hi);
    __bf_from_dec(d, (int)strlen(d), e, sign, 0, &lo, &hi);
    pair("f", lo, hi);
}

int main(void)
{
    char out[400];
    long lo, hi, dx, ilo, ihi;
    int sg;
    dec("1", 0, 1);
    dec("1", -1, 1);
    dec("17976931348623157", 292, 1);
    dec("17976931348623159", 292, 1);
    dec("49406564584124654", -340, -1);
    dec("24703282292062328", -340, 1);
    dec("9007199254740993", 0, 1);
    dec("34028235677973366", 22, 1);
    dec("123456789012345678901234567890123456789", -20, 1);
    for (int i = 0; i < 60; i++) {
        long a = r32(), b = r32(), c = r32(), d = r32();
        if (b / 1048576 % 2048 == 2047) b = b - 1048576;
        if (d / 1048576 % 2048 == 2047) d = d - 1048576;
        for (int op = 0; op < 4; op++) {
            __bf_arith("+-*/"[op], a, b, c, d, 1, &lo, &hi);
            pair("d", lo, hi);
            __bf_arith("+-*/"[op], b, 0, d, 0, 0, &lo, &hi);
            pair("s", lo, hi);
        }
        __bf_convert(a, b, 1, 0, &lo, &hi);
        pair("cv", lo, hi);
        __bf_to_int(a, b, 1, i % 2, 64, &ilo, &ihi);
        pair("ti", ilo, ihi);
        __bf_from_int(c, d, i % 2, 1, &lo, &hi);
        pair("fi", lo, hi);
        __bf_digits(a, b, 1, 'e', 1 + i % 20, out, &dx, &sg);
        pstr(out); putchar(' '); pnum(dx); putchar(' '); pnum(sg); putchar('\n');
        __bf_digits(a, b % 1073741824 + 1069547520, 1, 'f', i % 12, out, &dx, &sg);
        pstr(out); putchar(' '); pnum(dx); putchar('\n');
        pnum(__bf_cmp(a, b, c, d, 1)); putchar('\n');
    }
    return 0;
}
