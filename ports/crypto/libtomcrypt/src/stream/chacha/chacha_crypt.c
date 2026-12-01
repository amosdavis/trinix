/* LibTomCrypt, modular cryptographic library -- Tom St Denis
 *
 * LibTomCrypt is a library that provides various cryptographic
 * algorithms in a highly modular and flexible manner.
 *
 * The library is free for all purposes without any express
 * guarantee it works.
 */

/* The implementation is based on:
 * chacha-ref.c version 20080118
 * Public domain from D. J. Bernstein
 */

#include "tomcrypt.h"
#ifdef __trivm__
#include "tomcrypt_trivm.h"
#endif

#ifdef LTC_CHACHA

#ifdef __trivm__
/* trinix: ChaCha's additions want binary words and its XORs trits
 * (tomcrypt_trivm.h). Every word is kept both ways, XB binary and
 * XL, XH its trits; a step converts the word it has just made: after
 * an addition to trits (two table reads), after an XOR and rotation
 * to binary (four). A rotation by 16 is a swap of the halves, the
 * others a swap and a trit shift with a field insert. The keystream
 * comes out as 8-trit fields, which XOR with the input on trits. */
#define RL LTC_TRIVM_RL
#define M32 LTC_TRIVM_M32
/* s binary < 2^32 -> trits (l, h) */
#define TRI(s, l, h, y) y = s % 65536; l = t16[y]; y = s / 65536; h = t16[y];
/* trits (l, h) -> binary s */
#define BIN(s, l, h, y) \
   s = l8[__text(h, 8, 8)]; y = l8[__text(h, 0, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(l, 8, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(l, 0, 8)]; s = s * 256; s = s + y; s = M32 - 1 - s; s = s / 2;

/* QUARTERROUND(a, b, c, d) on XB/XL/XH; registers: va, vc binary,
 * al, ah, bl, bh, cl, ch, dl, dh trits */
#define QR(a, b, c, d) \
   va = XB[a]; y = XB[b]; va = va + y; va = va % M32;                 /* a += b */ \
   TRI(va, al, ah, y) y = XL[d]; dh = __tmul(y, al); y = XH[d]; dl = __tmul(y, ah); /* d ^= a; d <<<= 16 */ \
   BIN(t, dl, dh, y) vc = XB[c]; vc = vc + t; vc = vc % M32;          /* c += d */ \
   TRI(vc, cl, ch, y) y = XL[b]; bl = __tmul(y, cl); y = XH[b]; bh = __tmul(y, ch); /* b ^= c; b <<<= 12 */ \
   y = RL(bh, bl, 4); bh = RL(bl, bh, 4); bl = y; \
   BIN(t, bl, bh, y) va = va + t; va = va % M32;                      /* a += b */ \
   TRI(va, al, ah, y) dl = __tmul(dl, al); dh = __tmul(dh, ah);        /* d ^= a; d <<<= 8 */ \
   y = RL(dh, dl, 8); dh = RL(dl, dh, 8); dl = y; \
   BIN(t, dl, dh, y) XB[d] = t; vc = vc + t; vc = vc % M32;           /* c += d */ \
   TRI(vc, cl, ch, y) bl = __tmul(bl, cl); bh = __tmul(bh, ch);        /* b ^= c; b <<<= 7 */ \
   y = RL(bh, bl, 9); bh = RL(bl, bh, 9); bl = y; \
   XB[a] = va; XL[a] = al; XH[a] = ah; XB[c] = vc; XL[c] = cl; XH[c] = ch; \
   XL[d] = dl; XH[d] = dh; \
   XL[b] = bl; XH[b] = bh; BIN(t, bl, bh, y) XB[b] = t;

/* one block of keystream as 8-trit fields, byte i at ks[i] */
static void _chacha_block_trits(signed char *ks, const ulong32 *input, int rounds)
{
   long xb[16], xl[16], xh[16], *XB = xb, *XL = xl, *XH = xh;
   long va, vc, t, y, al, ah, bl, bh, cl, ch, dl, dh, *t16;
   signed char *l8;
   int i;

   LTC_TRIVM_INIT();
   t16 = ltc_trivm_t16;
   l8 = ltc_trivm_l8;
   for (i = 0; i < 16; i++) {
      t = input[i];
      xb[i] = t;
      TRI(t, al, ah, y)
      xl[i] = al;
      xh[i] = ah;
   }
   for (i = rounds; i > 0; i -= 2) {
      QR(0, 4, 8, 12)
      QR(1, 5, 9, 13)
      QR(2, 6, 10, 14)
      QR(3, 7, 11, 15)
      QR(0, 5, 10, 15)
      QR(1, 6, 11, 12)
      QR(2, 7, 8, 13)
      QR(3, 4, 9, 14)
   }
   for (i = 0; i < 16; i++) {
      t = xb[i];
      y = input[i];
      t = t + y;
      t = t % M32;
      TRI(t, al, ah, y)                     /* little-endian bytes */
      ks[4 * i] = (signed char)__text(al, 0, 8);
      ks[4 * i + 1] = (signed char)__text(al, 8, 8);
      ks[4 * i + 2] = (signed char)__text(ah, 0, 8);
      ks[4 * i + 3] = (signed char)__text(ah, 8, 8);
   }
#ifdef LTC_CLEAN_STACK
   zeromem(xb, sizeof xb); zeromem(xl, sizeof xl); zeromem(xh, sizeof xh);
#endif
}
#undef QR
#undef TRI
#undef BIN
#undef RL

/* out = in ^ the keystream fields ks, n bytes, on trits: the byte b as
 * 8 trits is t16[b] - 21520080 */
static void chacha_trivm_xor(unsigned char *out, const unsigned char *in, const signed char *ks, unsigned long n)
{
   long *t16 = ltc_trivm_t16, v, x;
   signed char *l8 = ltc_trivm_l8;
   unsigned long i;
   for (i = 0; i < n; i++) {
      v = in[i]; v = t16[v]; v = v - 21520080;
      x = ks[i]; v = __tmul(v, x);
      v = l8[v]; v = 255 - v;
      out[i] = (unsigned char)(v / 2);
   }
}

int chacha_crypt(chacha_state *st, const unsigned char *in, unsigned long inlen, unsigned char *out)
{
   signed char ks[64];
   unsigned long i, j;

   if (inlen == 0) return CRYPT_OK; /* nothing to do */
   LTC_ARGCHK(st        != NULL);
   LTC_ARGCHK(in        != NULL);
   LTC_ARGCHK(out       != NULL);
   LTC_ARGCHK(st->ivlen != 0);
   LTC_TRIVM_INIT();
   if (st->ksleft > 0) {
      j = MIN(st->ksleft, inlen);
      for (i = 0; i < j; ++i, st->ksleft--) {
         ks[i] = (signed char)(ltc_trivm_t16[st->kstream[64 - st->ksleft]] - 21520080);
      }
      chacha_trivm_xor(out, in, ks, j);
      inlen -= j;
      if (inlen == 0) return CRYPT_OK;
      out += j;
      in  += j;
   }
   for (;;) {
     _chacha_block_trits(ks, st->input, st->rounds);
     if (st->ivlen == 8) {
       /* IV-64bit, increment 64bit counter */
       if (0 == ++st->input[12] && 0 == ++st->input[13]) return CRYPT_OVERFLOW;
     }
     else {
       /* IV-96bit, increment 32bit counter */
       if (0 == ++st->input[12]) return CRYPT_OVERFLOW;
     }
     if (inlen <= 64) {
       chacha_trivm_xor(out, in, ks, inlen);
       st->ksleft = 64 - inlen;
       for (i = inlen; i < 64; ++i) st->kstream[i] = (unsigned char)((255 - ltc_trivm_l8[ks[i]]) / 2);
       return CRYPT_OK;
     }
     chacha_trivm_xor(out, in, ks, 64);
     inlen -= 64;
     out += 64;
     in  += 64;
   }
}
#else
#define QUARTERROUND(a,b,c,d) \
  x[a] += x[b]; x[d] = ROL(x[d] ^ x[a], 16); \
  x[c] += x[d]; x[b] = ROL(x[b] ^ x[c], 12); \
  x[a] += x[b]; x[d] = ROL(x[d] ^ x[a],  8); \
  x[c] += x[d]; x[b] = ROL(x[b] ^ x[c],  7);

static void _chacha_block(unsigned char *output, const ulong32 *input, int rounds)
{
   ulong32 x[16];
   int i;
   XMEMCPY(x, input, sizeof(x));
   for (i = rounds; i > 0; i -= 2) {
      QUARTERROUND(0, 4, 8,12)
      QUARTERROUND(1, 5, 9,13)
      QUARTERROUND(2, 6,10,14)
      QUARTERROUND(3, 7,11,15)
      QUARTERROUND(0, 5,10,15)
      QUARTERROUND(1, 6,11,12)
      QUARTERROUND(2, 7, 8,13)
      QUARTERROUND(3, 4, 9,14)
   }
   for (i = 0; i < 16; ++i) {
     x[i] += input[i];
     STORE32L(x[i], output + 4 * i);
   }
}

/**
   Encrypt (or decrypt) bytes of ciphertext (or plaintext) with ChaCha
   @param st      The ChaCha state
   @param in      The plaintext (or ciphertext)
   @param inlen   The length of the input (octets)
   @param out     [out] The ciphertext (or plaintext), length inlen
   @return CRYPT_OK if successful
*/
int chacha_crypt(chacha_state *st, const unsigned char *in, unsigned long inlen, unsigned char *out)
{
   unsigned char buf[64];
   unsigned long i, j;

   if (inlen == 0) return CRYPT_OK; /* nothing to do */

   LTC_ARGCHK(st        != NULL);
   LTC_ARGCHK(in        != NULL);
   LTC_ARGCHK(out       != NULL);
   LTC_ARGCHK(st->ivlen != 0);

   if (st->ksleft > 0) {
      j = MIN(st->ksleft, inlen);
      for (i = 0; i < j; ++i, st->ksleft--) out[i] = in[i] ^ st->kstream[64 - st->ksleft];
      inlen -= j;
      if (inlen == 0) return CRYPT_OK;
      out += j;
      in  += j;
   }
   for (;;) {
     _chacha_block(buf, st->input, st->rounds);
     if (st->ivlen == 8) {
       /* IV-64bit, increment 64bit counter */
       if (0 == ++st->input[12] && 0 == ++st->input[13]) return CRYPT_OVERFLOW;
     }
     else {
       /* IV-96bit, increment 32bit counter */
       if (0 == ++st->input[12]) return CRYPT_OVERFLOW;
     }
     if (inlen <= 64) {
       for (i = 0; i < inlen; ++i) out[i] = in[i] ^ buf[i];
       st->ksleft = 64 - inlen;
       for (i = inlen; i < 64; ++i) st->kstream[i] = buf[i];
       return CRYPT_OK;
     }
     for (i = 0; i < 64; ++i) out[i] = in[i] ^ buf[i];
     inlen -= 64;
     out += 64;
     in  += 64;
   }
}

#endif /* __trivm__ */
#endif

/* ref:         $Format:%D$ */
/* git commit:  $Format:%H$ */
/* commit time: $Format:%ai$ */
