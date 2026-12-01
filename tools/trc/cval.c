/* cval.c - exact 64-bit target constants (cval.h).
 *
 * Written in the trc subset: no unsigned arithmetic, no bit operators,
 * no floating point, and every intermediate below 2^40, so a trivm-hosted
 * trc computes the same limbs as a 64-bit host. Multiplication goes by
 * 16-bit digits, division and the shifts by single bits, and the bit
 * operators bit by bit; constants are folded rarely, so plainness
 * wins over speed. tests/cc/cval.c checks every operation against the
 * host's (and trivm's) unsigned long long.
 */
#include "cval.h"

#define CV_HALF 2147483648L             /* 2^31 */

static long p2(int k)                   /* 2^k, k 0..32 */
{
    long p = 1;
    while (k-- > 0) p = p * 2;
    return p;
}

static void put(struct cval *r, long lo, long hi) { r->lo = lo; r->hi = hi; }

void cv_set(struct cval *r, long v)
{
    long u = v < 0 ? -v : v;
    put(r, u % CV_LIMB, u / CV_LIMB % CV_LIMB);
    if (v < 0) cv_neg(r, r);
}

int cv_isneg(struct cval *a) { return a->hi >= CV_HALF; }
int cv_iszero(struct cval *a) { return !a->lo && !a->hi; }

/* a 27-trit word holds +-3812798742493 = +-(887 * 2^32 + 3162750941) */
int cv_get(struct cval *a, long *v)
{
    struct cval n;
    int neg = cv_isneg(a);
    if (neg) cv_neg(&n, a); else put(&n, a->lo, a->hi);
    if (n.hi > 887 || (n.hi == 887 && n.lo > 3162750941L)) return 0;
    *v = n.hi * CV_LIMB + n.lo;
    if (neg) *v = -*v;
    return 1;
}

/* the value as a host long, unchecked: exact on a 64-bit host, and on
 * trivm for anything a word holds */
long cv_long(struct cval *a)
{
    struct cval n;
    if (!cv_isneg(a)) return a->hi * CV_LIMB + a->lo;
    cv_neg(&n, a);
    return -(n.hi * CV_LIMB + n.lo);
}

void cv_neg(struct cval *r, struct cval *a)
{
    long lo = (CV_LIMB - a->lo) % CV_LIMB;
    long hi = (CV_LIMB - a->hi - (a->lo != 0 ? 1 : 0)) % CV_LIMB;
    put(r, lo, hi);
}

void cv_not(struct cval *r, struct cval *a) { put(r, CV_LIMB - 1 - a->lo, CV_LIMB - 1 - a->hi); }

void cv_add(struct cval *r, struct cval *a, struct cval *b)
{
    long lo = a->lo + b->lo;
    long hi = (a->hi + b->hi + lo / CV_LIMB) % CV_LIMB;
    put(r, lo % CV_LIMB, hi);
}

void cv_sub(struct cval *r, struct cval *a, struct cval *b)
{
    struct cval n;
    cv_neg(&n, b);
    cv_add(r, a, &n);
}

static void digits16(struct cval *a, long *d)
{
    d[0] = a->lo % 65536;
    d[1] = a->lo / 65536;
    d[2] = a->hi % 65536;
    d[3] = a->hi / 65536;
}

void cv_mul(struct cval *r, struct cval *a, struct cval *b)
{
    long x[4], y[4], z[4], carry = 0;
    digits16(a, x);
    digits16(b, y);
    for (int k = 0; k < 4; k++) {
        long s = carry;
        for (int i = 0; i <= k; i++) s += x[i] * y[k - i];
        z[k] = s % 65536;
        carry = s / 65536;
    }
    put(r, z[0] + z[1] * 65536, z[2] + z[3] * 65536);
}

static int bit(struct cval *a, int i)
{
    long l = i < 32 ? a->lo : a->hi;
    return (int)(l / p2(i % 32) % 2);
}

/* unsigned: q = a / b, m = a % b, one bit at a time */
static void udiv(struct cval *q, struct cval *m, struct cval *a, struct cval *b)
{
    struct cval qq, rr;
    put(&qq, 0, 0);
    put(&rr, 0, 0);
    for (int i = 63; i >= 0; i--) {
        cv_add(&rr, &rr, &rr);
        rr.lo += bit(a, i);
        cv_add(&qq, &qq, &qq);
        if (cv_cmp(&rr, b, 1) >= 0) {
            cv_sub(&rr, &rr, b);
            qq.lo += 1;
        }
    }
    put(q, qq.lo, qq.hi);
    put(m, rr.lo, rr.hi);
}

