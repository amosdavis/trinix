/* libm.c - libm on riscv64 against the host's: every function of
 * <math.h> over edge values and pseudo-random arguments, one line a
 * call: the name, the arguments' bits and the result's bits in hex.
 * The arguments are built from integers only, so the host and riscv64
 * call with the same bits; tests/rv64/cc/ulpcmp.py compares the two
 * outputs (exact functions bit for bit, the others within an ulp).
 * links: libc */
#include <math.h>
#ifdef __TRC__
int putchar(int c);
#else
#include <stdio.h>
#endif

union bits { double d; unsigned long u; };
union fbits { float f; unsigned int u; };

static double D(unsigned long u) { union bits b; b.u = u; return b.d; }
static unsigned long B(double d) { union bits b; b.d = d; return b.u; }
static float FL(unsigned int u) { union fbits b; b.u = u; return b.f; }
static unsigned int FB(float f) { union fbits b; b.f = f; return b.u; }

static void puts_(char *s) { while (*s) putchar(*s++); }

static void hex(unsigned long v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) putchar("0123456789abcdef"[(v >> (4 * i)) & 15]);
}

static void line(char *name, unsigned long *a, int n, int digits, unsigned long r)
{
    puts_(name);
    for (int i = 0; i < n; i++) { putchar(' '); hex(a[i], digits); }
    puts_(" = ");
    hex(r, digits);
    putchar('\n');
}

static unsigned long seed = 88172645463325252UL;

static unsigned long rnd(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
}

/* random bits; a NaN is made quiet (signalling NaNs are not compared) */
static unsigned long rbits(void)
{
    unsigned long u = rnd();
    if ((u >> 52 & 2047) == 2047 && (u & 0xfffffffffffffUL)) u |= 1UL << 51;
    return u;
}

/* a random double with |x| in [2^elo, 2^ehi), random sign when sgn */
static unsigned long rrange(int elo, int ehi, int sgn)
{
    unsigned long u = rnd();
    long e = elo + 1023 + (long)(rnd() % (unsigned long)(ehi - elo));
    if (e < 0) e = 0;                           /* a subnormal */
    if (e > 2046) e = 2046;
    return (sgn && (u >> 63) ? 1UL << 63 : 0) | (unsigned long)e << 52 | (u & 0xfffffffffffffUL);
}

static unsigned long edges[] = {
    0, 0x8000000000000000UL, 0x7ff0000000000000UL, 0xfff0000000000000UL, 0x7ff8000000000000UL,
    0x3ff0000000000000UL, 0xbff0000000000000UL, 0x3fe0000000000000UL, 0xbfe0000000000000UL,
    0x4000000000000000UL, 0xc000000000000000UL, 0x4008000000000000UL, 0x3ff8000000000000UL,
    0x0000000000000001UL, 0x8000000000000001UL, 0x000fffffffffffffUL, 0x0010000000000000UL,
    0x7fefffffffffffffUL, 0xffefffffffffffffUL, 0x3fefffffffffffffUL, 0x3ff0000000000001UL,
    0xbfefffffffffffffUL, 0x3ff921fb54442d18UL, 0x400921fb54442d18UL, 0xc00921fb54442d18UL,
    0x3fe921fb54442d18UL, 0x3fe62e42fefa39efUL, 0x40862e42fefa39efUL, 0xc0874910d52d3051UL,
    0xc086232bdd7abcd2UL, 0x44b52d02c7e14af6UL, 0x7506ac5b262ca1ffUL, 0x3e40000000000000UL,
    0xbe40000000000000UL, 0x4034000000000000UL, 0xc034000000000000UL, 0x3fb999999999999aUL,
    0x4330000000000001UL, 0xc32fffffffffffffUL, 0x400c000000000000UL, 0x4004000000000000UL,
    0xc004000000000000UL, 0x3fdfffffffffffffUL, 0x4340000000000000UL
};
#define NEDGE (sizeof edges / sizeof edges[0])

