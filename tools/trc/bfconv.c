/* bfconv.c - exact conversions and arithmetic for IEEE binary32 and
 * binary64, the float and double of the binary targets (riscv64).
 *
 * Shared by trc (real literals, constant folding) and riscv64's libc
 * (strtod, printf: os/lib/arch/riscv64/fpconv.c). Like tfconv.c it is
 * written in the trc subset with integers only and no intermediate
 * above 2^40, so trc folds the same bits on every host, a trivm-hosted
 * one too.
 *
 * A value's bits travel as two limbs of 32 bits, 0..2^32-1 each: lo and
 * hi of a double, a float's bits in lo (hi 0). Rounding is to nearest,
 * ties to even, with subnormals; a NaN result is the canonical quiet
 * NaN (0x7fc00000, 0x7ff8000000000000), as on RISC-V. Classes: 0 zero,
 * 1 number, 2 infinity, 3 NaN.
 *
 * Every conversion is exact before it rounds once: decimal to binary
 * divides big integers (D * 10^E, or D / 5^-E with the 2^E apart) to 66
 * quotient bits plus a sticky bit; binary to decimal writes m * 2^e or
 * m * 5^-e out in full and rounds the digit string.
 */
#include <string.h>

#define BF_LIMB 65536L                  /* limbs of 16 bits */
#define BF_N 260                        /* 4160 bits */
#define P31 2147483648L
#define P32 4294967296L

struct bfbn { long d[BF_N]; int n; };

/* ---- non-negative big integers, little-endian limbs ---- */

static void bn_trim(struct bfbn *a) { while (a->n > 0 && a->d[a->n - 1] == 0) a->n--; }

static void bn_set(struct bfbn *a, long v)          /* 0 <= v < 2^40 */
{
    a->n = 0;
    while (v > 0) {
        a->d[a->n++] = v % BF_LIMB;
        v = v / BF_LIMB;
    }
}

static void bn_copy(struct bfbn *a, struct bfbn *b)
{
    for (int i = 0; i < b->n; i++) a->d[i] = b->d[i];
    a->n = b->n;
}

static void bn_muls(struct bfbn *a, long m)          /* 0 <= m < 2^24 */
{
    long c = 0;
    for (int i = 0; i < a->n; i++) {
        c = c + a->d[i] * m;
        a->d[i] = c % BF_LIMB;
        c = c / BF_LIMB;
    }
    while (c > 0 && a->n < BF_N) {
        a->d[a->n++] = c % BF_LIMB;
        c = c / BF_LIMB;
    }
    bn_trim(a);
}

static void bn_adds(struct bfbn *a, long v)          /* 0 <= v < 2^24 */
{
    for (int i = 0; v > 0; i++) {
        if (i == a->n) { if (a->n == BF_N) return; a->d[a->n++] = 0; }
        v = v + a->d[i];
        a->d[i] = v % BF_LIMB;
        v = v / BF_LIMB;
    }
}

static long bn_divs(struct bfbn *a, long m)          /* a /= m; a % m; 0 < m < 2^24 */
{
    long r = 0;
    for (int i = a->n - 1; i >= 0; i--) {
        r = r * BF_LIMB + a->d[i];
        a->d[i] = r / m;
        r = r % m;
    }
    bn_trim(a);
    return r;
}

static void bn_shl(struct bfbn *a, long k)
{
    long w = k / 16, i;
    if (a->n == 0) return;
    if (a->n + w >= BF_N) w = BF_N - 1 - a->n;    /* never: callers stay in range */
    if (w > 0) {
        for (i = a->n - 1; i >= 0; i--) a->d[i + w] = a->d[i];
        for (i = 0; i < w; i++) a->d[i] = 0;
        a->n = a->n + (int)w;
    }
    long m = 1;
    for (i = 0; i < k % 16; i++) m = m * 2;
    bn_muls(a, m);
}

