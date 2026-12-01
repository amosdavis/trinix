/* math.c - libm for ternary doubles (45-trit mantissa, ~21.5 digits).
 *
 * Scaling by a power of 3 is exact (it only changes the exponent
 * field), so exp and log reduce by ln 3 and trigonometric functions by
 * pi/2, with the constants split into pieces short enough that n × hi
 * is exact (Cody and Waite). The kernels are Taylor series evaluated
 * by Horner's rule; on the reduced ranges they converge well past the
 * 45-trit precision. sqrt is the DSQRT instruction (fpu.tas).
 */
#include <math.h>

#define P18 387420489L                /* 3^18: exponent field of the hi word */
#define P27 7625597484987.0           /* 3^27 */

static double ln3 = 1.09861228866810969139524523692252570;
static double ln3hi = 1.0986122886681075972220711479236;       /* 30 trits */
static double ln3mid = 2.0941731740890071822464452060866e-15;  /* 30 trits */
static double ln3lo = -8.250394884014385969554677163e-30;
static double pio2hi = 1.5707963267948990559981456571371;
static double pio2mid = -2.4367668239654667102663068629379e-15;
static double pio2lo = -3.059027350135525940447712710e-29;
static double sqrt3 = 1.73205080756887729352744634150587;

static long bal18(long h)
{
    long r = h % P18;
    if (r > 193710244L) r = r - P18;
    if (r < -193710244L) r = r + P18;
    return r;
}

/* the exponent field E: x = M × 3^(E - 44), |M| / 3^44 in [1/2, 3/2) */
static long expo(double x)
{
    long *w = (long *)&x;
    return (w[1] - bal18(w[1])) / P18;
}

/* x × 3^n, exact unless it overflows or underflows */
static double scale3(double x, long n)
{
    long *w = (long *)&x;
    long e;
    if (x == 0 || x != x || x == HUGE_VAL || x == -HUGE_VAL) return x;
    e = expo(x) + n;
    if (e >= 9841) return x < 0 ? -HUGE_VAL : HUGE_VAL;
    if (e < -9841) return 0;
    w[1] = bal18(w[1]) + e * P18;
    return x;
}

double fabs(double x) { return x < 0 ? -x : x; }

double trunc(double x)
{
    double a = fabs(x), q, r;
    if (!(a < 5e20)) return x;           /* NaN, Inf, or already integral */
    if (a < 3e12) return (double)(long)x;
    q = (double)(long)(x / P27);         /* x / 3^27 is exact */
    r = x - q * P27;                     /* exact, same sign as x */
    return q * P27 + (double)(long)r;
}

double floor(double x) { double t = trunc(x); return t > x ? t - 1 : t; }
double ceil(double x) { double t = trunc(x); return t < x ? t + 1 : t; }

double round(double x)
{
    double t = trunc(x), d = x - t;
    if (d + d >= 1) return t + 1;
    if (d + d <= -1) return t - 1;
    return t;
}

double rint(double x)
{
    double t = trunc(x), d = x - t;
    if (d + d > 1 || (d + d == 1 && trunc(t / 2) * 2 != t)) return t + 1;
    if (d + d < -1 || (d + d == -1 && trunc(t / 2) * 2 != t)) return t - 1;
    return t;
}

double nearbyint(double x) { return rint(x); }
long lround(double x) { return (long)round(x); }
long lrint(double x) { return (long)rint(x); }

double modf(double x, double *ip)
{
    *ip = trunc(x);
    return x - *ip;
}

double fmod(double x, double y)
{
    if (y == 0 || x != x || y != y || x == HUGE_VAL || x == -HUGE_VAL) return 0.0 / 0.0;
    return x - trunc(x / y) * y;
}

double remainder(double x, double y)
{
    if (y == 0 || x != x || y != y) return 0.0 / 0.0;
    return x - rint(x / y) * y;
}

double copysign(double x, double y) { return (y < 0) != (x < 0) ? -x : x; }
double fmin(double a, double b) { return a != a ? b : b != b ? a : a < b ? a : b; }
double fmax(double a, double b) { return a != a ? b : b != b ? a : a > b ? a : b; }
double fdim(double a, double b) { return a > b ? a - b : 0; }
double fma(double a, double b, double c) { return a * b + c; }

/* 2^n by repeated squaring (not exact: 2 is not a power of 3) */
static double pow2i(long n)
{
    double r = 1, b = n < 0 ? 0.5 : 2;
    if (n < 0) n = -n;
    while (n > 0) {
        if (n % 2) r = r * b;
        b = b * b;
        n = n / 2;
    }
    return r;
}