typedef double (*fn1)(double);
typedef double (*fn2)(double, double);

static void run1(char *name, fn1 f, int elo, int ehi, int sgn)
{
    unsigned long a;
    for (unsigned i = 0; i < NEDGE; i++) { a = edges[i]; line(name, &a, 1, 16, B(f(D(a)))); }
    for (int i = 0; i < 40; i++) { a = rbits(); line(name, &a, 1, 16, B(f(D(a)))); }
    for (int i = 0; i < 80; i++) { a = rrange(elo, ehi, sgn); line(name, &a, 1, 16, B(f(D(a)))); }
}

static void run2(char *name, fn2 f, int elo, int ehi, int elo2, int ehi2)
{
    unsigned long a[2];
    for (unsigned i = 0; i < NEDGE; i += 3)
        for (unsigned j = 0; j < NEDGE; j += 2) {
            a[0] = edges[i];
            a[1] = edges[j];
            line(name, a, 2, 16, B(f(D(a[0]), D(a[1]))));
        }
    for (int i = 0; i < 30; i++) { a[0] = rbits(); a[1] = rbits(); line(name, a, 2, 16, B(f(D(a[0]), D(a[1])))); }
    for (int i = 0; i < 120; i++) {
        a[0] = rrange(elo, ehi, 1);
        a[1] = rrange(elo2, ehi2, 1);
        line(name, a, 2, 16, B(f(D(a[0]), D(a[1]))));
    }
}

static unsigned long fedges[] = {
    0, 0x80000000UL, 0x7f800000UL, 0xff800000UL, 0x7fc00000UL, 0x3f800000UL, 0xbf800000UL,
    0x3f000000UL, 0x40490fdbUL, 0x3fc90fdbUL, 0x00000001UL, 0x007fffffUL, 0x00800000UL,
    0x7f7fffffUL, 0xff7fffffUL, 0x42b17218UL, 0xc2cff1b5UL, 0x5a8c3b4fUL, 0x3f7fffffUL
};

typedef float (*ff1)(float);
typedef float (*ff2)(float, float);

static unsigned long frnd(int elo, int ehi)
{
    unsigned long u = rnd(), e = (unsigned long)(elo + 127 + (long)(rnd() % (unsigned long)(ehi - elo)));
    return (u >> 63 ? 0x80000000UL : 0) | e << 23 | (u & 0x7fffffUL);
}

static void runf1(char *name, ff1 f, int elo, int ehi)
{
    unsigned long a;
    for (unsigned i = 0; i < sizeof fedges / sizeof fedges[0]; i++) { a = fedges[i]; line(name, &a, 1, 8, FB(f(FL((unsigned int)a)))); }
    for (int i = 0; i < 60; i++) { a = frnd(elo, ehi); line(name, &a, 1, 8, FB(f(FL((unsigned int)a)))); }
}

static void runf2(char *name, ff2 f, int elo, int ehi)
{
    unsigned long a[2];
    for (unsigned i = 0; i < sizeof fedges / sizeof fedges[0]; i += 2)
        for (unsigned j = 0; j < sizeof fedges / sizeof fedges[0]; j += 3) {
            a[0] = fedges[i];
            a[1] = fedges[j];
            line(name, a, 2, 8, FB(f(FL((unsigned int)a[0]), FL((unsigned int)a[1]))));
        }
    for (int i = 0; i < 60; i++) {
        a[0] = frnd(elo, ehi);
        a[1] = frnd(elo, ehi);
        line(name, a, 2, 8, FB(f(FL((unsigned int)a[0]), FL((unsigned int)a[1]))));
    }
}

