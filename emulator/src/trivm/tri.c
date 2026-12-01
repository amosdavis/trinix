/* tri.c - BCT codec via per-tryte lookup tables. */
#include "tri.h"
#include <stdio.h>

#define TRYTE_VALS   19683            /* 3^9 */
#define TRYTE_PAT    (1 << 18)        /* 2 bits * 9 trits */
#define TRYTE_MAXV   ((TRYTE_VALS - 1) / 2)  /* ±9841 */
#define P9           19683LL          /* 3^9  */
#define P18          387420489LL      /* 3^18 */

/* decode: 18-bit pattern -> signed tryte value (invalid patterns -> 0) */
static int16_t dec_tab[TRYTE_PAT];

/* for each tryte value v compute its BCT pattern; idx = v + 9841 */
static void init_tabs(void)
{
    for (int64_t v = -TRYTE_MAXV; v <= TRYTE_MAXV; v++) {
        int64_t x = v, a = v < 0 ? -v : v;
        uint32_t pat = 0;
        for (int i = 0; i < TRI_TRYTE; i++) {
            int d = (int)(a % 3);
            a /= 3;
            if (d > 1) { a++; d -= 3; }
            int t = (x < 0) ? -d : d;
            pat |= (uint32_t)TRI_CODE(t) << (2 * i);
        }
        dec_tab[pat] = (int16_t)v;
    }
}

void tri_init(void) { init_tabs(); }

bct tri_encode(int64_t v)
{
    v = tri_wrap(v);
    bct w = 0;
    int64_t a = v < 0 ? -v : v;
    for (int i = 0; i < TRI_NTRITS; i++) {
        int d = (int)(a % 3); a /= 3;
        if (d > 1) { a++; d -= 3; }
        int t = (v < 0) ? -d : d;
        w |= (bct)TRI_CODE(t) << (2 * i);
    }
    return w;
}

int64_t tri_decode(bct w)
{
    int64_t v = 0;
    v += dec_tab[w & (TRYTE_PAT - 1)];
    v += (int64_t)dec_tab[(w >> 18) & (TRYTE_PAT - 1)] * P9;
    v += (int64_t)dec_tab[(w >> 36) & (TRYTE_PAT - 1)] * P18;
    return v;
}

int64_t tri_field(bct w, int pos, int ntrits)
{
    /* extract ntrits at pos: up to 18 trits supported in one go */
    uint64_t mask = (ntrits >= 27) ? ~0ULL : ((1ULL << (2 * ntrits)) - 1);
    uint64_t f = (w >> (2 * pos)) & mask;
    /* decode field in tryte chunks (fields may not be tryte-aligned) —
       do per-trit decode for arbitrary alignment */
    int64_t v = 0, p = 1;
    for (int i = 0; i < ntrits; i++) {
        int code = (int)((f >> (2 * i)) & 3);
        int t = (code == 1) - (code == 2); /* 01->+1, 10->-1 */
        v += t * p;
        p *= 3;
    }
    return v;
}

bct tri_setfield(bct w, int pos, int ntrits, int64_t v)
{
    uint64_t mask = ((1ULL << (2 * ntrits)) - 1) << (2 * pos);
    /* encode v into ntrits balanced digits */
    int64_t a = v < 0 ? -v : v;
    uint64_t f = 0;
    for (int i = 0; i < ntrits; i++) {
        int d = (int)(a % 3); a /= 3;
        if (d > 1) { a++; d -= 3; }
        int t = (v < 0) ? -d : d;
        f |= (uint64_t)TRI_CODE(t) << (2 * i);
    }
    return (w & ~mask) | ((f << (2 * pos)) & mask);
}

trit tri_get(bct w, int pos)
{
    int code = (int)((w >> (2 * pos)) & 3);
    return (trit)((code == 1) - (code == 2));
}

bct tri_put(bct w, int pos, trit t)
{
    uint64_t mask = 3ULL << (2 * pos);
    return (w & ~mask) | ((uint64_t)TRI_CODE(t) << (2 * pos));
}

bct tri_eq(bct a, bct b)
{
    /* per trit: +1 where a==b && both nonzero? Łukasiewicz eq: eq(t,t)=+1 for
       t=±1, eq(0,0)=+1 — use: same code -> +1 else 0 */
    uint64_t xnor = ~(a ^ b);                     /* per-2bit equal bits */
    uint64_t eq = xnor & (xnor >> 1) & TRI_POS_MASK; /* both bits equal */
    return eq;
}

bct tri_shift(bct a, int n)
{
    if (n == 0) return a;
    if (n > 0) {
        if (n >= TRI_NTRITS) return 0;
        return (a << (2 * n)) & TRI_WORD_MASK;
    }
    n = -n;
    if (n >= TRI_NTRITS) return 0;
    return a >> (2 * n);
}

void tri_str(bct w, char *out)
{
    for (int i = TRI_NTRITS - 1; i >= 0; i--) {
        trit t = tri_get(w, i);
        *out++ = t > 0 ? '+' : t < 0 ? '-' : '0';
    }
    *out = 0;
}
