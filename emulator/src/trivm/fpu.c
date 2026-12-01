/* fpu.c - ternary floating point (docs/ISA.md, "Floating point").
 *
 * Every operation forms its exact result as a ratio num/den × 3^e of
 * nonnegative integers (a small fixed bignum), then rounds once with
 * fv_round. Formats: float P = 21 mantissa trits, exponent limit 364;
 * double P = 45, limit 9841. The largest exponent holds the specials.
 */
#include "fpu.h"
#include <string.h>

typedef unsigned __int128 u128;
typedef __int128 i128;

/* ---- bignum: little-endian base-2^32 magnitude ---- */

#define NL 12
typedef struct { uint32_t d[NL]; } BN;

static void bn_set(BN *a, u128 v)
{
    memset(a, 0, sizeof *a);
    for (int i = 0; i < 4; i++) { a->d[i] = (uint32_t)v; v >>= 32; }
}

static void bn_mul32(BN *a, uint32_t m)
{
    uint64_t c = 0;
    for (int i = 0; i < NL; i++) {
        c += (uint64_t)a->d[i] * m;
        a->d[i] = (uint32_t)c;
        c >>= 32;
    }
}

static void bn_mulpow3(BN *a, int k)
{
    while (k >= 20) { bn_mul32(a, 3486784401u); k -= 20; }   /* 3^20 */
    uint32_t m = 1;
    while (k-- > 0) m *= 3;
    bn_mul32(a, m);
}

static void bn_mul(BN *r, const BN *a, const BN *b)
{
    BN t;
    memset(&t, 0, sizeof t);
    for (int i = 0; i < NL; i++) {
        uint64_t c = 0;
        if (!a->d[i]) continue;
        for (int j = 0; i + j < NL; j++) {
            c += (uint64_t)a->d[i] * b->d[j] + t.d[i + j];
            t.d[i + j] = (uint32_t)c;
            c >>= 32;
        }
    }
    *r = t;
}

static void bn_add(BN *a, const BN *b)
{
    uint64_t c = 0;
    for (int i = 0; i < NL; i++) {
        c += (uint64_t)a->d[i] + b->d[i];
        a->d[i] = (uint32_t)c;
        c >>= 32;
    }
}

static void bn_sub(BN *a, const BN *b)            /* a >= b */
{
    int64_t c = 0;
    for (int i = 0; i < NL; i++) {
        c += (int64_t)a->d[i] - b->d[i];
        a->d[i] = (uint32_t)c;
        c = c < 0 ? -1 : 0;
    }
}

static int bn_cmp(const BN *a, const BN *b)
{
    for (int i = NL - 1; i >= 0; i--)
        if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}

static int bn_bits(const BN *a)
{
    for (int i = NL - 1; i >= 0; i--)
        if (a->d[i]) return i * 32 + 32 - __builtin_clz(a->d[i]);
    return 0;
}

static void bn_shl(BN *r, const BN *a, int n)
{
    int w = n / 32, b = n % 32;
    memset(r, 0, sizeof *r);
    for (int i = NL - 1; i >= w; i--) {
        uint64_t v = (uint64_t)a->d[i - w] << b;
        if (b && i - w - 1 >= 0) v |= a->d[i - w - 1] >> (32 - b);
        r->d[i] = (uint32_t)v;
    }
}

/* q = floor(a / b), a = a mod b; q must fit 128 bits */
static u128 bn_divmod(BN *a, const BN *b)
{
    u128 q = 0;
    int n = bn_bits(a) - bn_bits(b);
    BN t;
    for (int i = n; i >= 0; i--) {
        bn_shl(&t, b, i);
        if (bn_cmp(&t, a) <= 0) { bn_sub(a, &t); q |= (u128)1 << i; }
    }
    return q;
}

/* ---- formats ---- */

typedef struct { int P, emax; } Fmt;
static const Fmt FMT_F = {21, 364}, FMT_D = {45, 9841};

static u128 pow3u(int k) { u128 v = 1; while (k-- > 0) v *= 3; return v; }

static i128 bal_low(i128 x, int n)          /* low n trits, balanced */
{
    i128 m = (i128)pow3u(n), h = (m - 1) / 2, r = x % m;
    if (r > h) r -= m;
    if (r < -h) r += m;
    return r;
}

FV fv_unpack(i128 x, int dbl)
{
    const Fmt *f = dbl ? &FMT_D : &FMT_F;
    FV v;
    i128 m = bal_low(x, f->P), E = (x - m) / (i128)pow3u(f->P);
    v.sign = m < 0 ? -1 : 1;
    v.m = (u128)(m < 0 ? -m : m);
    v.e = (int64_t)E - (f->P - 1);
    if (E == f->emax) v.cls = m == 0 ? FV_NAN : FV_INF;
    else v.cls = m == 0 ? FV_ZERO : FV_NUM;
    return v;
}