/* wrappers: the host's math.h may make some of these macros */
static double w_fabs(double x) { return fabs(x); }
static double w_floor(double x) { return floor(x); }
static double w_ceil(double x) { return ceil(x); }
static double w_trunc(double x) { return trunc(x); }
static double w_round(double x) { return round(x); }
static double w_rint(double x) { return rint(x); }
static double w_nearbyint(double x) { return nearbyint(x); }
static double w_sqrt(double x) { return sqrt(x); }
static double w_exp(double x) { return exp(x); }
static double w_exp2(double x) { return exp2(x); }
static double w_expm1(double x) { return expm1(x); }
static double w_log(double x) { return log(x); }
static double w_log2(double x) { return log2(x); }
static double w_log10(double x) { return log10(x); }
static double w_log1p(double x) { return log1p(x); }
static double w_cbrt(double x) { return cbrt(x); }
static double w_sin(double x) { return sin(x); }
static double w_cos(double x) { return cos(x); }
static double w_tan(double x) { return tan(x); }
static double w_asin(double x) { return asin(x); }
static double w_acos(double x) { return acos(x); }
static double w_atan(double x) { return atan(x); }
static double w_sinh(double x) { return sinh(x); }
static double w_cosh(double x) { return cosh(x); }
static double w_tanh(double x) { return tanh(x); }
static double w_asinh(double x) { return asinh(x); }
static double w_acosh(double x) { return acosh(x); }
static double w_atanh(double x) { return atanh(x); }
static double w_fmod(double x, double y) { return fmod(x, y); }
static double w_remainder(double x, double y) { return remainder(x, y); }
static double w_copysign(double x, double y) { return copysign(x, y); }
static double w_fmin(double x, double y) { return fmin(x, y); }
static double w_fmax(double x, double y) { return fmax(x, y); }
static double w_fdim(double x, double y) { return fdim(x, y); }
static double w_pow(double x, double y) { return pow(x, y); }
static double w_hypot(double x, double y) { return hypot(x, y); }
static double w_atan2(double x, double y) { return atan2(x, y); }
static float w_sqrtf(float x) { return sqrtf(x); }
static float w_fabsf(float x) { return fabsf(x); }
static float w_floorf(float x) { return floorf(x); }
static float w_ceilf(float x) { return ceilf(x); }
static float w_truncf(float x) { return truncf(x); }
static float w_roundf(float x) { return roundf(x); }
static float w_expf(float x) { return expf(x); }
static float w_logf(float x) { return logf(x); }
static float w_log10f(float x) { return log10f(x); }
static float w_sinf(float x) { return sinf(x); }
static float w_cosf(float x) { return cosf(x); }
static float w_tanf(float x) { return tanf(x); }
static float w_atanf(float x) { return atanf(x); }
static float w_fmodf(float x, float y) { return fmodf(x, y); }
static float w_powf(float x, float y) { return powf(x, y); }
static float w_atan2f(float x, float y) { return atan2f(x, y); }
static float w_hypotf(float x, float y) { return hypotf(x, y); }

