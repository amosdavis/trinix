/* tri.h - binary-coded ternary (BCT) word: 27 trits in uint64, 2 bits/trit.
 *
 * Trit codes: 00 = 0 (NULL), 01 = +1 (TRUE), 10 = -1 (FALSE). 11 = invalid.
 * Trit i occupies bits [2i, 2i+1]; trit 0 is least significant (3^0).
 * Balanced (symmetric) ternary: word range is ±(3^27 - 1)/2.
 */
#ifndef TRI_H
#define TRI_H

#include <stdint.h>
#include <stdbool.h>

#define TRI_NTRITS   27
#define TRI_TRYTE    9                     /* trits per tryte */
#define TRI_WORD_TRYTES 3                  /* trytes per word */

/* value domain */
#define TRI_POW27    7625597484987LL       /* 3^27 */
#define TRI_MAX      ((TRI_POW27 - 1) / 2) /*  3812798742493 */
#define TRI_MIN      (-TRI_MAX)            /* -3812798742493 */

/* BCT masks */
#define TRI_POS_MASK 0x5555555555555555ULL /* +1 bits: bit 2i   */
#define TRI_NEG_MASK 0xAAAAAAAAAAAAAAAAULL /* -1 bits: bit 2i+1 */
#define TRI_WORD_MASK ((1ULL << (2 * TRI_NTRITS)) - 1) /* low 54 bits */
/* trit -> 2-bit BCT code: 0->00, +1->01, -1->10 */
#define TRI_CODE(t) ((t) == 0 ? 0 : (t) > 0 ? 1 : 2)

typedef uint64_t bct;   /* packed 27-trit word */
typedef int8_t   trit;  /* single trit: -1, 0, +1 */

/* ---- codec (LUT-based, init once) ---- */
void   tri_init(void);
bct    tri_encode(int64_t v);      /* value -> BCT, wraps mod 3^27 */
int64_t tri_decode(bct w);         /* BCT -> value */

/* extract k trits starting at trit position p as signed value (balanced) */
int64_t tri_field(bct w, int pos, int ntrits);
/* insert signed value into field [pos, pos+ntrits) */
bct    tri_setfield(bct w, int pos, int ntrits, int64_t v);
/* single trit */
trit   tri_get(bct w, int pos);
bct    tri_put(bct w, int pos, trit t);

/* ---- cheap mask ops (no decode) ---- */
static inline bct tri_not(bct a) {           /* tritwise negation: +1<->-1 */
    return ((a & TRI_POS_MASK) << 1) | ((a & TRI_NEG_MASK) >> 1);
}
static inline bct tri_min(bct a, bct b) {    /* tritwise min (AND-like) */
    return ((a | b) & TRI_NEG_MASK) | ((a & b) & TRI_POS_MASK);
}
static inline bct tri_max(bct a, bct b) {    /* tritwise max (OR-like) */
    return ((a | b) & TRI_POS_MASK) | ((a & b) & TRI_NEG_MASK);
}
/* tritwise "consensus"/xor-like: a==b ? a : 0  — Łukasiewicz eq via masks */
bct tri_eq(bct a, bct b);

/* shift by whole trits: n>0 shifts toward higher trits (multiply by 3^n) */
bct tri_shift(bct a, int ntrits);

/* ---- arithmetic (decode/compute/encode) ---- */
static inline int64_t tri_wrap(int64_t v) {  /* wrap into [TRI_MIN, TRI_MAX] */
    if (v >= TRI_MIN && v <= TRI_MAX) return v;   /* almost always: no division */
    v %= TRI_POW27;
    if (v > TRI_MAX) v -= TRI_POW27;
    if (v < TRI_MIN) v += TRI_POW27;
    return v;
}
static inline bct tri_add(bct a, bct b) { return tri_encode(tri_wrap(tri_decode(a) + tri_decode(b))); }
static inline bct tri_sub(bct a, bct b) { return tri_encode(tri_wrap(tri_decode(a) - tri_decode(b))); }
static inline bct tri_mul(bct a, bct b) { return tri_encode(tri_wrap(tri_decode(a) * tri_decode(b))); }
static inline bct tri_div(bct a, bct b) { return tri_encode(tri_decode(a) / tri_decode(b)); }
static inline bct tri_mod(bct a, bct b) { return tri_encode(tri_decode(a) % tri_decode(b)); }

/* trit sign of word value: -1, 0, +1 */
static inline trit tri_sign(bct a) { int64_t v = tri_decode(a); return (trit)((v > 0) - (v < 0)); }

/* debug print: "+-0..." most significant first */
void tri_str(bct w, char *out); /* out >= 28 chars */

#endif
