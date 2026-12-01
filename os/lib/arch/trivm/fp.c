/* fp.c - floating-point runtime helpers that trc calls: conversions
 * between double and the 64-bit integers (two 32-bit limbs, see rt64.c).
 * Every int64 is exact in a double (45 trits hold 71 bits). */

#define P32 4294967296.0

void __i64_to_d(double *dst, long *src)
{
    long lo = src[0], hi = src[1];
    if (hi >= 2147483648L) hi = hi - 4294967296L;   /* signed high limb */
    *dst = (double)hi * P32 + (double)lo;
}

void __u64_to_d(double *dst, long *src)
{
    *dst = (double)src[1] * P32 + (double)src[0];
}

/* truncate |x| < 2^64 into limbs; returns 0 for NaN */
static void split(double x, long *lo, long *hi)
{
    long h;
    double l;
    if (x != x) { *lo = 0; *hi = 0; return; }
    h = (long)(x / P32);                 /* may be one too large */
    l = x - (double)h * P32;             /* exact */
    if (l < 0) { h--; l = l + P32; }
    if (l >= P32) { h++; l = l - P32; }
    *lo = (long)l;
    *hi = h;
}

void __d_to_i64(long *dst, double *src)
{
    double x = *src;
    long lo, hi;
    int neg = x < 0;
    split(neg ? -x : x, &lo, &hi);
    hi = hi % 4294967296L;
    if (neg) {                           /* two's complement */
        lo = (4294967296L - lo) % 4294967296L;
        hi = (4294967296L - hi - (lo != 0 ? 1 : 0)) % 4294967296L;
    }
    dst[0] = lo;
    dst[1] = hi;
}

void __d_to_u64(long *dst, double *src)
{
    long lo, hi;
    split(*src < 0 ? 0 : *src, &lo, &hi);
    dst[0] = lo;
    dst[1] = hi % 4294967296L;
}