double ldexp(double x, int e) { return x * pow2i(e); }
double scalbn(double x, int e) { return scale3(x, e); }   /* FLT_RADIX is 3 */

double frexp(double x, int *e)
{
    long k;
    double m;
    *e = 0;
    if (x == 0 || x != x || x == HUGE_VAL || x == -HUGE_VAL) return x;
    k = (long)floor(log2(fabs(x))) + 1;
    m = x * pow2i(-k);
    while (fabs(m) >= 1) { m = m / 2; k++; }
    while (fabs(m) < 0.5) { m = m * 2; k--; }
    *e = (int)k;
    return m;
}

double exp(double x)
{
    double n, r, s;
    int i;
    if (x != x) return x;
    if (x > 10812) return HUGE_VAL;
    if (x < -10814) return 0;
    n = round(x / ln3);
    r = ((x - n * ln3hi) - n * ln3mid) - n * ln3lo;   /* |r| <= ln3/2 */
    s = 1;
    for (i = 30; i >= 1; i--) s = 1 + r / i * s;
    return scale3(s, (long)n);
}

double log(double x)
{
    long k;
    double m, z, z2, s;
    int i;
    if (x != x) return x;
    if (x < 0) return 0.0 / 0.0;
    if (x == 0) return -HUGE_VAL;
    if (x == HUGE_VAL) return x;
    k = expo(x);
    m = scale3(x, -k);                   /* m in [1/2, 3/2) */
    z = (m - 1) / (m + 1);               /* |z| <= 1/3 */
    z2 = z * z;
    s = 0;
    for (i = 51; i >= 1; i = i - 2) s = s * z2 + 1.0 / i;
    s = 2 * z * s;
    return (k * ln3hi + (k * ln3mid + s)) + k * ln3lo;
}

/* results that should be whole numbers (log2(8), log10(1000)) are */
static double snap(double r)
{
    double t = round(r);
    if (fabs(r - t) < 1e-18 * (fabs(t) > 1 ? fabs(t) : 1)) return t;
    return r;
}

double log2(double x) { double r = log(x); return r != r || r == HUGE_VAL || r == -HUGE_VAL ? r : snap(r / M_LN2); }
double log10(double x) { double r = log(x); return r != r || r == HUGE_VAL || r == -HUGE_VAL ? r : snap(r / M_LN10); }

double log1p(double x)
{
    if (fabs(x) < 1e-7) return x - x * x / 2 + x * x * x / 3;
    return log(1 + x);
}

double expm1(double x)
{
    if (fabs(x) < 1e-7) return x + x * x / 2 + x * x * x / 6;
    return exp(x) - 1;
}

double exp2(double x)
{
    if (x == trunc(x) && fabs(x) < 30000) return pow2i((long)x);
    return exp(x * M_LN2);
}

double pow(double x, double y)
{
    double r, b, yi;
    long n;
    int neg = 0, inv;
    if (y == 0 || x == 1) return 1;
    if (x != x || y != y) return x + y;
    yi = trunc(y);
    if (x == 0) return y > 0 ? 0 : HUGE_VAL;
    if (x < 0) {
        if (yi != y) return 0.0 / 0.0;
        x = -x;
        neg = trunc(yi / 2) * 2 != yi;
    }
    if (yi == y && fabs(y) <= 4096) {
        n = (long)y;
        inv = n < 0;
        if (inv) n = -n;
        r = 1;
        b = x;
        while (n > 0) {
            if (n % 2) r = r * b;
            b = b * b;
            n = n / 2;
        }
        if (inv) r = 1 / r;
    } else r = exp(y * log(x));
    return neg ? -r : r;
}

double cbrt(double x)
{
    double a = fabs(x), r;
    if (x == 0 || x != x || a == HUGE_VAL) return x;
    r = exp(log(a) / 3);
    r = r - (r * r * r - a) / (3 * r * r);
    return x < 0 ? -r : r;
}

double hypot(double x, double y) { return sqrt(x * x + y * y); }

/* ---- trigonometry ---- */

static double sin_k(double r)            /* |r| <= pi/4 */
{
    double r2 = r * r, s = 1;
    int i;
    for (i = 26; i >= 2; i = i - 2) s = 1 - r2 / (i * (i + 1)) * s;
    return r * s;
}

