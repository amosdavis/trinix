/* fpio.c - libc's decimal side of floating point on a binary machine:
 * printf's %f %e %g %a with precisions, widths and flags, strtod,
 * strtof, atof and sscanf, over edge values and pseudo-random bit
 * patterns, and inputs that are exact ties between two doubles (or two
 * floats), with and without a nonzero digit far beyond the 800 digits
 * strtod keeps. Output is compared with the host's printf and strtod.
 * links: libc
 *
 * Not here: %a with a precision that drops a digit 8 (macOS rounds
 * that half down on the one digit; trinix rounds to nearest, ties to
 * even, on the whole value), a NaN under the + or space flag (glibc
 * and trinix print +nan, macOS nan), and %a of a subnormal (glibc does
 * not normalize it; macOS and trinix do). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long seed = 88172645463325252UL;

static unsigned long rnd(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
}

static double dbl(unsigned long u) { double d; memcpy(&d, &u, 8); return d; }
static unsigned long bits(double d) { unsigned long u; memcpy(&u, &d, 8); return u; }
static unsigned fbits(float f) { unsigned u; memcpy(&u, &f, 4); return u; }

/* a finite double: any bits, often a subnormal or a modest exponent */
static double rdouble(void)
{
    unsigned long u = rnd();
    int k = (int)(rnd() % 6);
    if (k == 0) u = u & 0x800FFFFFFFFFFFFFUL;
    if (k == 1 || k == 2) u = (u & 0x800FFFFFFFFFFFFFUL) | (unsigned long)(1023 + (long)(rnd() % 80) - 40) << 52;
    if (k == 3) u = u & 0xFFFFFF0000000000UL;
    if ((u >> 52) % 2048 == 2047) u = u - (1UL << 60);
    return dbl(u);
}

static char *fmts[] = { "%.17g", "%f", "%.0f", "%.3f", "%e", "%.0e", "%.10e", "%g", "%.3g", "%#g", "%+.5e",
                        "%12.4f", "%-14.2e|", "%012.3f", "% .6g", "%a", "%A", "%.25g", "%#.0f", "%G" };
#define NFMT (int)(sizeof fmts / sizeof fmts[0])

static void show(double v)
{
    for (int i = 0; i < NFMT; i++) {
        if (v != v && (strchr(fmts[i], '+') || strchr(fmts[i], ' '))) continue;   /* +nan or nan: the host's call */
        if (strchr(fmts[i], 'a') && v != 0 && v < 2.2250738585072014e-308 && v > -2.2250738585072014e-308)
            continue;                              /* a subnormal's %a: 0x1.8p-1070 (macOS, trinix) or 0x0.0..3p-1022 (glibc) */
        printf(fmts[i], v);
        putchar(' ');
    }
    putchar('\n');
}

/* the decimal string s halved (s: digits only) */
static void halve(char *s)
{
    int r = 0;
    char *p = s;
    for (; *p; p++) {
        int d = r * 10 + *p - '0';
        *p = (char)('0' + d / 2);
        r = d % 2;
    }
    if (r) { *p++ = '5'; *p = 0; }
}

static char big[4000];

/* strtod of "0.<zeros><digits>[000...1]" */
static void tie(char *digits, int zeros, int tail)
{
    int n = 0;
    big[n++] = '0';
    big[n++] = '.';
    for (int i = 0; i < zeros; i++) big[n++] = '0';
    strcpy(big + n, digits);
    n += (int)strlen(digits);
    if (tail) {
        for (int i = 0; i < 300; i++) big[n++] = '0';
        big[n++] = '1';
    }
    big[n] = 0;
    printf("%016lx %08x\n", bits(strtod(big, 0)), fbits(strtof(big, 0)));
}

static void ties(void)
{
    char d[1200], e[1200];
    /* 2^53 + 1 and 2^24 + 1: exact ties */
    printf("%016lx %016lx %016lx\n", bits(strtod("9007199254740993", 0)), bits(strtod("9007199254740995", 0)),
           bits(strtod("9007199254740993.000000000000000000000000000000000000000001", 0)));
    printf("%08x %08x\n", fbits(strtof("16777217", 0)), fbits(strtof("16777219", 0)));
    /* half of the smallest subnormal, and three halves of it */
    snprintf(e, sizeof e, "%.800e", 4.9406564584124654e-324);
    int k = 0;
    for (int i = 0; e[i] && e[i] != 'e'; i++) if (e[i] != '.') d[k++] = e[i];
    while (k > 1 && d[k - 1] == '0') k--;
    d[k] = 0;
    halve(d);                                      /* 2^-1075 */
    tie(d, 323, 0);
    tie(d, 323, 1);
    strcpy(e, d);
    {                                              /* 3 * 2^-1075 */
        int c = 0;
        for (int i = (int)strlen(e) - 1; i >= 0; i--) {
            int v = (e[i] - '0') * 3 + c;
            e[i] = (char)('0' + v % 10);
            c = v / 10;
        }
        if (c) { memmove(e + 1, e, strlen(e) + 1); e[0] = (char)('0' + c); }
    }
    tie(e, 323, 0);
    tie(e, 323, 1);
    /* midpoints of floats are doubles: written out in full they are ties */
    for (int i = 0; i < 20; i++) {
        float f = (float)rdouble();
        unsigned u = fbits(f);
        if ((u >> 23) % 256 == 255 || (u >> 23) % 256 == 254) continue;
        float g;
        u++;
        memcpy(&g, &u, 4);
        double m = ((double)f + (double)g) / 2;
        snprintf(big, sizeof big, "%.300e", m);
        printf("%08x ", fbits(strtof(big, 0)));
        char ex[16], *ep = strchr(big, 'e');
        strcpy(ex, ep);
        for (int j = 0; j < 600; j++) *ep++ = '0';
        *ep++ = '1';
        strcpy(ep, ex);                            /* the tie and a little more */
        printf("%08x ", fbits(strtof(big, 0)));
    }
    putchar('\n');
}

