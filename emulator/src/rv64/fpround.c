/* fpround.c - exact floating-point rounding with integers, for what the
 * host's IEEE unit cannot do the RISC-V way: round to nearest, ties
 * away from zero (RMM), underflow detected after rounding (where the
 * host may detect it before), and the conversions between formats and
 * to and from integers. A value is sign * sig * 2^exp with sig an
 * unsigned 128-bit integer, rounded once to the format. */
#include "fpu.h"

typedef unsigned __int128 u128;

static const struct { int p, emin, emax, bias; } ff[2] = {
    { 24, -126, 127, 127 },
    { 53, -1022, 1023, 1023 },
};

static int bitlen(u128 v)
{
    int n = 0;
    if (v >> 64) { n = 64; v >>= 64; }
    uint64_t w = (uint64_t)v;
    while (w) { n++; w >>= 1; }
    return n;
}

/* sig >> sh rounded by rm (sh may be 0 or less: exact); *nx = inexact */
static u128 shift_round(u128 sig, int sh, int sign, int rm, int *nx)
{
    if (sh <= 0) { *nx = 0; return sig << -sh; }
    u128 q;
    int cmp;                                         /* the rest against half: -1, 0, 1 */
    if (sh > 127) { q = 0; cmp = -1; *nx = sig != 0; }
    else {
        u128 rest = sig & (((u128)1 << sh) - 1), half = (u128)1 << (sh - 1);
        q = sig >> sh;
        cmp = rest < half ? -1 : rest > half;
        *nx = rest != 0;
    }
    if (!*nx) return q;
    switch (rm) {
    case RM_RNE: return q + (cmp > 0 || (cmp == 0 && (q & 1)));
    case RM_RTZ: return q;
    case RM_RDN: return q + (sign != 0);
    case RM_RUP: return q + (sign == 0);
    default:     return q + (cmp >= 0);
    }
}

/* round sign * sig * 2^exp (sig < 2^127, exact) to the format; NX, UF
 * (tiny after rounding and inexact) and OF go to *fl */
static uint64_t round_pack(int fmt, int sign, int exp, u128 sig, int rm, unsigned *fl)
{
    int p = ff[fmt].p, emin = ff[fmt].emin, nx, nx2;
    uint64_t sbit = sign ? fpf[fmt].sign : 0;
    if (!sig) return sbit;
    int e = exp + bitlen(sig) - 1;                   /* the value is in [2^e, 2^(e+1)) */
    int lsb = (e < emin ? emin : e) - p + 1;
    u128 q = shift_round(sig, lsb - exp, sign, rm, &nx);
    if (q >> p) { q >>= 1; lsb++; }                  /* rounded up to the next binade */
    if (nx) *fl |= FL_NX;
    if (e < emin) {                                  /* tiny unless the unbounded rounding reaches 2^emin */
        u128 qu = shift_round(sig, e - p + 1 - exp, sign, rm, &nx2);
        if (nx && !(e + 1 == emin && (qu >> p))) *fl |= FL_UF;
    }
    uint64_t one = (uint64_t)1 << (p - 1);
    if ((uint64_t)q < one)                           /* subnormal */
        return sbit | (uint64_t)q;
    int E = lsb + p - 1;
    if (E > ff[fmt].emax) {
        *fl |= FL_OF | FL_NX;
        int big = rm == RM_RNE || rm == RM_RMM || (rm == RM_RDN && sign) || (rm == RM_RUP && !sign);
        return sbit | (big ? fpf[fmt].inf : fpf[fmt].inf - 1);
    }
    return sbit | ((uint64_t)(E + ff[fmt].bias) << (p - 1)) | ((uint64_t)q - one);
}

/* a finite value's parts; returns the sign */
static int unpack(int fmt, uint64_t v, int *exp, u128 *sig)
{
    int p = ff[fmt].p;
    uint64_t frac = v & (((uint64_t)1 << (p - 1)) - 1);
    int be = (int)(fp_mag(fmt, v) >> (p - 1));
    if (be) { *sig = frac | ((uint64_t)1 << (p - 1)); *exp = be - ff[fmt].bias - p + 1; }
    else { *sig = frac; *exp = ff[fmt].emin - p + 1; }
    return (v & fpf[fmt].sign) != 0;
}

/* m * 2^sh, shifted right with the lost bits jammed into bit 0 */
static u128 align(u128 m, int sh)
{
    if (sh >= 0) return m << sh;
    if (sh <= -127) return m != 0;
    return (m >> -sh) | ((m & (((u128)1 << -sh) - 1)) != 0);
}

/* the exact sum of two values, rounded. The larger one is put with its
 * top bit at bit 124, so it has 19 or more zero bits below it, and the
 * smaller one loses bits only into a jam bit, far below the rounding. */
