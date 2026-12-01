/* tfconv.c - exact conversions for ternary floating point.
 *
 * Shared by trc (real literals, constant folding) and libc (strtod,
 * printf). Written in the trc subset with integer arithmetic only, so
 * the host-built and the self-built compiler produce the same bits: no
 * unsigned types, no bit operators, no floating point, and no
 * intermediate larger than a 27-trit word.
 *
 * Formats (docs/ISA.md): float = one word, mantissa P = 21 trits,
 * exponent limit 364; double = two words (lo, hi), P = 45, limit 9841.
 * A value is M × 3^(E − P + 1); the largest E holds Inf and NaN.
 * Rounding is to nearest, ties to the even mantissa, with the same
 * "finest scale that fits" rule as the FPU, so results match it.
 */
#include <stdlib.h>
#include <string.h>

#define TF_BASE 10000L
#define TF_P3_12 531441L                 /* 3^12 */

/* nonnegative bignum, little-endian base-10000 limbs */
struct tfbn { long *d; int n, cap; };

static void bn_init(struct tfbn *a, int cap)
{
    a->d = malloc(cap * sizeof(long));
    a->cap = cap;
    a->n = 0;
}

static void bn_free(struct tfbn *a) { free(a->d); }

static void bn_grow(struct tfbn *a, int n)
{
    if (n <= a->cap) return;
    int c = n + n / 2 + 8;
    long *d = malloc(c * sizeof(long));
    if (a->n) memcpy(d, a->d, a->n * sizeof(long));
    free(a->d);
    a->d = d;
    a->cap = c;
}

static void bn_trim(struct tfbn *a)
{
    while (a->n > 0 && a->d[a->n - 1] == 0) a->n--;
}

static void bn_setl(struct tfbn *a, long v)       /* v >= 0 */
{
    a->n = 0;
    while (v > 0) {
        bn_grow(a, a->n + 1);
        a->d[a->n++] = v % TF_BASE;
        v = v / TF_BASE;
    }
}

static void bn_copy(struct tfbn *a, struct tfbn *b)
{
    bn_grow(a, b->n);
    if (b->n) memcpy(a->d, b->d, b->n * sizeof(long));
    a->n = b->n;
}

static void bn_muls(struct tfbn *a, long m)       /* 0 <= m <= 3^12 */
{
    long c = 0;
    int i;
    for (i = 0; i < a->n; i++) {
        c = c + a->d[i] * m;
        a->d[i] = c % TF_BASE;
        c = c / TF_BASE;
    }
    while (c > 0) {
        bn_grow(a, a->n + 1);
        a->d[a->n++] = c % TF_BASE;
        c = c / TF_BASE;
    }
    bn_trim(a);
}

static long bn_divs(struct tfbn *a, long m)       /* a /= m, returns a % m */
{
    long r = 0;
    int i;
    for (i = a->n - 1; i >= 0; i--) {
        r = r * TF_BASE + a->d[i];
        a->d[i] = r / m;
        r = r % m;
    }
    bn_trim(a);
    return r;
}

static void bn_mulpow(struct tfbn *a, long b, long k)   /* a *= b^k, b = 3 or 10 */
{
    if (b == 10) {
        while (k >= 4) {                          /* whole limbs */
            if (a->n) {
                bn_grow(a, a->n + 1);
                memmove(a->d + 1, a->d, a->n * sizeof(long));
                a->d[0] = 0;
                a->n++;
            }
            k = k - 4;
        }
        while (k-- > 0) bn_muls(a, 10);
        return;
    }
    while (k >= 12) { bn_muls(a, TF_P3_12); k = k - 12; }
    long m = 1;
    while (k-- > 0) m = m * 3;
    bn_muls(a, m);
}

static void bn_add(struct tfbn *a, struct tfbn *b)
{
    int n = a->n > b->n ? a->n : b->n, i;
    long c = 0;
    bn_grow(a, n + 1);
    for (i = a->n; i < n; i++) a->d[i] = 0;
    a->n = n;
    for (i = 0; i < n; i++) {
        c = c + a->d[i] + (i < b->n ? b->d[i] : 0);
        a->d[i] = c % TF_BASE;
        c = c / TF_BASE;
    }
    if (c) a->d[a->n++] = c;
}

