/* bfconv.h - IEEE binary32/binary64 conversions shared by trc and the
 * binary machines' libc (tools/trc/bfconv.c). Raw values: a double's
 * bits as limbs lo, hi (32 bits each); a float's in lo. Classes: 0
 * zero, 1 number, 2 infinity, 3 NaN. */
#ifndef BFCONV_H
#define BFCONV_H
void __bf_from_dec(char *d, int nd, long dexp, int sign, int dbl, long *lo, long *hi);
void __bf_from_hex(char *h, int nd, long bexp, int sign, int dbl, long *lo, long *hi);
int  __bf_digits(long lo, long hi, int dbl, int mode, int nd, char *out, long *dexp, int *sign);
long __bf_digits_len(long lo, long hi, int dbl, int mode, int nd);
void __bf_from_int(long ilo, long ihi, int uns, int dbl, long *lo, long *hi);
void __bf_to_int(long lo, long hi, int dbl, int uns, int bits, long *ilo, long *ihi);
int  __bf_arith(int op, long alo, long ahi, long blo, long bhi, int dbl, long *lo, long *hi);
void __bf_convert(long lo, long hi, int from_dbl, int to_dbl, long *rlo, long *rhi);
void __bf_neg(long lo, long hi, int dbl, long *rlo, long *rhi);
int  __bf_iszero(long lo, long hi, int dbl);
int  __bf_cmp(long alo, long ahi, long blo, long bhi, int dbl);
#endif
