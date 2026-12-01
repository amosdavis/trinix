/* fpops.c - float and double on a binary machine: every operator,
 * comparison and conversion over edge values (zeros, subnormals,
 * infinities, NaN, the ends of each integer type), constants folded by
 * the compiler against the same values computed at run time, ++, --,
 * compound assignment, static initializers, arguments in registers and
 * on the stack, variadic doubles, struct members and results. Results
 * are printed as bits; a NaN prints as "nan" (its payload and sign are
 * the machine's own). Conversions whose result C leaves undefined (NaN
 * or out of range to an integer) are not here; fpsat.c checks
 * riscv64's own answer for those. */
#include <stdarg.h>
#include "../../cc/t.h"

union dbits { double d; unsigned long u; };
union fbits { float f; unsigned int u; };

static void phex(unsigned long v, int n)
{
    for (int i = n - 1; i >= 0; i--) putchar("0123456789abcdef"[(v >> (4 * i)) % 16]);
}

static void pn(long v)
{
    pnum(v);
    putchar(' ');
}

static void pd(double d)
{
    union dbits b;
    b.d = d;
    if (d != d) pstr("nan");
    else phex(b.u, 16);
    putchar(' ');
}

static void pf(float f)
{
    union fbits b;
    b.f = f;
    if (f != f) pstr("nan");
    else phex(b.u, 8);
    putchar(' ');
}

static double dv[] = { 0.0, -0.0, 1.0, -1.0, 0.1, -2.5, 3.0, 1e308, -1e308, 2.2250738585072014e-308,
                       4.9406564584124654e-324, -1.5e-320, 1.7976931348623157e308, 9007199254740993.0,
                       0.3333333333333333, 1e-300, 123456.789, 1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0 };
#define ND (int)(sizeof dv / sizeof dv[0])
static float fv[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0.1f, -2.5f, 3.0f, 3.4028235e38f, 1.17549435e-38f,
                      1.4e-45f, 16777217.0f, 1e-30f, 1.0f / 0.0f, -1.0f / 0.0f, 0.0f / 0.0f };
#define NF (int)(sizeof fv / sizeof fv[0])

static void arith(void)
{
    volatile double a, b;
    volatile float x, y;
    for (int i = 0; i < ND; i++) {
        for (int j = 0; j < ND; j++) {
            a = dv[i];
            b = dv[j];
            pd(a + b); pd(a - b); pd(a * b); pd(a / b);
            pn(a == b); pn(a != b); pn(a < b); pn(a <= b); pn(a > b); pn(a >= b);
            pn(!(a < b)); pn(!(a >= b));
            if (a < b) putchar('L'); else putchar('-');
            if (a >= b) putchar('G'); else putchar('-');
            if (a == b && b == a) putchar('E'); else putchar('-');
            if (a != b || a != a) putchar('N'); else putchar('-');
            putchar('\n');
        }
        a = dv[i];
        pd(-a); pn(!a); pn(a ? 1 : 0); pn(a && 1); pn(a || 0);
        pf((float)a); pd((double)(float)a);
        if (a) putchar('T'); else putchar('F');
        putchar('\n');
    }
    for (int i = 0; i < NF; i++) {
        for (int j = 0; j < NF; j++) {
            x = fv[i];
            y = fv[j];
            pf(x + y); pf(x - y); pf(x * y); pf(x / y);
            pn(x == y); pn(x < y); pn(x <= y); pn(x > y);
            pd(x * (double)y);
            putchar('\n');
        }
        x = fv[i];
        pf(-x); pn(!x); pd(x);
        putchar('\n');
    }
}

