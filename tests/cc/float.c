/* float.c - float and double. trivm's floats are ternary and the host's
 * are binary, so the checks print integers, truth values and values
 * rounded far from a rounding boundary. */
#include "t.h"

struct pt { double x, y; float w; int tag; };

static double sq(double x) { return x * x; }
static float halff(float x) { return x / 2; }
static double mix(int a, float b, double c, long long d) { return a + b + c + d; }
static struct pt mid(struct pt a, struct pt b)
{
    struct pt r;
    r.x = (a.x + b.x) / 2;
    r.y = (a.y + b.y) / 2;
    r.w = a.w + b.w;
    r.tag = a.tag + b.tag;
    return r;
}

static double newton_sqrt(double v)
{
    double x = v > 1 ? v : 1;
    for (int i = 0; i < 60; i++) x = (x + v / x) / 2;
    return x;
}

static long r3(double x) { return (long)(x * 1000 + (x < 0 ? -0.5 : 0.5)); }

static double k1 = 1.0 / 4 + 2 * 3;              /* folded at compile time */
static double ktab[] = { 1.5, -2, 1e10, -1e-3, 7 };
static float kf = 2.75f;

int main(void)
{
    double a = 1.5, b = 2, z = 0, nan;
    float f = 2.5f, g;
    int i = 7;
    unsigned u = 4000000000u;
    long long ll;

    show("add", r3(a + b));
    show("sub", r3(a - b));
    show("mul", r3(a * b * i));
    show("div", r3(7.0 / 2 * 2));
    show("mixed", r3(i / 2 + i / 2.0));
    show("neg", r3(-a));
    show("int", (long)(-3.7));
    show("int2", (long)3.999);
    show("uint", (long)(double)u);
    show("back", (long)(unsigned)(double)u);
    show("char", (char)65.9);
    ll = (long long)1e15 + 1;
    show("ll", (long)(ll % 1000));
    show("ll2", (long)((double)(1LL << 40) / 1024));
    ll = -123456789012345LL;
    a = ll;
    show("ll3", (long)(a / 1000));
    ll = (long long)(a * 2);
    show("ll4", (long)(ll / 1000000));
    show("sqrt2", r3(newton_sqrt(2) * 1000));
    show("sq", r3(sq(1.3)));
    show("halff", r3(halff(5)));
    show("mix", r3(mix(1, 2.5f, 3.25, 10LL)));
    show("k1", r3(k1));
    show("ktab", r3(ktab[0] + ktab[1] + ktab[2] / 1e10 + ktab[3] + ktab[4]));
    show("kf", r3(kf));

    /* comparisons, including NaN: unordered makes every test but != false */
    nan = z / z;
    show("lt", (a < b) * 100 + (b < a) * 10 + (a < a));
    show("le", (a <= b) * 100 + (b <= a) * 10 + (a <= a));
    show("gt", (a > b) * 100 + (b > a) * 10 + (a > a));
    show("ge", (a >= b) * 100 + (b >= a) * 10 + (a >= a));
    show("eq", (a == b) * 10 + (a == a));
    show("ne", (a != b) * 10 + (a != a));
    show("nan", (nan < 1) + (nan <= 1) * 2 + (nan > 1) * 4 + (nan >= 1) * 8 + (nan == nan) * 16 + (nan != nan) * 32);
    show("nanif", nan ? 1 : 0);
    if (nan < 1 || nan > 1 || nan == 1) show("bad", 1);
    if (!(nan != nan)) show("bad", 2);
    show("truth", (z ? 1 : 0) + (a ? 10 : 0) + (!z) * 100 + (!a) * 1000);
    show("and", (a && z) + (a || z) * 10);

    /* assignment operators and ++/-- */
    a = 1;
    a += 2;
    a *= 3;
    a -= 0.5;
    a /= 2;
    show("opeq", r3(a));
    i = 10;
    i += 2.75;
    show("iopeq", i);
    i *= 1.5;
    show("iopeq2", i);
    f = 1;
    f *= 3;
    f++;
    ++f;
    f--;
    show("fops", r3(f));
    g = f++;
    show("fpost", r3(g) * 10000 + r3(f));
    a = 5;
    b = a++;
    show("dpost", r3(b) * 10000 + r3(a));
    b = --a;
    show("dpre", r3(b) * 10000 + r3(a));
    double arr[4];
    double *p = arr;
    for (i = 0; i < 4; i++) arr[i] = i * 1.5;
    p[2] += 10;
    show("arr", r3(arr[0] + arr[1] + arr[2] + arr[3]));
    *p++ = 9;
    show("ptr", r3(arr[0] + *p));

    /* structs and conditionals */
    struct pt s1 = { 1, 2, 0.5f, 3 }, s2 = { 3, 6, 1.5f, 4 }, m;
    m = mid(s1, s2);
    show("mid", r3(m.x) + r3(m.y) * 10000);
    show("midw", r3(m.w) * 100 + m.tag);
    s1.x *= 4;
    show("memb", r3(s1.x));
    show("cond", r3(i > 3 ? 1.5 : 2));
    show("cond2", r3(i < 3 ? 1.5f : a));

    /* float <-> double precision: 0.1 is inexact in both, but the
     * difference between the two roundings is tiny */
    f = 0.1f;
    a = 0.1;
    show("fd", (f - a) * 1e6 < 0.01 && (f - a) * 1e6 > -0.01);
    show("sizes", sizeof(double) == 2 * sizeof(float));
    return 0;
}