i128 fv_pack(FV v, int dbl)
{
    const Fmt *f = dbl ? &FMT_D : &FMT_F;
    i128 base = (i128)pow3u(f->P);
    switch (v.cls) {
    case FV_ZERO: return 0;
    case FV_NAN: return (i128)f->emax * base;
    case FV_INF: return (i128)f->emax * base + v.sign;
    }
    return (i128)(v.e + f->P - 1) * base + (i128)v.sign * (i128)v.m;
}

static FV mk(int cls, int sign)
{
    FV v;
    v.cls = cls;
    v.sign = sign;
    v.m = 0;
    v.e = 0;
    return v;
}

/* round sign × num/den × 3^e0 (num > 0) to format f */
static FV fv_round(int sign, const BN *num, const BN *den, int64_t e0, int dbl)
{
    const Fmt *f = dbl ? &FMT_D : &FMT_F;
    BN lim, a, b, t;
    /* result exponent e = e0 - k for the largest k with
     * num × 3^k / den < (3^P + 1) / 2, i.e. the finest scale at which
     * the rounded mantissa still fits P trits */
    bn_set(&lim, pow3u(f->P) + 1);
    bn_mul(&lim, &lim, den);
    int k = (int)((double)(f->P) - (bn_bits(num) - bn_bits(den)) * 0.6309);
    for (int dir = 0;;) {
        /* test(k): 2 num 3^max(k,0) < lim 3^max(-k,0) */
        a = *num;
        bn_mul32(&a, 2);
        t = lim;
        if (k >= 0) bn_mulpow3(&a, k); else bn_mulpow3(&t, -k);
        int ok = bn_cmp(&a, &t) < 0;
        if (ok) { if (dir < 0) break; dir = 1; k++; }
        else { if (dir > 0) { k--; break; } dir = -1; k--; }
    }
    a = *num;
    b = *den;
    if (k >= 0) bn_mulpow3(&a, k); else bn_mulpow3(&b, -k);
    u128 q = bn_divmod(&a, &b);
    bn_mul32(&a, 2);
    int c = bn_cmp(&a, &b);
    if (c > 0 || (c == 0 && (q & 1))) q++;
    u128 mmax = (pow3u(f->P) - 1) / 2;
    if (q > mmax) q = mmax;
    int64_t e = e0 - k, E = e + f->P - 1;
    if (E >= f->emax) return mk(FV_INF, sign);
    if (E < -f->emax || q == 0) return mk(FV_ZERO, 1);
    FV v;
    v.cls = FV_NUM;
    v.sign = sign;
    v.m = q;
    v.e = e;
    return v;
}

static FV round_m(int sign, u128 m, int64_t e, int dbl)
{
    BN n, one;
    bn_set(&n, m);
    bn_set(&one, 1);
    if (!m) return mk(FV_ZERO, 1);
    return fv_round(sign, &n, &one, e, dbl);
}

/* trit length of a finite value: m × 3^e lies near 3^L */
static int64_t tlen(FV a)
{
    int n = 0;
    for (u128 m = a.m; m; m /= 3) n++;
    return n + a.e;
}

FV fv_add(FV a, FV b, int dbl)
{
    if (a.cls == FV_NAN || b.cls == FV_NAN) return mk(FV_NAN, 1);
    if (a.cls == FV_INF && b.cls == FV_INF) return a.sign == b.sign ? a : mk(FV_NAN, 1);
    if (a.cls == FV_INF) return a;
    if (b.cls == FV_INF) return b;
    if (a.cls == FV_ZERO) return b.cls == FV_ZERO ? b : round_m(b.sign, b.m, b.e, dbl);
    if (b.cls == FV_ZERO) return round_m(a.sign, a.m, a.e, dbl);
    if (tlen(a) < tlen(b)) { FV t = a; a = b; b = t; }
    int P = dbl ? FMT_D.P : FMT_F.P;
    if (tlen(a) - tlen(b) > P + 3) return round_m(a.sign, a.m, a.e, dbl);
    /* align to the smaller exponent */
    int64_t e = a.e < b.e ? a.e : b.e;
    BN x, y, one;
    bn_set(&x, a.m);
    bn_set(&y, b.m);
    bn_mulpow3(&x, (int)(a.e - e));
    bn_mulpow3(&y, (int)(b.e - e));
    int sign = a.sign;
    if (a.sign == b.sign) bn_add(&x, &y);
    else {
        int c = bn_cmp(&x, &y);
        if (c == 0) return mk(FV_ZERO, 1);
        if (c < 0) { BN t = x; x = y; y = t; sign = b.sign; }
        bn_sub(&x, &y);
    }
    bn_set(&one, 1);
    return fv_round(sign, &x, &one, e, dbl);
}

FV fv_neg(FV a) { a.sign = -a.sign; return a; }

FV fv_mul(FV a, FV b, int dbl)
{
    int sign = a.sign * b.sign;
    if (a.cls == FV_NAN || b.cls == FV_NAN) return mk(FV_NAN, 1);
    if (a.cls == FV_INF || b.cls == FV_INF)
        return (a.cls == FV_ZERO || b.cls == FV_ZERO) ? mk(FV_NAN, 1) : mk(FV_INF, sign);
    if (a.cls == FV_ZERO || b.cls == FV_ZERO) return mk(FV_ZERO, 1);
    BN x, y, one;
    bn_set(&x, a.m);
    bn_set(&y, b.m);
    bn_mul(&x, &x, &y);
    bn_set(&one, 1);
    return fv_round(sign, &x, &one, a.e + b.e, dbl);
}

