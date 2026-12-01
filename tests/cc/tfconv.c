/* targets: trivm */
/* tfconv.c - the ternary float conversions (tools/trc/tfconv.c) give the
 * same bits under trc on trivm as under the host cc. The host results
 * were checked against exact rational arithmetic. */
#include "t.h"
#ifdef __trivm__
typedef unsigned long size_t;
static char heap[400000];
static long hp;
void *malloc(size_t n) { void *p = heap + hp; hp += (n + 2) / 3 * 3; if (hp > 400000) { pstr("heap\n"); exit(1); } return p; }
void free(void *p) { }
void *memcpy(void *d, void *s, size_t n) { char *a = d, *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, void *s, size_t n)
{
    char *a = d, *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
size_t strlen(char *s) { size_t n = 0; while (s[n]) n++; return n; }
#define RESET() (hp = 0)
#else
#include <string.h>
#define RESET()
#endif
#include "../../tools/trc/tfconv.c"

static void pair(char *l, long lo, long hi) { pstr(l); putchar(' '); pnum(lo); putchar(' '); pnum(hi); putchar('\n'); RESET(); }

static void dec(char *d, long x, int sign)
{
    long lo, hi;
    __tf_from_dec(d, strlen(d), x, sign, 0, &lo, &hi);
    pair("f", lo, hi);
    __tf_from_dec(d, strlen(d), x, sign, 1, &lo, &hi);
    pair("d", lo, hi);
}

static void digits(long lo, long hi, int dbl, int mode, int nd)
{
    char buf[5000];
    long x;
    int sign, c = __tf_digits(lo, hi, dbl, mode, nd, buf, &x, &sign);
    pnum(c); putchar(' '); pnum(sign); putchar(' '); pstr(buf); putchar(' '); pnum(x); putchar('\n');
    RESET();
}

int main(void)
{
    long lo, hi, v;
    static char *ds[] = { "1", "5", "15", "1", "3", "123456789012345678901234567", "17", "99999", "2", "1" };
    static long xs[] = { 0, -1, -1, 300, -2, -20, 4000, -4005, 0, -4700 };
    for (int i = 0; i < 10; i++) dec(ds[i], xs[i], i % 3 ? 1 : -1);
    static long ls[] = { 0, 1, -1, 7, -182, 1000000, 3812798742493L, -3812798742493L, 4294967296L };
    for (int i = 0; i < 9; i++) {
        __tf_from_long(ls[i], 0, &lo, &hi); pair("lf", lo, hi);
        __tf_from_long(ls[i], 1, &lo, &hi); pair("ld", lo, hi);
        v = lo;
        __tf_convert(lo, hi, 1, 0, &lo, &hi); pair("cv", lo, hi);
        __tf_from_long(ls[i], 1, &lo, &hi);
        pnum(__tf_to_long(lo, hi, 1)); putchar('\n');
        (void)v;
    }
    /* digits of 1/3 (exact in ternary), pi-ish, huge and tiny values */
    __tf_from_dec("1", 1, 0, 1, 1, &lo, &hi);
    long one_lo = lo, one_hi = hi;
    digits(one_lo, one_hi, 1, 'e', 6);
    digits(one_lo, one_hi, 1, 'f', 3);
    __tf_from_dec("314159265358979323846264", 24, -23, 1, 1, &lo, &hi);
    digits(lo, hi, 1, 'e', 22);
    digits(lo, hi, 1, 'f', 10);
    pnum(__tf_to_long(lo, hi, 1)); putchar('\n');
    __tf_from_dec("314159265358979323846264", 24, -23, -1, 0, &lo, &hi);
    digits(lo, hi, 0, 'e', 10);
    digits(lo, hi, 0, 'f', 2);
    __tf_from_dec("12345", 5, 4000, 1, 1, &lo, &hi);
    digits(lo, hi, 1, 'e', 15);
    __tf_from_dec("12345", 5, -4000, -1, 1, &lo, &hi);
    digits(lo, hi, 1, 'e', 15);
    digits(lo, hi, 1, 'f', 5);
    __tf_from_dec("25", 2, 0, 1, 1, &lo, &hi);
    digits(lo, hi, 1, 'e', 1);                   /* exact tie: 2e+01 */
    __tf_from_dec("35", 2, 0, 1, 1, &lo, &hi);
    digits(lo, hi, 1, 'e', 1);                   /* 4e+01 */
    __tf_from_dec("999999", 6, 0, 1, 0, &lo, &hi);
    digits(lo, hi, 0, 'e', 3);                   /* rounds up to 1.00e+06 */
    __tf_neg(one_lo, one_hi, 1, &lo, &hi); pair("neg", lo, hi);
    __tf_special(2, -1, 1, &lo, &hi); pair("-inf", lo, hi);
    digits(lo, hi, 1, 'e', 3);
    return 0;
}
