/* cval.h - exact 64-bit target constants for the toolchain (cval.c).
 *
 * A target value is held as the two 32-bit limbs of its 64-bit two's
 * complement image, each 0..2^32-1, whatever the host: a trivm-hosted
 * tool has a 27-trit long (about +-2^41.8) whose & | ^ work in a 41-bit
 * window, so a value beyond that never goes through a host long. The
 * operations use only + - * / % on longs that stay below 2^40, which
 * gives the same results on a 64-bit host, on trivm and on riscv64
 * (docs/TOOLCHAIN-TARGETS.md §2.3).
 */
#ifndef CVAL_H
#define CVAL_H

struct cval { long lo, hi; };

#define CV_LIMB 4294967296L             /* 2^32 */

void cv_set(struct cval *r, long v);                     /* from a host long */
int cv_get(struct cval *a, long *v);                     /* to one: 0 if beyond a 27-trit word */
long cv_long(struct cval *a);                            /* to one, unchecked */
int cv_isneg(struct cval *a);                            /* bit 63 */
int cv_iszero(struct cval *a);
void cv_neg(struct cval *r, struct cval *a);
void cv_not(struct cval *r, struct cval *a);
void cv_add(struct cval *r, struct cval *a, struct cval *b);
void cv_sub(struct cval *r, struct cval *a, struct cval *b);
void cv_mul(struct cval *r, struct cval *a, struct cval *b);
int cv_div(struct cval *q, struct cval *m, struct cval *a, struct cval *b, int uns);  /* 0: b is 0 */
void cv_shl(struct cval *r, struct cval *a, long n);    /* n 0..63 */
void cv_shr(struct cval *r, struct cval *a, long n, int uns);
void cv_and(struct cval *r, struct cval *a, struct cval *b);
void cv_or(struct cval *r, struct cval *a, struct cval *b);
void cv_xor(struct cval *r, struct cval *a, struct cval *b);
int cv_cmp(struct cval *a, struct cval *b, int uns);    /* -1, 0, 1 */
void cv_wrap(struct cval *r, struct cval *a, int bits, int uns);   /* to a width of 1..64 bits */
int cv_digit(struct cval *r, long base, long d);        /* r = r*base + d; 1 when it wrapped */
int cv_text(char *buf, struct cval *a, int uns);        /* decimal; returns the length */
long cv_field(struct cval *a, int pos, int n);          /* bits pos..pos+n-1 (n <= 32) */
#endif