/* a >>= k; 1 when a bit shifted out was 1 */
static int bn_shr(struct bfbn *a, long k)
{
    long w = k / 16, i;
    int lost = 0;
    if (w >= a->n) { lost = a->n > 0; a->n = 0; return lost; }
    for (i = 0; i < w; i++) if (a->d[i]) lost = 1;
    if (w > 0) {
        for (i = w; i < a->n; i++) a->d[i - w] = a->d[i];
        a->n = a->n - (int)w;
    }
    long m = 1;
    for (i = 0; i < k % 16; i++) m = m * 2;
    if (bn_divs(a, m)) lost = 1;
    return lost;
}

static int bn_cmp(struct bfbn *a, struct bfbn *b)
{
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n - 1; i >= 0; i--)
        if (a->d[i] != b->d[i]) return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}

static void bn_add(struct bfbn *a, struct bfbn *b)
{
    long c = 0;
    int n = a->n > b->n ? a->n : b->n, i;
    for (i = a->n; i < n; i++) a->d[i] = 0;
    for (i = 0; i < n; i++) {
        c = c + a->d[i] + (i < b->n ? b->d[i] : 0);
        a->d[i] = c % BF_LIMB;
        c = c / BF_LIMB;
    }
    a->n = n;
    if (c && n < BF_N) a->d[a->n++] = c;
}

static void bn_sub(struct bfbn *a, struct bfbn *b)  /* a >= b */
{
    long c = 0;
    for (int i = 0; i < a->n; i++) {
        c = c + a->d[i] - (i < b->n ? b->d[i] : 0);
        if (c < 0) { a->d[i] = c + BF_LIMB; c = -1; }
        else { a->d[i] = c; c = 0; }
    }
    bn_trim(a);
}

static void bn_mul(struct bfbn *r, struct bfbn *a, struct bfbn *b)   /* r != a, b */
{
    int i, j;
    r->n = a->n + b->n;
    for (i = 0; i < r->n; i++) r->d[i] = 0;
    for (i = 0; i < a->n; i++) {
        long c = 0;
        for (j = 0; j < b->n; j++) {
            c = c + r->d[i + j] + a->d[i] * b->d[j];
            r->d[i + j] = c % BF_LIMB;
            c = c / BF_LIMB;
        }
        r->d[i + b->n] = c;
    }
    bn_trim(r);
}

static long bn_bitlen(struct bfbn *a)
{
    if (a->n == 0) return 0;
    long v = a->d[a->n - 1], k = 16L * (a->n - 1);
    while (v > 0) { k++; v = v / 2; }
    return k;
}

/* a *= p^k for p = 2, 5 or 10 */
static void bn_mulpow(struct bfbn *a, long p, long k)
{
    long big = p == 5 ? 9765625L : p == 10 ? 1000000L : 4096L, step = p == 2 ? 12 : p == 5 ? 10 : 6;
    if (p == 2) { bn_shl(a, k); return; }
    for (; k >= step; k = k - step) bn_muls(a, big);
    long m = 1;
    while (k-- > 0) m = m * p;
    bn_muls(a, m);
}

/* q = floor(a / b), b > 0; a is used up; 1 when there is a remainder */
static int bn_div(struct bfbn *q, struct bfbn *a, struct bfbn *b)
{
    struct bfbn s;
    long k = bn_bitlen(a) - bn_bitlen(b);
    q->n = 0;
    if (k < 0) return a->n > 0;
    bn_copy(&s, b);
    bn_shl(&s, k);
    for (; k >= 0; k--) {
        bn_muls(q, 2);
        if (bn_cmp(a, &s) >= 0) { bn_sub(a, &s); bn_adds(q, 1); }
        bn_shr(&s, 1);
    }
    return a->n > 0;
}

/* limbs of 32 bits from a (below 2^64) */
static long bn_lo32(struct bfbn *a) { return (a->n > 0 ? a->d[0] : 0) + (a->n > 1 ? a->d[1] : 0) * BF_LIMB; }
static long bn_hi32(struct bfbn *a) { return (a->n > 2 ? a->d[2] : 0) + (a->n > 3 ? a->d[3] : 0) * BF_LIMB; }

