/* tomcrypt_trivm.h - trinix: binary words kept as trits.
 *
 * trc computes C's & | ^ and variable shifts in software (os/lib/arch/trivm/rt.c),
 * some fifty instructions an operator. Like the gzip and bzip2 CRCs
 * this port keeps the bits of a word as trits instead: bit 0 is the trit
 * +1 and bit 1 the trit -1, sixteen bits to a machine word (lo = bits
 * 0..15, hi = bits 16..31 of a 32-bit word). One instruction each:
 *
 *     a ^ b = __tmul(a, b)    a & b = __tmax(a, b)
 *     a | b = __tmin(a, b)    ~a    = -a
 *
 * and a rotation or shift is a trit shift plus a field insert (TINS).
 * Additions need the binary value. L(t) = sum t_i 2^i of a trit vector
 * gives it, (2^32 - 1 - L(t)) / 2, and L is linear in the trits: for two
 * words x and y the trits u_i = (x_i + y_i) / 2 (each -1, 0 or +1, one
 * instruction pair: LTC_TRIVM_CONS) give x + y = 2^32 - 1 - L(u), so one
 * conversion adds two words. L is read from a table, eight trits at a
 * time. The other way, a binary 16-bit value is a table entry.
 */
#ifndef TOMCRYPT_TRIVM_H_
#define TOMCRYPT_TRIVM_H_

#define LTC_TRIVM_ONES 21523360L        /* sixteen +1 trits: 16 zero bits */
#define LTC_TRIVM_M32  4294967296L

extern long ltc_trivm_t16[65536];      /* the 16 trits of each 16-bit value */
extern signed char *ltc_trivm_l8;      /* L of an 8-trit field, -3280..3280 */
extern int ltc_trivm_ready;
void ltc_trivm_init(void);

#define LTC_TRIVM_INIT() do { if (!ltc_trivm_ready) ltc_trivm_init(); } while (0)

/* the low half of a 32-bit rotation right by r, 0 < r < 16, of the word
 * (lo, hi); the high half is LTC_TRIVM_RL(hi, lo, r). A rotation by
 * 16 + r swaps the halves first. */
#define LTC_TRIVM_RL(lo, hi, r) __tins(__tshl(lo, -(r)), hi, 16 - (r), r)
/* the high half of a logical shift right by r (zeros come in) */
#define LTC_TRIVM_SRH(hi, r) __tins(__tshl(hi, -(r)), LTC_TRIVM_ONES, 16 - (r), r)

/* (x + y) / 2 tritwise, for x, y of +-1 trits */
#define LTC_TRIVM_CONS(x, y) __tmul(x, __tmax(__tmul(x, y), 0))

/* the 64-bit big-endian bit count of a hash's padding, from a long */
#define LTC_TRIVM_STORE_LEN(len, b) do { \
      long l_ = (len); int i_; \
      for (i_ = 7; i_ >= 0; i_--) { (b)[i_] = (unsigned char)(l_ % 256); l_ = l_ / 256; } \
   } while (0)

/* L(t) of a 32-bit trit word (lo, hi) */
#define LTC_TRIVM_L32(l8, lo, hi) \
   ((long)l8[__text(lo, 0, 8)] + 256 * (long)l8[__text(lo, 8, 8)] \
    + 65536 * (long)l8[__text(hi, 0, 8)] + 16777216 * (long)l8[__text(hi, 8, 8)])


#ifdef LTC_RIJNDAEL
/* one AES block of CTR mode on trits: ct = AES(ctr) ^ pt (aes.c) */
int rijndael_trivm_ctr(const unsigned char *ctr, const unsigned char *pt, unsigned char *ct, symmetric_key *skey);
#endif

#endif