/* to and from integers: values inside each type's range */
static void ints(void)
{
    static double toi[] = { 0.0, -0.0, 0.5, -0.5, 0.9999, -0.9999, 1.5, -1.5, 2.5, 127.9, -128.9, 255.9,
                            32767.5, -32768.5, 65535.9, 2147483647.9, -2147483648.9, 4294967295.9,
                            9.2233720368547748e18, -9.2233720368547758e18, 1.8446744073709550e19, 1e15 + 0.5 };
    static long ls[] = { 0, 1, -1, 2147483647, -2147483647 - 1, 9007199254740993L, -9007199254740993L,
                         9223372036854775807L, -9223372036854775807L - 1, 4611686018427387905L,
                         16777217, -16777217, 33554435, 123456789123L };
    static unsigned long us[] = { 0, 1, 4294967295UL, 9223372036854775808UL, 18446744073709551615UL,
                                  9223372036854777856UL, 9223372036854777857UL, 18446744073709549568UL,
                                  16777217UL };
    volatile double d;
    volatile float f;
    for (int i = 0; i < (int)(sizeof toi / sizeof toi[0]); i++) {
        d = toi[i];
        f = (float)d;
        pn((long)d); pn(d >= 0 && d < 18446744073709551616.0 ? (long)(unsigned long)d : -7);
        if (d > -2147483649.0 && d < 2147483648.0) pn((int)d);
        if (f > -2147483649.0f && f < 2147483648.0f) pn((int)f);
        if (d > -1.0 && d < 4294967296.0) pn((unsigned)d);
        if (d > -32769.0 && d < 32768.0) pn((short)d);
        if (d > -1.0 && d < 65536.0) pn((unsigned short)d);
        if (d > -129.0 && d < 128.0) pn((signed char)d);
        if (d > -1.0 && d < 256.0) pn((unsigned char)d);
        pn((_Bool)d);
        putchar('\n');
    }
    for (int i = 0; i < (int)(sizeof ls / sizeof ls[0]); i++) {
        volatile long v = ls[i];
        volatile int w = (int)v;
        volatile unsigned uw = (unsigned)v;
        pd((double)v); pf((float)v); pd((double)w); pf((float)w); pd((double)uw); pf((float)uw);
        putchar('\n');
    }
    for (int i = 0; i < (int)(sizeof us / sizeof us[0]); i++) {
        volatile unsigned long v = us[i];
        pd((double)v); pf((float)v);
        d = (double)v;
        if (d < 18446744073709551616.0) phex((unsigned long)d, 16);
        putchar('\n');
    }
    volatile char c = 200;
    volatile signed char sc = -100;
    volatile short sh = -30000;
    volatile unsigned short ush = 60000;
    volatile _Bool bo = 1;
    pd(c); pd(sc); pd(sh); pd(ush); pd(bo); pf(c); pf(sc); pf(sh); pf(ush);
    putchar('\n');
}

/* ++, --, op= through every kind of lvalue */
struct holder { int tag; double d; float f; double arr[3]; };
static double gd = 1.25;
static float gf = -0.75f;

static void lvalues(void)
{
    struct holder h, *p = &h;
    double loc = 0.5, arr[4] = { 1, 2, 3, 4 };
    float fl = 2.5f;
    int i = 7;
    char ch = 'A';
    unsigned long ul = 10;
    h.d = 3.5; h.f = 1.5f; h.arr[1] = -2;
    pd(loc++); pd(loc); pd(++loc); pd(loc--); pd(--loc);
    pf(fl++); pf(--fl); pd(gd++); pd(gd); pf(gf--); pf(gf);
    pd(p->d++); pd(++p->d); pf(p->f--); pd(arr[2]++); pd(++arr[3]); pd(--p->arr[1]);
    putchar('\n');
    loc += 1.5; pd(loc); loc -= i; pd(loc); loc *= 3; pd(loc); loc /= 0.25; pd(loc);
    fl += 0.1; pf(fl); fl *= fl; pf(fl); fl -= 1e10; pf(fl);
    i += 2.7; pn(i); i *= 1.5; pn(i); i /= 0.3; pn(i); i -= 0.5; pn(i);
    ch += 1.9; pn(ch); ul *= 2.5; pn((long)ul);
    p->d += 1; pd(h.d); p->arr[0] = 0; p->arr[0] -= 0.125; pd(h.arr[0]); arr[1] /= 3; pd(arr[1]);
    gd *= -2; pd(gd); gf /= 3; pf(gf);
    putchar('\n');
}

/* constants folded by trc against the same operations at run time */
static double kd[] = { 1.0 / 3, 2.0 / 3 * 3, 1e308 * 10, -1e308 * 10, 0.1 + 0.2, 1e-320 / 1e10, 5e-324 / 2,
                       3 * 5e-324 / 2, 7.0 - 7.0, -0.0 * 1, (double)(float)0.1, (double)9007199254740993L,
                       (double)18446744073709551615UL, (float)1e40, (float)1e-50, 1e23, 8.98846567431158e307 * 2,
                       (double)(1L << 62), 1.0 / 3.0 * 3.0 - 1, 4.35, 2.675, 0.1f, (long)-2.9, (unsigned char)250.7 };