static void bn_set64(struct bfbn *a, long lo, long hi)
{
    a->d[0] = lo % BF_LIMB;
    a->d[1] = lo / BF_LIMB;
    a->d[2] = hi % BF_LIMB;
    a->d[3] = hi / BF_LIMB;
    a->n = 4;
    bn_trim(a);
}

/* ---- packing ---- */

/* the class, sign (0 or 1) and value m * 2^e of the bits lo, hi */
static int bf_unpack(long lo, long hi, int dbl, int *sign, struct bfbn *m, long *e)
{
    long f, frac;
    if (dbl) {
        *sign = hi >= P31;
        f = hi / 1048576 % 2048;
        frac = hi % 1048576;
        if (f == 2047) return frac || lo ? 3 : 2;
        if (f == 0 && frac == 0 && lo == 0) return 0;
        bn_set64(m, lo, frac + (f ? 1048576 : 0));
        *e = (f ? f : 1) - 1075;
        return 1;
    }
    *sign = lo >= P31;
    f = lo / 8388608 % 256;
    frac = lo % 8388608;
    if (f == 255) return frac ? 3 : 2;
    if (f == 0 && frac == 0) return 0;
    bn_set64(m, frac + (f ? 8388608 : 0), 0);
    *e = (f ? f : 1) - 150;
    return 1;
}

/* the bits of a zero (0), an infinity (2) or the NaN (3) */
static void bf_special(int cls, int sign, int dbl, long *lo, long *hi)
{
    *lo = 0;
    *hi = 0;
    if (cls == 3) { if (dbl) *hi = 2146959360L; else *lo = 2143289344L; return; }
    if (dbl) *hi = sign * P31 + (cls == 2 ? 2146435072L : 0);
    else *lo = sign * P31 + (cls == 2 ? 2139095040L : 0);
}

/* round (m + a fraction, nonzero when sticky) * 2^e to the format; m
 * has at least P + 2 bits whenever sticky can be set */
static void bf_pack(int sign, struct bfbn *m, long e, int sticky, int dbl, long *lo, long *hi)
{
    long P = dbl ? 53 : 24, emin = dbl ? -1022 : -126, bias = dbl ? 1023 : 127;
    long L = bn_bitlen(m), shift, f;
    if (L == 0) { bf_special(0, sign, dbl, lo, hi); return; }
    shift = L - 1 + e >= emin ? L - P : emin - P + 1 - e;
    if (shift > 0) {
        if (bn_shr(m, shift - 1)) sticky = 1;
        long rb = bn_divs(m, 2);
        if (rb && (sticky || (m->n > 0 && m->d[0] % 2))) bn_adds(m, 1);
        if (bn_bitlen(m) > P) { bn_divs(m, 2); shift++; }
    } else if (shift < 0) bn_shl(m, -shift);
    if (bn_bitlen(m) == P) {                        /* normal */
        f = e + shift + P - 1 + bias;
        if (f >= 2 * bias + 1) { bf_special(2, sign, dbl, lo, hi); return; }
        long one = dbl ? 1048576 : 8388608;          /* the hidden bit's place */
        if (dbl) { *lo = bn_lo32(m); *hi = sign * P31 + f * 1048576 + bn_hi32(m) - one; }
        else { *lo = sign * P31 + f * 8388608 + bn_lo32(m) - one; *hi = 0; }
        return;
    }
    if (dbl) { *lo = bn_lo32(m); *hi = sign * P31 + bn_hi32(m); }   /* subnormal or zero */
    else { *lo = sign * P31 + bn_lo32(m); *hi = 0; }
}

/* ---- decimal to binary ---- */

