/* fpconv.h - libc's conversions between the machine's floating point
 * and decimal (docs/ARCH.md step C4). printf's %e %f %g and strtod,
 * strtof and strtold go through these and nothing else; each machine
 * implements them for its floating point. trivm's are
 * os/lib/arch/trivm/fpconv.c, over tools/trc/tfconv.c (the exact
 * conversions trc itself uses); riscv64's are os/lib/arch/riscv64/
 * fpconv.c, over tools/trc/bfconv.c. */
#ifndef _FPCONV_H
#define _FPCONV_H
/* The decimal digits of *v, rounded half to even: mode 'e', nd
 * significant digits; mode 'f', nd digits after the point. out gets
 * the digits and a 0, *dexp the decimal exponent of the first digit,
 * *sign -1 or 1. __fp_digits_len is the room out needs. */
int __fp_digits(double *v, int mode, int nd, char *out, long *dexp, int *sign);
long __fp_digits_len(double *v, int mode, int nd);
/* *v = sign * d[0..nd-1] * 10^dexp (d a decimal integer, nd >= 0),
 * rounded once; overflow gives an infinity, underflow 0 */
void __fp_from_dec(char *d, int nd, long dexp, int sign, double *v);
void __fpf_from_dec(char *d, int nd, long dexp, int sign, float *v);
void __fp_nan(double *v);                 /* a quiet NaN */
void __fpf_nan(float *v);
#ifndef __trivm__
/* a binary machine's %a: the digits of a finite *v >= 0 as "1.hhhp+d"
 * (prec hex digits after the point, all when prec < 0), without the 0x;
 * returns the length */
int __fp_hex(double *v, int prec, int upper, char *out);
/* *v = sign * h[0..nd-1] (hex digits) * 2^bexp, rounded once */
void __fp_from_hex(char *h, int nd, long bexp, int sign, double *v);
void __fpf_from_hex(char *h, int nd, long bexp, int sign, float *v);
#endif
#endif