/* C's division: the quotient truncated toward zero, the remainder with
 * the dividend's sign; the most negative value / -1 wraps */
int cv_div(struct cval *q, struct cval *m, struct cval *a, struct cval *b, int uns)
{
    struct cval x, y;
    if (cv_iszero(b)) return 0;
    if (uns) { udiv(q, m, a, b); return 1; }
    int na = cv_isneg(a), nb = cv_isneg(b);
    if (na) cv_neg(&x, a); else put(&x, a->lo, a->hi);
    if (nb) cv_neg(&y, b); else put(&y, b->lo, b->hi);
    udiv(q, m, &x, &y);
    if (na != nb) cv_neg(q, q);
    if (na) cv_neg(m, m);
    return 1;
}

void cv_shl(struct cval *r, struct cval *a, long n)
{
    put(r, a->lo, a->hi);
    while (n-- > 0) cv_add(r, r, r);
}

void cv_shr(struct cval *r, struct cval *a, long n, int uns)
{
    long lo = a->lo, hi = a->hi;
    int fill = !uns && hi >= CV_HALF;
    while (n-- > 0) {
        lo = lo / 2 + hi % 2 * CV_HALF;
        hi = hi / 2 + (fill ? CV_HALF : 0);
    }
    put(r, lo, hi);
}

/* & | ^ on one limb, a bit at a time: op 0 and, 1 or, 2 xor */
static long limb_op(long x, long y, int op)
{
    long r = 0, p = 1;
    for (int i = 0; i < 32; i++) {
        long a = x % 2, b = y % 2, c;
        c = op == 0 ? a * b : op == 1 ? (a + b > 0) : (a + b) % 2;
        r += c * p;
        p = p * 2;
        x = x / 2;
        y = y / 2;
    }
    return r;
}

void cv_and(struct cval *r, struct cval *a, struct cval *b) { put(r, limb_op(a->lo, b->lo, 0), limb_op(a->hi, b->hi, 0)); }
void cv_or(struct cval *r, struct cval *a, struct cval *b) { put(r, limb_op(a->lo, b->lo, 1), limb_op(a->hi, b->hi, 1)); }
void cv_xor(struct cval *r, struct cval *a, struct cval *b) { put(r, limb_op(a->lo, b->lo, 2), limb_op(a->hi, b->hi, 2)); }

int cv_cmp(struct cval *a, struct cval *b, int uns)
{
    if (!uns && cv_isneg(a) != cv_isneg(b)) return cv_isneg(a) ? -1 : 1;
    if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    return 0;
}

/* keep the low bits; a signed result takes the sign of bit bits-1 */
void cv_wrap(struct cval *r, struct cval *a, int bits, int uns)
{
    long lo = a->lo, hi = a->hi;
    if (bits >= 64) { put(r, lo, hi); return; }
    if (bits <= 32) {
        lo = lo % p2(bits);
        hi = 0;
        if (!uns && lo >= p2(bits - 1)) { lo += CV_LIMB - p2(bits); hi = CV_LIMB - 1; }
    } else {
        hi = hi % p2(bits - 32);
        if (!uns && hi >= p2(bits - 33)) hi += CV_LIMB - p2(bits - 32);
    }
    put(r, lo, hi);
}

int cv_digit(struct cval *r, long base, long d)
{
    long lo = r->lo * base + d;
    long hi = r->hi * base + lo / CV_LIMB;
    put(r, lo % CV_LIMB, hi % CV_LIMB);
    return hi >= CV_LIMB;
}

int cv_text(char *buf, struct cval *a, int uns)
{
    char tmp[24];
    int k = 0, n = 0;
    long lo = a->lo, hi = a->hi;
    if (!uns && cv_isneg(a)) {
        struct cval m;
        cv_neg(&m, a);
        lo = m.lo;
        hi = m.hi;
        buf[n++] = '-';
    }
    do {                                    /* (hi, lo) / 10 */
        long x = hi % 10 * CV_LIMB + lo;
        hi = hi / 10;
        lo = x / 10;
        tmp[k++] = (char)('0' + x % 10);
    } while (hi || lo);
    while (k > 0) buf[n++] = tmp[--k];
    buf[n] = 0;
    return n;
}

long cv_field(struct cval *a, int pos, int n)
{
    struct cval s;
    cv_shr(&s, a, pos, 1);
    return n >= 32 ? s.lo : s.lo % p2(n);
}