/* sign * d[0..nd-1] * 10^dexp, rounded once (sign -1 or 1) */
void __bf_from_dec(char *d, int nd, long dexp, int sign, int dbl, long *lo, long *hi)
{
    struct bfbn num, den, q;
    long e2 = 0, s;
    int i, sb = sign < 0;
    while (nd > 0 && d[0] == '0') { d++; nd--; }
    while (nd > 0 && d[nd - 1] == '0') { nd--; dexp++; }
    if (nd == 0 || nd + dexp < -330) { bf_special(0, sb, dbl, lo, hi); return; }
    if (nd + dexp > 310) { bf_special(2, sb, dbl, lo, hi); return; }
    num.n = 0;
    for (i = 0; i < nd; i++) {
        bn_muls(&num, 10);
        bn_adds(&num, d[i] - '0');
    }
    bn_set(&den, 1);
    if (dexp >= 0) bn_mulpow(&num, 10, dexp);
    else {
        bn_mulpow(&den, 5, -dexp);
        e2 = dexp;
    }
    s = 66 + bn_bitlen(&den) - bn_bitlen(&num);     /* the quotient gets 66 or 67 bits */
    if (s > 0) bn_shl(&num, s); else bn_shl(&den, -s);
    int sticky = bn_div(&q, &num, &den);
    bf_pack(sb, &q, e2 - s, sticky, dbl, lo, hi);
}