static void bn_sub(struct tfbn *a, struct tfbn *b)  /* a >= b */
{
    long c = 0;
    int i;
    for (i = 0; i < a->n; i++) {
        c = c + a->d[i] - (i < b->n ? b->d[i] : 0);
        if (c < 0) { a->d[i] = c + TF_BASE; c = -1; }
        else { a->d[i] = c; c = 0; }
    }
    bn_trim(a);
}

static void bn_mul(struct tfbn *r, struct tfbn *a, struct tfbn *b)
{
    int i, j, n = a->n + b->n;
    struct tfbn t;
    bn_init(&t, n + 1);
    for (i = 0; i < n; i++) t.d[i] = 0;
    t.n = n;
    for (i = 0; i < a->n; i++) {
        long c = 0;
        for (j = 0; j < b->n; j++) {
            c = c + t.d[i + j] + a->d[i] * b->d[j];
            t.d[i + j] = c % TF_BASE;
            c = c / TF_BASE;
        }
        for (j = i + b->n; c > 0; j++) {
            c = c + t.d[j];
            t.d[j] = c % TF_BASE;
            c = c / TF_BASE;
        }
    }
    bn_trim(&t);
    bn_copy(r, &t);
    bn_free(&t);
}

static long bn_ndig(struct tfbn *a)                 /* decimal digits */
{
    long v, n;
    if (a->n == 0) return 0;
    n = (a->n - 1) * 4;
    for (v = a->d[a->n - 1]; v > 0; v = v / 10) n++;
    return n;
}

static int bn_cmp(struct tfbn *a, struct tfbn *b)
{
    int i;
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (i = a->n - 1; i >= 0; i--)
        if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}

/* q = floor(a / b) written as digits in `base` (3 or 10), a = a mod b */
static void bn_divq(struct tfbn *q, struct tfbn *a, struct tfbn *b, long base)
{
    struct tfbn d;
    long j = 0, c;
    q->n = 0;
    if (bn_cmp(a, b) < 0) return;
    bn_init(&d, b->n + 4);
    bn_copy(&d, b);
    while (bn_cmp(&d, a) <= 0) { bn_muls(&d, base); j++; }
    while (j-- > 0) {
        bn_divs(&d, base);                        /* exact: d = b × base^j */
        c = 0;
        while (bn_cmp(a, &d) >= 0) { bn_sub(a, &d); c++; }
        bn_muls(q, base);
        if (c) {
            if (q->n == 0) bn_setl(q, c);
            else {
                long k = 0;
                q->d[0] = q->d[0] + c;
                while (q->d[k] >= TF_BASE) {
                    q->d[k] = q->d[k] - TF_BASE;
                    if (k + 1 == q->n) { bn_grow(q, q->n + 1); q->d[q->n++] = 0; }
                    q->d[k + 1]++;
                    k++;
                }
            }
        }
    }
    bn_free(&d);
}

static long tf_pow3(int k)
{
    long v = 1;
    while (k-- > 0) v = v * 3;
    return v;
}

static long tf_ballow(long x, int n)            /* low n trits of x, balanced */
{
    long m = tf_pow3(n), h = (m - 1) / 2, r = x % m;
    if (r > h) r = r - m;
    if (r < -h) r = r + m;
    return r;
}

/* ---- raw format <-> sign, magnitude, exponent ---- */

#define TF_ZERO 0
#define TF_NUM 1
#define TF_INF 2
#define TF_NAN 3

/* unpack a raw value: returns the class; *sign, mag and *e give the
 * value sign × mag × 3^e */