static uint64_t add_round(int fmt, int sa, int ea, u128 ma, int sb, int eb, u128 mb,
                          int rm, unsigned *fl)
{
    if (!ma && !mb) return (sa && sb) || (sa != sb && rm == RM_RDN) ? fpf[fmt].sign : 0;
    if (!ma) return round_pack(fmt, sb, eb, mb, rm, fl);
    if (!mb) return round_pack(fmt, sa, ea, ma, rm, fl);
    int ta = ea + bitlen(ma), tb = eb + bitlen(mb);
    int frame = (ta > tb ? ta : tb) - 125;
    u128 A = align(ma, ea - frame), B = align(mb, eb - frame), S;
    int s;
    if (sa == sb) { S = A + B; s = sa; }
    else if (A >= B) { S = A - B; s = sa; }
    else { S = B - A; s = sb; }
    if (!S) return rm == RM_RDN ? fpf[fmt].sign : 0;
    return round_pack(fmt, s, frame, S, rm, fl);
}

/* the operations of fp_arith for finite operands (NaNs and infinities
 * are the caller's), in any rounding mode; not FOP_SQRT */
uint64_t fp_soft(int fmt, int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl)
{
    int ea, eb, ec;
    u128 ma, mb, mc;
    if (op == FOP_SUB) { b ^= fpf[fmt].sign; op = FOP_ADD; }
    int sa = unpack(fmt, a, &ea, &ma), sb = unpack(fmt, b, &eb, &mb);
    switch (op) {
    case FOP_ADD:
        return add_round(fmt, sa, ea, ma, sb, eb, mb, rm, fl);
    case FOP_MUL:
        return round_pack(fmt, sa ^ sb, ea + eb, ma * mb, rm, fl);
    case FOP_DIV: {
        if (!mb) return 0;                           /* not reached: the caller's case */
        int sh = 126 - bitlen(ma);
        u128 n = ma << sh, q = n / mb;               /* q has 73 bits or more */
        q |= (n % mb) != 0;                          /* jam bit */
        return round_pack(fmt, sa ^ sb, ea - sh - eb, q, rm, fl);
    }
    case FOP_FMA: {
        int sc = unpack(fmt, c, &ec, &mc);
        return add_round(fmt, sa ^ sb, ea + eb, ma * mb, sc, ec, mc, rm, fl);
    }
    }
    return 0;
}

/* FCVT.W/WU/L/LU from S or D; the saturation table of the specification */
uint64_t fp_to_int(int fmt, int kind, uint64_t a, int rm, unsigned *fl)
{
    static const uint64_t maxv[4] = { 0x7fffffffULL, 0xffffffffffffffffULL,
                                      0x7fffffffffffffffULL, 0xffffffffffffffffULL };
    static const uint64_t minv[4] = { 0xffffffff80000000ULL, 0, 1ULL << 63, 0 };
    static const u128 lim[4][2] = {                  /* largest magnitude: positive, negative */
        { 0x7fffffff, 0x80000000 }, { 0xffffffff, 0 },
        { 0x7fffffffffffffffULL, 0x8000000000000000ULL }, { 0xffffffffffffffffULL, 0 },
    };
    if (fp_isnan(fmt, a)) { *fl |= FL_NV; return maxv[kind]; }
    int exp, nx = 0;
    u128 sig, mag;
    int sign = unpack(fmt, a, &exp, &sig);
    if (fp_isinf(fmt, a) || exp > 64) mag = (u128)1 << 66;   /* out of every range */
    else mag = shift_round(sig, -exp, sign, rm, &nx);
    if (mag > lim[kind][sign]) { *fl |= FL_NV; return sign ? minv[kind] : maxv[kind]; }
    if (nx) *fl |= FL_NX;
    uint64_t v = sign ? -(uint64_t)mag : (uint64_t)mag;
    return kind < CVT_L ? (uint64_t)(int64_t)(int32_t)v : v;
}

/* FCVT.S/D from W/WU/L/LU (x is the integer register) */
uint64_t fp_from_int(int fmt, int kind, uint64_t x, int rm, unsigned *fl)
{
    int64_t s = kind == CVT_W ? (int32_t)x : (int64_t)x;
    uint64_t u = kind == CVT_WU ? (uint32_t)x : x;
    int neg = (kind == CVT_W || kind == CVT_L) && s < 0;
    uint64_t mag = kind == CVT_WU || kind == CVT_LU ? u : neg ? -(uint64_t)s : (uint64_t)s;
    return round_pack(fmt, neg, 0, mag, rm, fl);
}

/* FCVT.D.S and FCVT.S.D */
uint64_t fp_convert(int to, uint64_t a, int rm, unsigned *fl)
{
    int from = !to, exp;
    u128 sig;
    if (fp_isnan(from, a)) {
        if (fp_issnan(from, a)) *fl |= FL_NV;
        return fpf[to].nan;
    }
    int sign = unpack(from, a, &exp, &sig);
    if (fp_isinf(from, a)) return (sign ? fpf[to].sign : 0) | fpf[to].inf;
    return round_pack(to, sign, exp, sig, rm, fl);
}