int main(void)
{
    unsigned long a[3];
    run1("fabs", w_fabs, -20, 20, 1);
    run1("floor", w_floor, -4, 60, 1);
    run1("ceil", w_ceil, -4, 60, 1);
    run1("trunc", w_trunc, -4, 60, 1);
    run1("round", w_round, -4, 60, 1);
    run1("rint", w_rint, -4, 60, 1);
    run1("nearbyint", w_nearbyint, -4, 60, 1);
    run1("sqrt", w_sqrt, -1074, 1023, 0);
    run1("exp", w_exp, -60, 10, 1);
    run1("exp2", w_exp2, -60, 11, 1);
    run1("expm1", w_expm1, -60, 6, 1);
    run1("log", w_log, -1074, 1023, 0);
    run1("log2", w_log2, -1074, 1023, 0);
    run1("log10", w_log10, -1074, 1023, 0);
    run1("log1p", w_log1p, -60, 60, 0);
    run1("cbrt", w_cbrt, -1074, 1023, 1);
    run1("sin", w_sin, -30, 1023, 1);
    run1("cos", w_cos, -30, 1023, 1);
    run1("tan", w_tan, -30, 1023, 1);
    run1("asin", w_asin, -60, 0, 1);
    run1("acos", w_acos, -60, 0, 1);
    run1("atan", w_atan, -60, 60, 1);
    run1("sinh", w_sinh, -60, 10, 1);
    run1("cosh", w_cosh, -60, 10, 1);
    run1("tanh", w_tanh, -60, 5, 1);
    run1("asinh", w_asinh, -60, 1023, 1);
    run1("acosh", w_acosh, 0, 1023, 0);
    run1("atanh", w_atanh, -60, 0, 1);
    run2("fmod", w_fmod, -40, 80, -40, 40);
    run2("remainder", w_remainder, -40, 80, -40, 40);
    run2("copysign", w_copysign, -40, 40, -40, 40);
    run2("fmin", w_fmin, -40, 40, -40, 40);
    run2("fmax", w_fmax, -40, 40, -40, 40);
    run2("fdim", w_fdim, -40, 40, -40, 40);
    run2("pow", w_pow, -8, 8, -6, 6);
    run2("hypot", w_hypot, -600, 600, -600, 600);
    run2("atan2", w_atan2, -40, 40, -40, 40);
    for (unsigned i = 0; i < NEDGE; i++) {           /* frexp, modf, ldexp, lround, lrint, fma */
        int e;
        double ip, x = D(edges[i]);
        a[0] = edges[i];
        line("frexp", a, 1, 16, B(frexp(x, &e)));
        if ((edges[i] >> 52 & 2047) != 2047) line("frexp_e", a, 1, 16, (unsigned long)(long)e);
        line("modf", a, 1, 16, B(modf(x, &ip)));
        line("modf_i", a, 1, 16, B(ip));
        for (int k = -1100; k <= 1100; k += 100) {
            a[1] = (unsigned long)(long)k;
            line("ldexp", a, 2, 16, B(ldexp(x, k)));
            line("scalbn", a, 2, 16, B(scalbn(x, k)));
        }
        if (fabs(x) < 1e15) {
            line("lround", a, 1, 16, (unsigned long)lround(x));
            line("lrint", a, 1, 16, (unsigned long)lrint(x));
        }
        for (unsigned j = 0; j < NEDGE; j += 5) {
            a[1] = edges[j];
            a[2] = edges[(i + j) % NEDGE];
            line("fma", a, 3, 16, B(fma(x, D(a[1]), D(a[2]))));
        }
    }
    for (int i = 0; i < 60; i++) {
        a[0] = rrange(-4, 50, 1);
        line("lround", a, 1, 16, (unsigned long)lround(D(a[0])));
        line("lrint", a, 1, 16, (unsigned long)lrint(D(a[0])));
        a[1] = rrange(-30, 30, 1);
        a[2] = rrange(-60, 60, 1);
        line("fma", a, 3, 16, B(fma(D(a[0]), D(a[1]), D(a[2]))));
    }
    runf1("sqrtf", w_sqrtf, -40, 40);
    runf1("fabsf", w_fabsf, -40, 40);
    runf1("floorf", w_floorf, -4, 30);
    runf1("ceilf", w_ceilf, -4, 30);
    runf1("truncf", w_truncf, -4, 30);
    runf1("roundf", w_roundf, -4, 30);
    runf1("expf", w_expf, -30, 7);
    runf1("logf", w_logf, -120, 120);
    runf1("log10f", w_log10f, -120, 120);
    runf1("sinf", w_sinf, -20, 120);
    runf1("cosf", w_cosf, -20, 120);
    runf1("tanf", w_tanf, -20, 120);
    runf1("atanf", w_atanf, -20, 30);
    runf2("fmodf", w_fmodf, -20, 40);
    runf2("powf", w_powf, -4, 4);
    runf2("atan2f", w_atan2f, -20, 20);
    runf2("hypotf", w_hypotf, -60, 60);
    return 0;
}