FV fv_div(FV a, FV b, int dbl)
{
    int sign = a.sign * b.sign;
    if (a.cls == FV_NAN || b.cls == FV_NAN) return mk(FV_NAN, 1);
    if (a.cls == FV_INF) return b.cls == FV_INF ? mk(FV_NAN, 1) : mk(FV_INF, sign);
    if (b.cls == FV_INF) return mk(FV_ZERO, 1);
    if (b.cls == FV_ZERO) return a.cls == FV_ZERO ? mk(FV_NAN, 1) : mk(FV_INF, a.sign);
    if (a.cls == FV_ZERO) return a;
    BN x, y;
    bn_set(&x, a.m);
    bn_set(&y, b.m);
    return fv_round(sign, &x, &y, a.e - b.e, dbl);
}

FV fv_sqrt(FV a, int dbl)
{
    if (a.cls == FV_NAN || a.cls == FV_ZERO) return a;
    if (a.sign < 0) return mk(FV_NAN, 1);
    if (a.cls == FV_INF) return a;
    const Fmt *f = dbl ? &FMT_D : &FMT_F;
    u128 m = a.m;
    int64_t e = a.e;
    if (e % 2) { m *= 3; e -= 1; }                /* e even */
    /* s = sqrt(m × 9^k) with the largest k for which s < (3^P + 1)/2;
     * then sqrt(a) = s × 3^(e/2 - k) */
    BN n, lim, t, sq;
    bn_set(&lim, (pow3u(f->P) + 1) / 2);
    bn_mul(&lim, &lim, &lim);                     /* ((3^P + 1)/2)^2, exact
                                                   * since 3^P + 1 is even */
    int k = 0;
    for (;;) {
        bn_set(&n, m);
        bn_mulpow3(&n, 2 * k + 2);
        if (bn_cmp(&n, &lim) >= 0) break;
        k++;
    }
    bn_set(&n, m);
    bn_mulpow3(&n, 2 * k);
    /* integer square root, bit by bit */
    u128 s = 0;
    for (int i = (bn_bits(&n) + 1) / 2; i >= 0; i--) {
        u128 c = s | ((u128)1 << i);
        BN cb;
        bn_set(&cb, c);
        bn_mul(&sq, &cb, &cb);
        if (bn_cmp(&sq, &n) <= 0) s = c;
    }
    /* round: up when n > s^2 + s (n is an integer, no ties) */
    bn_set(&t, s);
    bn_mul(&sq, &t, &t);
    bn_add(&sq, &t);
    if (bn_cmp(&n, &sq) > 0) s++;
    return round_m(1, s, e / 2 - k, dbl);
}

int fv_cmp(FV a, FV b)
{
    if (a.cls == FV_NAN || b.cls == FV_NAN) return 1;
    int sa = a.cls == FV_ZERO ? 0 : a.sign, sb = b.cls == FV_ZERO ? 0 : b.sign;
    if (sa != sb) return sa < sb ? -1 : 1;
    if (sa == 0) return 0;
    int mag;                                       /* sign of |a| - |b| */
    if (a.cls == FV_INF || b.cls == FV_INF)
        mag = (a.cls == FV_INF) - (b.cls == FV_INF);
    else {
        int64_t la = tlen(a), lb = tlen(b);
        if (la - lb >= 2 || lb - la >= 2) mag = la > lb ? 1 : -1;
        else {
            int64_t e = a.e < b.e ? a.e : b.e;
            BN x, y;
            bn_set(&x, a.m);
            bn_set(&y, b.m);
            bn_mulpow3(&x, (int)(a.e - e));
            bn_mulpow3(&y, (int)(b.e - e));
            mag = bn_cmp(&x, &y);
        }
    }
    return sa * mag;
}

FV fv_from_int(int64_t v, int dbl)
{
    if (!v) return mk(FV_ZERO, 1);
    return round_m(v < 0 ? -1 : 1, (u128)(v < 0 ? -v : v), 0, dbl);
}

FV fv_convert(FV a, int dbl)
{
    if (a.cls != FV_NUM) return a;
    return round_m(a.sign, a.m, a.e, dbl);
}

int64_t fv_to_int(FV a)
{
    const int64_t max = (7625597484987LL - 1) / 2;
    if (a.cls == FV_NAN || a.cls == FV_ZERO) return 0;
    if (a.cls == FV_INF) return a.sign * max;
    u128 m = a.m;
    if (a.e >= 0) {
        for (int64_t i = 0; i < a.e; i++) {
            m *= 3;
            if (m > (u128)max) return a.sign * max;
        }
    } else {
        for (int64_t i = 0; i < -a.e && m; i++) m /= 3;
    }
    if (m > (u128)max) return a.sign * max;
    return a.sign * (int64_t)m;
}