static int tf_unpack(long lo, long hi, int dbl, int *sign, struct tfbn *mag, long *e)
{
    int P = dbl ? 45 : 21, i;
    long emax = dbl ? 9841 : 364, E, t[46], ml, mh;
    if (dbl) {
        mh = tf_ballow(hi, 18);
        E = (hi - mh) / tf_pow3(18);
        ml = lo;
    } else {
        mh = 0;
        ml = tf_ballow(lo, 21);
        E = (lo - ml) / tf_pow3(21);
    }
    *sign = (mh > 0 || (mh == 0 && ml > 0)) ? 1 : -1;
    if (E == emax) return (ml == 0 && mh == 0) ? TF_NAN : TF_INF;
    mag->n = 0;
    *e = E - P + 1;
    if (ml == 0 && mh == 0) return TF_ZERO;
    /* balanced trits of |M|, then Horner from the top */
    for (i = 0; i < 27; i++) {
        long r = ml % 3;
        if (r == 2 || r == -1) r = -1;
        else if (r == -2) r = 1;
        t[i] = r * *sign;
        ml = (ml - r) / 3;
    }
    for (i = 27; i < 45; i++) {
        long r = mh % 3;
        if (r == 2 || r == -1) r = -1;
        else if (r == -2) r = 1;
        t[i] = r * *sign;
        mh = (mh - r) / 3;
    }
    /* Horner from the top; a positive balanced number never goes below
     * zero on the way, so +1/-1 steps on the low limb are enough */
    for (i = 44; i >= 0; i--) {
        bn_muls(mag, 3);
        if (t[i] > 0) {
            int k = 0;
            if (mag->n == 0) { bn_grow(mag, 1); mag->d[0] = 0; mag->n = 1; }
            mag->d[0]++;
            while (mag->d[k] >= TF_BASE) {
                mag->d[k] = mag->d[k] - TF_BASE;
                if (k + 1 == mag->n) { bn_grow(mag, mag->n + 1); mag->d[mag->n++] = 0; }
                mag->d[k + 1]++;
                k++;
            }
        } else if (t[i] < 0) {
            int k = 0;
            mag->d[0]--;
            while (mag->d[k] < 0) {
                mag->d[k] = mag->d[k] + TF_BASE;
                mag->d[k + 1]--;
                k++;
            }
            bn_trim(mag);
        }
    }
    return TF_NUM;
}

void __tf_special(int cls, int sign, int dbl, long *lo, long *hi)
{
    long emax = dbl ? 9841 : 364;
    long base = dbl ? tf_pow3(18) : tf_pow3(21);
    long m = cls == TF_INF ? sign : 0;
    if (cls == TF_ZERO) { *lo = 0; *hi = 0; return; }
    if (dbl) { *lo = m; *hi = emax * base; }
    else { *lo = emax * base + m; *hi = 0; }
}

/* pack sign × q × 3^e, q < (3^P + 1)/2 */
static void tf_pack(int sign, struct tfbn *q, long e, int dbl, long *lo, long *hi)
{
    int P = dbl ? 45 : 21, i;
    long emax = dbl ? 9841 : 364, E = e + P - 1, t[46], c = 0;
    if (E >= emax) { __tf_special(TF_INF, sign, dbl, lo, hi); return; }
    if (E < -emax || q->n == 0) { *lo = 0; *hi = 0; return; }
    struct tfbn w;
    bn_init(&w, q->n + 1);
    bn_copy(&w, q);
    for (i = 0; i < P; i++) {                    /* balanced trits */
        long r = bn_divs(&w, 3) + c;
        c = 0;
        if (r >= 2) { r = r - 3; c = 1; }
        t[i] = r * sign;
    }
    bn_free(&w);
    long ml = 0, mh = 0;
    for (i = 26; i >= 0; i--) ml = ml * 3 + (i < P ? t[i] : 0);
    if (dbl) {
        for (i = 44; i >= 27; i--) mh = mh * 3 + t[i];
        *lo = ml;
        *hi = mh + E * tf_pow3(18);
    } else {
        *lo = ml + E * tf_pow3(21);
        *hi = 0;
    }
}

