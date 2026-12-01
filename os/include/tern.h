/* tern.h - the machine's ternary operations under portable names
 * (docs/ARCH.md step C3). A value is a word of 27 balanced trits,
 * trit i of x being x's i-th balanced-ternary digit:
 *
 *   t_sum(x)            the sum of x's 27 trits
 *   t_dot(a, b)         sum of a_i * b_i over the 27 trit pairs
 *   t_mul(a, b)         tritwise product (ternary xnor)
 *   t_min(a, b)         tritwise minimum (ternary and)
 *   t_max(a, b)         tritwise maximum (ternary or)
 *   t_shl(x, n)         x shifted by n trits; n < 0 shifts right,
 *                       rounding (the dropped trits are balanced)
 *   t_ext(x, pos, len)  the trit field pos..pos+len-1 of x
 *   t_ins(x, v, pos, len)  x with that field replaced by v's low trits
 *
 * pos and len are constants with 0 <= pos, 1 <= len, pos + len <= 27.
 * On trivm each is one instruction (the builtins of docs/TOOLCHAIN.md);
 * elsewhere they are the plain C below: exact, the same integers as
 * trivm's for every word, and slow (a loop over the trits). The C
 * needs a long of at least 43 bits (3^27 < 2^43): an LP64 machine.
 * tests/arch/tern.sh checks it on the host. */
#ifndef _TERN_H
#define _TERN_H

#if defined(__trivm__)
#include "arch/trivm/tern.h"
#else

#define T_TRITS 27

static inline long t__p3(int k)          /* 3^k, 0 <= k <= 27 */
{
    long p = 1;
    while (k-- > 0) p *= 3;
    return p;
}

static inline long t__bmod(long v, long m)   /* v mod m in -(m-1)/2..(m-1)/2 */
{
    long r = v % m, h = (m - 1) / 2;
    if (r > h) r -= m;
    else if (r < -h) r += m;
    return r;
}

/* the word x is: its low 27 balanced trits */
static inline long t__word(long x) { return t__bmod(x, t__p3(T_TRITS)); }

/* op 0: product, 1: minimum, 2: maximum, of each trit pair */
static inline long t__wise(long a, long b, int op)
{
    long r = 0, p = 1;
    a = t__word(a);
    b = t__word(b);
    for (int i = 0; i < T_TRITS; i++, p *= 3) {
        long x = t__bmod(a, 3), y = t__bmod(b, 3);
        r += (op == 0 ? x * y : op == 1 ? (x < y ? x : y) : (x > y ? x : y)) * p;
        a = (a - x) / 3;
        b = (b - y) / 3;
    }
    return r;
}

static inline long t_mul(long a, long b) { return t__wise(a, b, 0); }
static inline long t_min(long a, long b) { return t__wise(a, b, 1); }
static inline long t_max(long a, long b) { return t__wise(a, b, 2); }

static inline long t_dot(long a, long b)
{
    long s = 0;
    a = t__word(a);
    b = t__word(b);
    for (int i = 0; i < T_TRITS; i++) {
        long x = t__bmod(a, 3), y = t__bmod(b, 3);
        s += x * y;
        a = (a - x) / 3;
        b = (b - y) / 3;
    }
    return s;
}

static inline long t_sum(long x) { return t_dot(x, (t__p3(T_TRITS) - 1) / 2); }

static inline long t_shl(long x, long n)
{
    x = t__word(x);
    if (n >= T_TRITS || n <= -T_TRITS) return 0;
    if (n > 0) return t__bmod(x, t__p3(T_TRITS - (int)n)) * t__p3((int)n);
    if (n < 0) return (x - t__bmod(x, t__p3((int)-n))) / t__p3((int)-n);
    return x;
}

static inline long t_ext(long x, int pos, int len)
{
    x = t__word(x);
    if (pos) x = (x - t__bmod(x, t__p3(pos))) / t__p3(pos);
    return len >= T_TRITS ? x : t__bmod(x, t__p3(len));
}

static inline long t_ins(long x, long v, int pos, int len)
{
    long f = len >= T_TRITS ? t__word(v) : t__bmod(v, t__p3(len));
    x = t__word(x);
    return x + (f - t_ext(x, pos, len)) * t__p3(pos);
}

#endif
#endif
