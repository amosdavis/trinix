/* tfconv.h - ternary float conversions shared by trc and libc
 * (tools/trc/tfconv.c). Raw values: float = lo (one word), double =
 * lo, hi. Classes: 0 zero, 1 number, 2 infinity, 3 NaN. */
#ifndef TFCONV_H
#define TFCONV_H
void __tf_from_dec(char *d, int nd, long dexp, int sign, int dbl, long *lo, long *hi);
void __tf_from_long(long v, int dbl, long *lo, long *hi);
void __tf_convert(long lo, long hi, int from_dbl, int to_dbl, long *rlo, long *rhi);
void __tf_neg(long lo, long hi, int dbl, long *rlo, long *rhi);
void __tf_special(int cls, int sign, int dbl, long *lo, long *hi);
int  __tf_digits(long lo, long hi, int dbl, int mode, int nd, char *out, long *dexp, int *sign);
long __tf_digits_len(long lo, long hi, int dbl, int mode, int nd);
long __tf_to_long(long lo, long hi, int dbl);
int  __tf_arith(int op, long alo, long ahi, long blo, long bhi, int dbl, long *lo, long *hi);
int  __tf_iszero(long lo, long hi, int dbl);
#endif