/* sign * h[0..nd-1] (hexadecimal digits) * 2^bexp, rounded once */
void __bf_from_hex(char *h, int nd, long bexp, int sign, int dbl, long *lo, long *hi)
{
    struct bfbn m;
    m.n = 0;
    for (int i = 0; i < nd && m.n < BF_N - 2; i++) {
        int c = h[i];
        bn_muls(&m, 16);
        bn_adds(&m, c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    bf_pack(sign < 0, &m, bexp, 0, dbl, lo, hi);
}

/* ---- binary to decimal ---- */

/* |value| in decimal, all of it: s gets the digits (no leading zero),
 * returns their number; the value is s * 10^-*k */
static int bf_alldigits(struct bfbn *m, long e, char *s, long *k)
{
    char rev[840];
    int n = 0, i;
    *k = 0;
    if (e >= 0) bn_shl(m, e);
    else { bn_mulpow(m, 5, -e); *k = -e; }
    while (m->n > 0) {
        long r = bn_divs(m, 10000);
        for (i = 0; i < 4; i++) { rev[n++] = (char)('0' + r % 10); r = r / 10; }
    }
    while (n > 1 && rev[n - 1] == '0') n--;
    for (i = 0; i < n; i++) s[i] = rev[n - 1 - i];
    return n;
}

/* the decimal digits of a value, rounded half to even: mode 'e', nd
 * significant digits; mode 'f', nd digits after the point (os/lib/
 * fpconv.h has the contract). Returns the class. */
int __bf_digits(long lo, long hi, int dbl, int mode, int nd, char *out, long *dexp, int *sign)
{
    struct bfbn m;
    char s[840];
    long e, k, x, keep, i, n;
    int sb, cls = bf_unpack(lo, hi, dbl, &sb, &m, &e), up = 0;
    *sign = sb ? -1 : 1;
    out[0] = 0;
    *dexp = 0;
    if (cls >= 2) return cls;
    if (mode == 'e' && nd < 1) nd = 1;
    if (cls == 0) {
        if (mode == 'e') { for (i = 0; i < nd; i++) out[i] = '0'; out[nd] = 0; }
        else { out[0] = '0'; out[1] = 0; *dexp = 1 - nd; }
        return 0;
    }
    n = bf_alldigits(&m, e, s, &k);
    x = n - 1 - k;                                  /* the first digit's exponent */
    keep = mode == 'e' ? nd : x + 1 + nd;
    if (keep >= 0 && keep < n) {
        int c = s[keep], rest = 0;
        for (i = keep + 1; i < n; i++) if (s[i] != '0') rest = 1;
        int odd = keep > 0 && (s[keep - 1] - '0') % 2;
        up = c > '5' || (c == '5' && (rest || odd));
    }
    if (keep <= 0) {                                /* below the last place */
        out[0] = up ? '1' : '0';
        out[1] = 0;
        *dexp = 1 - nd;
        return 1;
    }
    for (i = 0; i < keep; i++) out[i] = i < n ? s[i] : '0';
    out[keep] = 0;
    if (up) {
        for (i = keep - 1; i >= 0 && out[i] == '9'; i--) out[i] = '0';
        if (i >= 0) out[i]++;
        else {                                      /* 99.9 became 100.0 */
            if (mode == 'e') { out[0] = '1'; x++; }
            else { memmove(out + 1, out, keep + 1); out[0] = '1'; }
        }
    }
    *dexp = mode == 'e' ? x : (long)strlen(out) - nd;
    return 1;
}

/* the room __bf_digits needs */
long __bf_digits_len(long lo, long hi, int dbl, int mode, int nd)
{
    (void)lo;
    (void)hi;
    (void)dbl;
    return mode == 'e' ? (nd > 0 ? nd : 1) + 8 : 330 + (nd > 0 ? nd : 0);
}

/* ---- integers ---- */

/* the 64-bit integer lo, hi (two's complement unless uns) */
void __bf_from_int(long ilo, long ihi, int uns, int dbl, long *lo, long *hi)
{
    struct bfbn m;
    int neg = !uns && ihi >= P31;
    if (neg) {
        ilo = (P32 - ilo) % P32;
        ihi = (P32 - 1 - ihi + (ilo == 0 ? 1 : 0)) % P32;
    }
    bn_set64(&m, ilo, ihi);
    bf_pack(neg, &m, 0, 0, dbl, lo, hi);
}

/* truncated toward zero into an integer of bits (32 or 64) bits, as
 * RISC-V's FCVT with rtz: saturated, NaN the largest; as 64-bit limbs */
void __bf_to_int(long lo, long hi, int dbl, int uns, int bits, long *ilo, long *ihi)
{
    struct bfbn m, lim, one;
    long e;
    int sb, cls = bf_unpack(lo, hi, dbl, &sb, &m, &e), big = cls >= 2;
    if (cls == 0) m.n = 0;
    else if (cls == 1 && e >= 0) {
        if (bn_bitlen(&m) + e > 65) big = 1;
        else bn_shl(&m, e);
    } else if (cls == 1) bn_shr(&m, -e);
    if (cls == 3) sb = 0;                           /* NaN: the largest */
    bn_set(&one, 1);
    bn_set(&lim, 1);
    bn_shl(&lim, uns ? bits : bits - 1);            /* 2^bits or 2^(bits-1) */
    if (uns && sb) m.n = 0;                         /* below 0: 0 */
    else if (!sb && (big || bn_cmp(&m, &lim) >= 0)) { bn_copy(&m, &lim); bn_sub(&m, &one); }
    else if (sb && (big || bn_cmp(&m, &lim) > 0)) bn_copy(&m, &lim);
    *ilo = bn_lo32(&m);
    *ihi = bn_hi32(&m) % P32;
    if (sb && m.n > 0) {                            /* two's complement */
        *ilo = (P32 - *ilo) % P32;
        *ihi = (P32 - 1 - *ihi + (*ilo == 0 ? 1 : 0)) % P32;
    }
}

/* ---- arithmetic ---- */

/* a op b for op '+', '-', '*', '/' */
int __bf_arith(int op, long alo, long ahi, long blo, long bhi, int dbl, long *lo, long *hi)
{
    struct bfbn ma, mb, r;
    long ea = 0, eb = 0;
    int sa, sb, ca = bf_unpack(alo, ahi, dbl, &sa, &ma, &ea), cb = bf_unpack(blo, bhi, dbl, &sb, &mb, &eb);
    if (op == '-') { op = '+'; sb = !sb; }
    if (ca == 3 || cb == 3) { bf_special(3, 0, dbl, lo, hi); return 1; }
    if (op == '+') {
        if (ca == 2 || cb == 2) {
            if (ca == 2 && cb == 2 && sa != sb) bf_special(3, 0, dbl, lo, hi);
            else bf_special(2, ca == 2 ? sa : sb, dbl, lo, hi);
            return 1;
        }
        if (ca == 0 && cb == 0) { bf_special(0, sa && sb, dbl, lo, hi); return 1; }
        if (ca == 0) { ma.n = 0; ea = eb; }
        if (cb == 0) { mb.n = 0; eb = ea; }
        if (ea > eb) { bn_shl(&ma, ea - eb); ea = eb; }
        else bn_shl(&mb, eb - ea);
        if (sa == sb) bn_add(&ma, &mb);
        else if (bn_cmp(&ma, &mb) >= 0) bn_sub(&ma, &mb);
        else { bn_sub(&mb, &ma); bn_copy(&ma, &mb); sa = sb; }
        if (ma.n == 0) sa = 0;                      /* x - x = +0 */
        bf_pack(sa, &ma, ea, 0, dbl, lo, hi);
        return 1;
    }
    int s = sa != sb;
    if (op == '*') {
        if ((ca == 2 && cb == 0) || (ca == 0 && cb == 2)) bf_special(3, 0, dbl, lo, hi);
        else if (ca == 2 || cb == 2) bf_special(2, s, dbl, lo, hi);
        else if (ca == 0 || cb == 0) bf_special(0, s, dbl, lo, hi);
        else {
            bn_mul(&r, &ma, &mb);
            bf_pack(s, &r, ea + eb, 0, dbl, lo, hi);
        }
        return 1;
    }
    if ((ca == 2 && cb == 2) || (ca == 0 && cb == 0)) bf_special(3, 0, dbl, lo, hi);
    else if (ca == 2 || cb == 0) bf_special(2, s, dbl, lo, hi);
    else if (ca == 0 || cb == 2) bf_special(0, s, dbl, lo, hi);
    else {
        long k = 66 + bn_bitlen(&mb) - bn_bitlen(&ma);
        if (k < 0) k = 0;
        bn_shl(&ma, k);
        int sticky = bn_div(&r, &ma, &mb);
        bf_pack(s, &r, ea - eb - k, sticky, dbl, lo, hi);
    }
    return 1;
}

/* float <-> double, rounded */
void __bf_convert(long lo, long hi, int from_dbl, int to_dbl, long *rlo, long *rhi)
{
    struct bfbn m;
    long e;
    int sb, cls = bf_unpack(lo, hi, from_dbl, &sb, &m, &e);
    if (cls != 1) bf_special(cls, sb, to_dbl, rlo, rhi);
    else bf_pack(sb, &m, e, 0, to_dbl, rlo, rhi);
}

void __bf_neg(long lo, long hi, int dbl, long *rlo, long *rhi)
{
    *rlo = lo;
    *rhi = hi;
    if (dbl) *rhi = hi >= P31 ? hi - P31 : hi + P31;
    else *rlo = lo >= P31 ? lo - P31 : lo + P31;
}

/* -1, 0 or 1 as a < b, a == b, a > b; 2 when either is a NaN */
int __bf_cmp(long alo, long ahi, long blo, long bhi, int dbl)
{
    long ma, mb, la = dbl ? alo : 0, lb = dbl ? blo : 0, top = dbl ? 2146435072L : 2139095040L;
    int sa, sb, c;
    if (!dbl) { ahi = alo; bhi = blo; }
    sa = ahi >= P31;
    sb = bhi >= P31;
    ma = ahi % P31;
    mb = bhi % P31;
    if (ma > top || (ma == top && la) || mb > top || (mb == top && lb)) return 2;
    if (ma == 0 && la == 0 && mb == 0 && lb == 0) return 0;     /* -0 == +0 */
    if (sa != sb) return sa ? -1 : 1;
    c = ma != mb ? (ma < mb ? -1 : 1) : la != lb ? (la < lb ? -1 : 1) : 0;
    return sa ? -c : c;
}

int __bf_iszero(long lo, long hi, int dbl)
{
    return dbl ? lo == 0 && hi % P31 == 0 : lo % P31 == 0;
}