int main(void)
{
    static double edge[] = { 0.0, -0.0, 1.0, -1.0, 0.5, 0.25, 0.125, 2.5, 3.5, 1e-5, 123456789.0, 1e15, 1e16, 1e17,
                             1e21, 1e22, 1e23, 0.1, 0.3, 2.675, 1.005, 5e-324, 2.2250738585072009e-308,
                             2.2250738585072014e-308, 1.7976931348623157e308, 9007199254740993.0,
                             0.000123456, 999999.5, 9.9999995, 1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0 };
    for (int i = 0; i < (int)(sizeof edge / sizeof edge[0]); i++) show(edge[i]);
    for (int i = 0; i < 150; i++) show(rdouble());
    for (int i = 0; i < 20; i++) {
        double v = rdouble();
        printf("%.300f|%.120e\n", v, v);
    }
    printf("%f %e %g %a %.3f\n", 3.25f, 0.1f, 1e10f, 0.1f, 1.0f / 3);
    printf("[%10.3f] [%-10.3e] [%+g] [% g] [%010.2f] [%#.3g] [%.0g] [%5a]\n", -1.5, 2.0, 3.0, 4.0, -5.5, 6.0, 0.5, 1.0);
    /* strtod: round trips, then random digit strings */
    for (int i = 0; i < 400; i++) {
        double v = rdouble();
        char s[64];
        snprintf(s, sizeof s, "%.17g", v);
        double w = strtod(s, 0);
        snprintf(s, sizeof s, "%.9g", (float)v);
        printf("%016lx %d %08x ", bits(w), w == v, fbits(strtof(s, 0)));
        if (i % 4 == 3) putchar('\n');
    }
    for (int i = 0; i < 300; i++) {
        char s[200];
        int n = 0, nd = 1 + (int)(rnd() % 40);
        if (rnd() % 2) s[n++] = '-';
        for (int j = 0; j < nd; j++) {
            if (j == (int)(rnd() % (nd + 1))) s[n++] = '.';
            s[n++] = (char)('0' + rnd() % 10);
        }
        n += snprintf(s + n, sizeof s - n, "e%d", (int)(rnd() % 700) - 350);
        char *end;
        double v = strtod(s, &end);
        printf("%s %016lx %08x %d\n", s, bits(v), fbits(strtof(s, 0)), (int)(end - s));
    }
    static char *odd[] = { "  42", "+.5e+3x", "-0", "1e", "1e+", ".e5", ".", "-", "inf", "-Infinity", "nan", "NAN(abc)",
                           "0x1p3", "0X1.8P-1", "0x.8p1", "0x1.fffffffffffff8p1023", "0x1.000000000000080000001p0",
                           "0x0.0000000000001p-1022", "0x1p-1075", "0x1.0000000000001p-1075", "0x", "0x.p1", "1e400",
                           "1e-400", "2.4703282292062328e-324", "1.797693134862315807e308", "00000.000001e6",
                           "123456789012345678901234567890", "0.000000000000000000000000000000000000000001e40" };
    for (int i = 0; i < (int)(sizeof odd / sizeof odd[0]); i++) {
        char *end;
        double v = strtod(odd[i], &end);
        printf("[%s] %016lx %d %08x %g\n", odd[i], v != v ? 1UL : bits(v), (int)(end - odd[i]),
               v != v ? 1U : fbits(strtof(odd[i], 0)), atof(odd[i]));
    }
    ties();
    double a, b;
    float c;
    int n = sscanf("  3.25 -1e-3 7.5e10 x", "%lf %lg %f", &a, &b, &c);
    printf("%d %.17g %.17g %.9g\n", n, a, b, c);
    n = sscanf("1.5,2", "%lf,%lf", &a, &b);
    printf("%d %g %g\n", n, a, b);
    /* LP64 integers: an unsigned int arrives sign-extended, size_t and
     * ptrdiff_t are longs */
    printf("%u %x %d %lu %lx %zu %zd %tx %td\n", 4000000000u, 0x80000000u, -5, 18446744073709551615UL,
           0xfedcba9876543210UL, (size_t)18446744073709551615UL, (long)-1 << 40, (long)1 << 40, (long)-3 << 33);
    return 0;
}