/* round sign × num/den × 3^e0 (num > 0) and pack it */
void __tf_round(int sign, struct tfbn *num, struct tfbn *den, long e0, int dbl, long *lo, long *hi)
{
    int P = dbl ? 45 : 21, ok, dir = 0;
    struct tfbn lim, a, b, q;
    long k;
    bn_init(&lim, den->n + 8);
    bn_init(&a, num->n + 8);
    bn_init(&b, den->n + 8);
    bn_init(&q, 16);
    /* lim = (3^P + 1) × den */
    bn_setl(&lim, 1);
    bn_mulpow(&lim, 3, P);
    bn_setl(&a, 1);
    bn_add(&lim, &a);
    bn_mul(&lim, &lim, den);
    /* the largest k with 2 num 3^k < lim: the finest scale that fits */
    k = P - (bn_ndig(num) - bn_ndig(den)) * 2096 / 1000;   /* log3(10) */
    for (;;) {
        bn_copy(&a, num);
        bn_muls(&a, 2);
        bn_copy(&b, &lim);
        if (k >= 0) bn_mulpow(&a, 3, k); else bn_mulpow(&b, 3, -k);
        ok = bn_cmp(&a, &b) < 0;
        if (ok) { if (dir < 0) break; dir = 1; k++; }
        else { k--; if (dir > 0) break; dir = -1; }
    }
    bn_copy(&a, num);
    bn_copy(&b, den);
    if (k >= 0) bn_mulpow(&a, 3, k); else bn_mulpow(&b, 3, -k);
    bn_divq(&q, &a, &b, 3);
    /* round: compare 2 × remainder with the divisor; ties to even */
    bn_muls(&a, 2);
    ok = bn_cmp(&a, &b);
    if (ok > 0 || (ok == 0 && q.n > 0 && q.d[0] % 2 == 1)) {
        bn_setl(&a, 1);
        bn_add(&q, &a);
    }
    /* clamp to the largest mantissa (3^P - 1)/2 */
    bn_setl(&a, 1);
    bn_mulpow(&a, 3, P);
    bn_divs(&a, 2);
    if (bn_cmp(&q, &a) > 0) bn_copy(&q, &a);
    tf_pack(sign, &q, e0 - k, dbl, lo, hi);
    bn_free(&lim);
    bn_free(&a);
    bn_free(&b);
    bn_free(&q);
}

/* digits d[0..nd) ('0'..'9', most significant first) × 10^dexp */
void __tf_from_dec(char *d, int nd, long dexp, int sign, int dbl, long *lo, long *hi)
{
    struct tfbn num, den;
    int i;
    bn_init(&num, nd / 4 + 4);
    bn_init(&den, 4);
    for (i = 0; i < nd; i++) {
        bn_muls(&num, 10);
        if (d[i] != '0') {
            bn_setl(&den, d[i] - '0');
            bn_add(&num, &den);
        }
    }
    if (num.n == 0) { *lo = 0; *hi = 0; bn_free(&num); bn_free(&den); return; }
    /* far outside the range: the value lies in [10^(m-1), 10^m), so
     * answer without building a huge bignum (1e99999 is HUGE_VAL) */
    long m = bn_ndig(&num) + dexp, lim = dbl ? 4697 : 175;
    if (m - 1 >= lim || m < -lim) {
        if (m < 0) { *lo = 0; *hi = 0; } else __tf_special(TF_INF, sign, dbl, lo, hi);
        bn_free(&num);
        bn_free(&den);
        return;
    }
    bn_setl(&den, 1);
    if (dexp >= 0) bn_mulpow(&num, 10, dexp); else bn_mulpow(&den, 10, -dexp);
    __tf_round(sign, &num, &den, 0, dbl, lo, hi);
    bn_free(&num);
    bn_free(&den);
}

/* a signed integer v (|v| < 3^27 / 2) */
void __tf_from_long(long v, int dbl, long *lo, long *hi)
{
    struct tfbn num, den;
    if (v == 0) { *lo = 0; *hi = 0; return; }
    bn_init(&num, 4);
    bn_init(&den, 1);
    bn_setl(&num, v < 0 ? -v : v);
    bn_setl(&den, 1);
    __tf_round(v < 0 ? -1 : 1, &num, &den, 0, dbl, lo, hi);
    bn_free(&num);
    bn_free(&den);
}

/* re-round a raw value to the other format */
void __tf_convert(long lo, long hi, int from_dbl, int to_dbl, long *rlo, long *rhi)
{
    struct tfbn m, one;
    int sign, cls;
    long e;
    bn_init(&m, 8);
    cls = tf_unpack(lo, hi, from_dbl, &sign, &m, &e);
    if (cls != TF_NUM) __tf_special(cls, sign, to_dbl, rlo, rhi);
    else {
        bn_init(&one, 1);
        bn_setl(&one, 1);
        __tf_round(sign, &m, &one, e, to_dbl, rlo, rhi);
        bn_free(&one);
    }
    bn_free(&m);
}

void __tf_neg(long lo, long hi, int dbl, long *rlo, long *rhi)
{
    if (dbl) { long mh = tf_ballow(hi, 18); *rlo = -lo; *rhi = hi - 2 * mh; }
    else { long m = tf_ballow(lo, 21); *rlo = lo - 2 * m; *rhi = 0; }
}

