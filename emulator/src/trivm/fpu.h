/* fpu.h - ternary floating point core (emulator/src/fpu.c). */
#ifndef FPU_H
#define FPU_H
#include <stdint.h>

enum { FV_ZERO, FV_NUM, FV_INF, FV_NAN };

/* a value: sign × m × 3^e (m exact, not necessarily normalized) */
typedef struct { int cls, sign; unsigned __int128 m; int64_t e; } FV;

/* x is the raw trits as an integer: one word (float) or lo + hi × 3^27 */
FV      fv_unpack(__int128 x, int dbl);
__int128 fv_pack(FV v, int dbl);
FV      fv_add(FV a, FV b, int dbl);
FV      fv_mul(FV a, FV b, int dbl);
FV      fv_div(FV a, FV b, int dbl);
FV      fv_sqrt(FV a, int dbl);
FV      fv_neg(FV a);
int     fv_cmp(FV a, FV b);              /* -1, 0, +1; unordered: +1 */
FV      fv_from_int(int64_t v, int dbl);
FV      fv_convert(FV a, int dbl);       /* round to the other format */
int64_t fv_to_int(FV a);                 /* truncate, saturate; NaN: 0 */
#endif
