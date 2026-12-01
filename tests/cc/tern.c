/* targets: trivm */
/* tern.c - the native ternary builtins: __tshl (shift by trits),
 * __text (read a trit field), __tins (write one), against a
 * digit-by-digit reference when built by the host compiler. */
#include "t.h"

#ifndef __trivm__
static void dig(long v, int *t)
{
    for (int i = 0; i < 27; i++) {
        long r = ((v % 3) + 3) % 3;
        if (r == 2) r = -1;
        t[i] = (int)r;
        v = (v - r) / 3;
    }
}
static long undig(int *t, int pos, int n)
{
    long x = 0;
    for (int i = n - 1; i >= 0; i--) x = x * 3 + t[pos + i];
    return x;
}
static long __tshl(long v, long n)
{
    int a[27], b[27];
    if (n >= 27 || n <= -27) return 0;
    dig(v, a);
    for (int i = 0; i < 27; i++) b[i] = i - n >= 0 && i - n < 27 ? a[i - n] : 0;
    return undig(b, 0, 27);
}
#define __text(x, pos, len) text_ref(x, pos, len)
#define __tsum(x) tsum_ref(x)
#define __tdot(a, b) tdot_ref(a, b)
static long tsum_ref(long v)
{
    int a[27];
    long s = 0;
    dig(v, a);
    for (int i = 0; i < 27; i++) s += a[i];
    return s;
}
static long tdot_ref(long x, long y)
{
    int a[27], b[27];
    long s = 0;
    dig(x, a);
    dig(y, b);
    for (int i = 0; i < 27; i++) s += a[i] * b[i];
    return s;
}
#define __tins(x, v, pos, len) tins_ref(x, v, pos, len)
static long text_ref(long v, int pos, int len)
{
    int a[27];
    dig(v, a);
    return undig(a, pos, len);
}
static long tins_ref(long x, long v, int pos, int len)
{
    int a[27], b[27];
    dig(x, a);
    dig(v, b);
    for (int i = 0; i < len; i++) a[pos + i] = b[i];
    return undig(a, 0, 27);
}
#endif

static long vals[] = { 0, 1, -1, 13, -13, 9841, -9841, 9842, 1234567, -7654321,
    3812798742493L, -3812798742493L, 1000000000000L, -2541865828329L };

int main(void)
{
    int n = sizeof vals / sizeof vals[0];
    long s = 0;
    for (int i = 0; i < n; i++) {
        long x = vals[i], y = vals[(i + 3) % n];
        for (long k = -27; k <= 27; k += 4) s = (s * 7 + (__tshl(x, k)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tshl(x, 1)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tshl(x, -2)) % 1000003) % 1000000007L;
        s = (s * 7 + (__text(x, 0, 9)) % 1000003) % 1000000007L;
        s = (s * 7 + (__text(x, 9, 9)) % 1000003) % 1000000007L;
        s = (s * 7 + (__text(x, 18, 9)) % 1000003) % 1000000007L;
        s = (s * 7 + (__text(x, 5, 3)) % 1000003) % 1000000007L;
        s = (s * 7 + (__text(x, 0, 27)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tins(x, y, 0, 9)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tins(x, y, 13, 7)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tins(x, -1, 20, 7)) % 1000003) % 1000000007L;
        s = (s * 7 + (__tins(x, y + 1, 26, 1)) % 1000003) % 1000000007L;
        show("x", __text(x, 9, 9));
        show("sum", __tsum(x));
        show("dot", __tdot(x, y));
    }
    show("tshl", __tshl(13, 2));
    show("tshr", __tshl(13, -1));
    show("sum", s);
    return 0;
}