/* decimal digits of |value|.
 * mode 'e': nd significant digits; *dexp = decimal exponent of the
 *           first digit (value ~ d.ddd × 10^dexp).
 * mode 'f': all digits of round(|value| × 10^nd); *dexp = number of
 *           digits before the point (may be <= 0).
 * The digits go to out (NUL-terminated); out must hold the result:
 * __tf_digits_len gives a safe size. Returns the class (TF_*) and the
 * sign in *sign. */
int __tf_digits(long lo, long hi, int dbl, int mode, int nd, char *out, long *dexp, int *sign)
{
    struct tfbn m, num, den, q, t;
    long e, x, s;
    int cls, i, len;
    bn_init(&m, 8);
    cls = tf_unpack(lo, hi, dbl, sign, &m, &e);
    out[0] = 0;
    *dexp = 0;
    if (cls != TF_NUM) {
        bn_free(&m);
        if (cls == TF_ZERO) {
            if (mode == 'e') { for (i = 0; i < nd; i++) out[i] = '0'; out[nd] = 0; *dexp = 0; }
            else { out[0] = '0'; out[1] = 0; *dexp = 1 - nd; }
            *sign = 1;
        }
        return cls;
    }
    bn_init(&num, 8);
    bn_init(&den, 8);
    bn_init(&q, 8);
    bn_init(&t, 8);
    /* estimate the decimal exponent: log10(m × 3^e) */
    x = ((bn_ndig(&m) - 1) * 1000 + e * 477) / 1000;
    if (mode == 'f') s = nd; else s = nd - 1 - x;
    for (;;) {
        bn_copy(&num, &m);
        bn_setl(&den, 1);
        if (e >= 0) bn_mulpow(&num, 3, e); else bn_mulpow(&den, 3, -e);
        if (s >= 0) bn_mulpow(&num, 10, s); else bn_mulpow(&den, 10, -s);
        bn_divq(&q, &num, &den, 10);
        if (mode == 'e' && nd > 0) {
            /* the digit count is decided on the exact (floor) quotient:
             * want 10^(nd-1) <= q < 10^nd */
            bn_setl(&t, 1);
            bn_mulpow(&t, 10, nd - 1);
            if (bn_cmp(&q, &t) < 0) { x--; s++; continue; }
            bn_mulpow(&t, 10, 1);
            if (bn_cmp(&q, &t) >= 0) { x++; s--; continue; }
        }
        bn_muls(&num, 2);                        /* round half to even */
        i = bn_cmp(&num, &den);
        if (i > 0 || (i == 0 && q.n > 0 && q.d[0] % 2 == 1)) {
            bn_setl(&t, 1);
            bn_add(&q, &t);
        }
        if (mode == 'e' && nd > 0) {             /* 9.99.. rounded up to 10.0.. */
            bn_setl(&t, 1);
            bn_mulpow(&t, 10, nd);
            if (bn_cmp(&q, &t) == 0) { bn_divs(&q, 10); x++; }
        }
        break;
    }
    /* q to decimal text */
    len = 0;
    if (q.n == 0) out[len++] = '0';
    else {
        char tmp[8];
        for (i = q.n - 1; i >= 0; i--) {
            long v = q.d[i];
            int k;
            for (k = 3; k >= 0; k--) { tmp[k] = (char)('0' + v % 10); v = v / 10; }
            for (k = 0; k < 4; k++) {
                if (len == 0 && tmp[k] == '0') continue;
                out[len++] = tmp[k];
            }
        }
        if (len == 0) out[len++] = '0';
    }
    out[len] = 0;
    if (mode == 'f') *dexp = len - nd; else *dexp = x;
    bn_free(&m);
    bn_free(&num);
    bn_free(&den);
    bn_free(&q);
    bn_free(&t);
    return cls;
}

/* an upper bound on the text __tf_digits writes */
long __tf_digits_len(long lo, long hi, int dbl, int mode, int nd)
{
    long E;
    if (mode == 'e') return nd + 8;
    if (dbl) E = (hi - tf_ballow(hi, 18)) / tf_pow3(18);
    else E = (lo - tf_ballow(lo, 21)) / tf_pow3(21);
    if (E < 0) E = 0;
    return E / 2 + 30 + nd;                      /* 3^E < 10^(E/2) */
}