static double cos_k(double r)
{
    double r2 = r * r, s = 1;
    int i;
    for (i = 25; i >= 1; i = i - 2) s = 1 - r2 / (i * (i + 1)) * s;
    return s;
}

/* x = n pi/2 + r; returns r and the quadrant n mod 4 */
static double reduce(double x, int *q)
{
    double n = round(x / M_PI_2), m;
    m = n - trunc(n / 4) * 4;
    if (m < 0) m = m + 4;
    *q = (int)m;
    return ((x - n * pio2hi) - n * pio2mid) - n * pio2lo;
}

double sin(double x)
{
    int q;
    double r;
    if (x != x || x == HUGE_VAL || x == -HUGE_VAL) return 0.0 / 0.0;
    r = reduce(x, &q);
    if (q == 0) return sin_k(r);
    if (q == 1) return cos_k(r);
    if (q == 2) return -sin_k(r);
    return -cos_k(r);
}

double cos(double x)
{
    int q;
    double r;
    if (x != x || x == HUGE_VAL || x == -HUGE_VAL) return 0.0 / 0.0;
    r = reduce(x, &q);
    if (q == 0) return cos_k(r);
    if (q == 1) return -sin_k(r);
    if (q == 2) return -cos_k(r);
    return sin_k(r);
}

double tan(double x)
{
    int q;
    double r;
    if (x != x || x == HUGE_VAL || x == -HUGE_VAL) return 0.0 / 0.0;
    r = reduce(x, &q);
    if (q % 2) return -cos_k(r) / sin_k(r);
    return sin_k(r) / cos_k(r);
}

double atan(double x)
{
    double a = fabs(x), z2, s, r;
    int inv = 0, sh = 0, i;
    if (x != x) return x;
    if (a > 1) { a = 1 / a; inv = 1; }
    if (a > 0.267949192431122706472553658494) {   /* tan(pi/12) */
        a = (a * sqrt3 - 1) / (sqrt3 + a);
        sh = 1;
    }
    z2 = a * a;
    s = 0;
    for (i = 45; i >= 1; i = i - 2) s = 1.0 / i - z2 * s;
    r = a * s;
    if (sh) r = r + M_PI / 6;
    if (inv) r = M_PI_2 - r;
    return x < 0 ? -r : r;
}

double atan2(double y, double x)
{
    if (x != x || y != y) return x + y;
    if (x > 0) return atan(y / x);
    if (x < 0) return y >= 0 ? atan(y / x) + M_PI : atan(y / x) - M_PI;
    if (y > 0) return M_PI_2;
    if (y < 0) return -M_PI_2;
    return 0;
}

double asin(double x) { return atan2(x, sqrt((1 - x) * (1 + x))); }
double acos(double x) { return atan2(sqrt((1 - x) * (1 + x)), x); }

double sinh(double x)
{
    double e;
    if (fabs(x) < 1e-7) return x + x * x * x / 6;
    e = exp(x);
    return (e - 1 / e) / 2;
}

double cosh(double x)
{
    double e = exp(x);
    return (e + 1 / e) / 2;
}

double tanh(double x)
{
    double e;
    if (x > 30) return 1;
    if (x < -30) return -1;
    if (fabs(x) < 1e-7) return x - x * x * x / 3;
    e = exp(2 * x);
    return (e - 1) / (e + 1);
}

double asinh(double x)
{
    double a = fabs(x), r = log(a + sqrt(a * a + 1));
    return x < 0 ? -r : r;
}

double acosh(double x) { return log(x + sqrt(x * x - 1)); }
double atanh(double x) { return log((1 + x) / (1 - x)) / 2; }

/* ---- float versions ---- */
float fabsf(float x) { return x < 0 ? -x : x; }
float floorf(float x) { return floor(x); }
float ceilf(float x) { return ceil(x); }
float truncf(float x) { return trunc(x); }
float roundf(float x) { return round(x); }
float fmodf(float x, float y) { return fmod(x, y); }
float expf(float x) { return exp(x); }
float logf(float x) { return log(x); }
float log10f(float x) { return log10(x); }
float powf(float x, float y) { return pow(x, y); }
float sinf(float x) { return sin(x); }
float cosf(float x) { return cos(x); }
float tanf(float x) { return tan(x); }
float atanf(float x) { return atan(x); }
float atan2f(float y, float x) { return atan2(y, x); }
float hypotf(float x, float y) { return hypot(x, y); }
