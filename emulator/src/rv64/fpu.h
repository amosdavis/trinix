/* fpu.h - the F and D extensions of the RV64 core: what fpu.c (decode,
 * moves, compares), fphost.c (arithmetic on the host's IEEE unit) and
 * fpround.c (exact integer rounding) share. A value is passed as its
 * raw bits: a single in the low 32 bits, a double in all 64. */
#ifndef RV64_FPU_H
#define RV64_FPU_H

#include <stdint.h>

enum { FMT_S = 0, FMT_D = 1 };
enum { RM_RNE = 0, RM_RTZ = 1, RM_RDN = 2, RM_RUP = 3, RM_RMM = 4 };
enum { FL_NX = 1, FL_UF = 2, FL_OF = 4, FL_DZ = 8, FL_NV = 16 };
enum { FOP_ADD, FOP_SUB, FOP_MUL, FOP_DIV, FOP_SQRT, FOP_FMA };
enum { CVT_W = 0, CVT_WU = 1, CVT_L = 2, CVT_LU = 3 };

/* per format: sign bit, infinity, quiet bit, canonical NaN, smallest normal */
static const struct fpfmt {
    uint64_t sign, inf, quiet, nan, minnorm;
} fpf[2] = {
    { 0x80000000ULL, 0x7f800000ULL, 0x00400000ULL, 0x7fc00000ULL, 0x00800000ULL },
    { 1ULL << 63, 0x7ff0000000000000ULL, 1ULL << 51, 0x7ff8000000000000ULL, 1ULL << 52 },
};

static inline uint64_t fp_mag(int fmt, uint64_t v) { return v & ~fpf[fmt].sign; }
static inline int fp_isnan(int fmt, uint64_t v) { return fp_mag(fmt, v) > fpf[fmt].inf; }
static inline int fp_isinf(int fmt, uint64_t v) { return fp_mag(fmt, v) == fpf[fmt].inf; }
static inline int fp_issnan(int fmt, uint64_t v)
{
    return fp_isnan(fmt, v) && !(v & fpf[fmt].quiet);
}

/* fphost.c: add, sub, mul, div, sqrt (a only) and fused a*b+c */
uint64_t fp_arith(int fmt, int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl);

/* fpround.c */
uint64_t fp_soft(int fmt, int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl);
uint64_t fp_to_int(int fmt, int kind, uint64_t a, int rm, unsigned *fl);
uint64_t fp_from_int(int fmt, int kind, uint64_t x, int rm, unsigned *fl);
uint64_t fp_convert(int to, uint64_t a, int rm, unsigned *fl);   /* S <-> D */

#endif