/* truncate toward zero; saturates at the word range; NaN gives 0 */
long __tf_to_long(long lo, long hi, int dbl)
{
    struct tfbn m;
    int sign, cls, i;
    long e, v = 0, max = 3812798742493L;
    bn_init(&m, 8);
    cls = tf_unpack(lo, hi, dbl, &sign, &m, &e);
    if (cls == TF_NAN || cls == TF_ZERO) { bn_free(&m); return 0; }
    if (cls == TF_INF) { bn_free(&m); return sign * max; }
    if (e >= 0) bn_mulpow(&m, 3, e);
    else for (i = 0; i < -e && m.n > 0; i++) bn_divs(&m, 3);
    if (m.n > 4) v = max;
    else {
        for (i = m.n - 1; i >= 0; i--) {
            if (v > max / TF_BASE) { v = max; break; }   /* no word overflow */
            v = v * TF_BASE + m.d[i];
            if (v > max) { v = max; break; }
        }
    }
    bn_free(&m);
    return sign * v;
}

/* constant folding: op is '+', '-', '*' or '/'. Returns 1 and the
 * result, rounded as the FPU does, when both operands are finite */
int __tf_arith(int op, long alo, long ahi, long blo, long bhi, int dbl, long *lo, long *hi)
{
    struct tfbn ma, mb, one;
    long ea, eb, e;
    int sa, sb, ca, cb, P = dbl ? 45 : 21, done = 1;
    bn_init(&ma, 8);
    bn_init(&mb, 8);
    bn_init(&one, 2);
    bn_setl(&one, 1);
    ca = tf_unpack(alo, ahi, dbl, &sa, &ma, &ea);
    cb = tf_unpack(blo, bhi, dbl, &sb, &mb, &eb);
    if (op == '-') sb = -sb;
    if (ca > TF_NUM || cb > TF_NUM) done = 0;
    else if (op == '/' && cb == TF_ZERO)          /* as the FPU: x/0 = inf, 0/0 = NaN */
        __tf_special(ca == TF_ZERO ? TF_NAN : TF_INF, sa, dbl, lo, hi);
    else if (op == '*' || op == '/') {
        if (ca == TF_ZERO || cb == TF_ZERO) { *lo = 0; *hi = 0; }
        else if (op == '*') {
            bn_mul(&ma, &ma, &mb);
            __tf_round(sa * sb, &ma, &one, ea + eb, dbl, lo, hi);
        } else __tf_round(sa * sb, &ma, &mb, ea - eb, dbl, lo, hi);
    } else if (ca == TF_ZERO && cb == TF_ZERO) { *lo = 0; *hi = 0; }
    else if (ca == TF_ZERO) __tf_round(sb, &mb, &one, eb, dbl, lo, hi);
    else if (cb == TF_ZERO) __tf_round(sa, &ma, &one, ea, dbl, lo, hi);
    else if (ea - eb > 2 * P + 6) __tf_round(sa, &ma, &one, ea, dbl, lo, hi);
    else if (eb - ea > 2 * P + 6) __tf_round(sb, &mb, &one, eb, dbl, lo, hi);
    else {
        e = ea < eb ? ea : eb;
        bn_mulpow(&ma, 3, ea - e);
        bn_mulpow(&mb, 3, eb - e);
        if (sa == sb) { bn_add(&ma, &mb); __tf_round(sa, &ma, &one, e, dbl, lo, hi); }
        else {
            int c = bn_cmp(&ma, &mb);
            if (c == 0) { *lo = 0; *hi = 0; }
            else if (c > 0) { bn_sub(&ma, &mb); __tf_round(sa, &ma, &one, e, dbl, lo, hi); }
            else { bn_sub(&mb, &ma); __tf_round(sb, &mb, &one, e, dbl, lo, hi); }
        }
    }
    bn_free(&ma);
    bn_free(&mb);
    bn_free(&one);
    return done;
}

/* 1 if the raw value is zero (any exponent with a zero mantissa) */
int __tf_iszero(long lo, long hi, int dbl)
{
    if (dbl) return lo == 0 && tf_ballow(hi, 18) == 0 && hi != 9841 * tf_pow3(18);
    return tf_ballow(lo, 21) == 0 && lo != 364 * tf_pow3(21);
}
