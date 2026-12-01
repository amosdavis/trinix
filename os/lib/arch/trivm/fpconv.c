/* fpconv.c - trivm's side of libc's float conversions (os/lib/fpconv.h,
 * docs/ARCH.md step C4): a ternary double is two words, a float one,
 * and tools/trc/tfconv.c converts them exactly. */
#include "../../fpconv.h"

int __tf_digits(long lo, long hi, int dbl, int mode, int nd, char *out, long *dexp, int *sign);
long __tf_digits_len(long lo, long hi, int dbl, int mode, int nd);
void __tf_from_dec(char *d, int nd, long dexp, int sign, int dbl, long *lo, long *hi);

int __fp_digits(double *v, int mode, int nd, char *out, long *dexp, int *sign)
{
    long *w = (long *)v;
    return __tf_digits(w[0], w[1], 1, mode, nd, out, dexp, sign);
}

long __fp_digits_len(double *v, int mode, int nd)
{
    long *w = (long *)v;
    return __tf_digits_len(w[0], w[1], 1, mode, nd);
}

void __fp_from_dec(char *d, int nd, long dexp, int sign, double *v)
{
    long *w = (long *)v;
    __tf_from_dec(d, nd, dexp, sign, 1, &w[0], &w[1]);
}

void __fpf_from_dec(char *d, int nd, long dexp, int sign, float *v)
{
    long hi;                            /* tfconv writes it for a float too */
    __tf_from_dec(d, nd, dexp, sign, 0, (long *)v, &hi);
}

/* the NaN words stdlib.c has always written */
void __fp_nan(double *v)
{
    long *w = (long *)v;
    w[0] = 0;
    w[1] = 9841L * 387420489L;
}

void __fpf_nan(float *v) { *(long *)v = 364L * 10460353203L; }