static float kf[] = { 1.0f / 3, 0.1f + 0.2f, 3.4028235e38f * 2, 1e-45f / 2, (float)16777217, (float)0.1, 1e-40f };
static int ki[] = { (int)2.9, (int)-2.9, (char)65.9, (short)-3.99, (int)1e9, (_Bool)0.1, (_Bool)-0.0,
                    (int)(0.1 + 0.2 == 0.3), (int)(1.0 < 2.0), (int)(float)1e9, (unsigned)4e9 > 3e9 };
static long kl[] = { (long)1e18, (long)-9.2233720368547758e18, (long)(unsigned long)1.8e19, (long)(9007199254740993.0) };
struct fs { char c; double d; float f; int i; };
static struct fs ks = { 'x', -1.5, 0.25f, 3 };
static long double kld = 1.0L / 7;

static void consts(void)
{
    volatile double one = 1, three = 3, big = 1e308, tiny = 1e-320, d5 = 5e-324;
    volatile float fone = 1, fthree = 3;
    for (int i = 0; i < (int)(sizeof kd / sizeof kd[0]); i++) pd(kd[i]);
    putchar('\n');
    pd(one / three); pd(big * 10); pd(tiny / 1e10); pd(d5 / 2); pd(3 * d5 / 2); pd(0.1 + 0.2);
    pf(fone / fthree); pf(fone / 0.0f); pf((float)(one / three));
    putchar('\n');
    for (int i = 0; i < (int)(sizeof kf / sizeof kf[0]); i++) pf(kf[i]);
    for (int i = 0; i < (int)(sizeof ki / sizeof ki[0]); i++) pn(ki[i]);
    for (int i = 0; i < (int)(sizeof kl / sizeof kl[0]); i++) phex(kl[i], 16);
    putchar('\n');
    pn(ks.c); pd(ks.d); pf(ks.f); pn(ks.i); pd(kld); pn(sizeof(double)); pn(sizeof(float));
    pn(sizeof(struct fs));
    putchar('\n');
}

/* calls: many arguments (some on the stack), mixed, variadic, struct */
static double many(double a, float b, int c, double d, float e, long f, double g, float h, double i,
                   double j, float k, double l)
{
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 + i * 9 + j * 10 + k * 11 + l * 12;
}

static float fmany(float a, float b, float c, float d, float e, float f, float g, float h, float i, float j)
{
    return a - b + c - d + e - f + g - h + i - j;
}

static double vsum(int n, ...)
{
    va_list ap;
    double s = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        if (i % 3 == 2) s += va_arg(ap, int);
        else s += va_arg(ap, double);
    }
    va_end(ap);
    return s;
}

struct pt { double x, y; };
struct pt3 { float x, y, z; };
static struct pt mid(struct pt a, struct pt b) { struct pt r; r.x = (a.x + b.x) / 2; r.y = (a.y + b.y) / 2; return r; }
static struct pt3 scale(struct pt3 p, float s) { p.x *= s; p.y *= s; p.z *= s; return p; }
static double twice(double x) { return 2 * x; }
static float half(float x) { return x / 2; }
static double apply(double (*fn)(double), double x) { return fn(x); }

static void calls(void)
{
    float fl = 0.5f;
    pd(many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12));
    pd(many(0.1, 0.2f, -3, 1e10, 1e-10f, -6, 7.5, -8.5f, 9e100, 1e-300, 1.0f / 3, -0.0));
    pf(fmany(1, 2, 3, 4, 5, 6, 7, 8, 9.5f, 10.25f));
    pd(vsum(7, 1.5, 2.25, 3, 0.125, fl, -4, 1e300));
    struct pt a = { 1, 2 }, b = { 4, -6 }, m = mid(a, b);
    pd(m.x); pd(m.y);
    struct pt3 q = { 1, 2, 3 }, r = scale(q, 0.5f);
    pf(r.x); pf(r.y); pf(r.z);
    pd(apply(twice, 21.5)); pf(half(fl)); pd(apply(twice, half(3)));
    putchar('\n');
}

int main(void)
{
    arith();
    ints();
    lvalues();
    consts();
    calls();
    return 0;
}
