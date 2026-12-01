/* LibTomCrypt, modular cryptographic library -- Tom St Denis
 *
 * LibTomCrypt is a library that provides various cryptographic
 * algorithms in a highly modular and flexible manner.
 *
 * The library is free for all purposes without any express
 * guarantee it works.
 */

/* The implementation is based on:
 * Public Domain poly1305 from Andrew Moon
 * https://github.com/floodyberry/poly1305-donna
 */

#include "tomcrypt.h"

#ifdef LTC_POLY1305

#ifdef __trivm__
/* trinix: h and r as ten 13-bit limbs in signed machine words (the
 * radix divides 130, so 2^130 = 5 folds a column onto another), with
 * s = 5 r kept beside r. A column of h * r is ten products below 2^14
 * times 5 * 2^13: under 2^33, far inside a word, where upstream's
 * 26-bit limbs need 64-bit products (software on trinix). Product
 * scanning, the carry chained from column to column. */
#define PM(i, v, j) x = g[i]; y = v[j]; w += x * y;
#define PC(k) q = w / 8192; o[k] = w - q * 8192; c = q;

static void _poly1305_block(poly1305_state *st, const unsigned char *m, unsigned long inlen)
{
   long *r = st->r, *s = st->s, *h = st->h;
   long g[10], o[10], w, c, q, x, y, hibit = st->final ? 0 : 2048;

   while (inlen >= 16) {
      /* h += m (and 2^128), limb by limb */
      g[0] = h[0] + m[0] + (m[1] % 32) * 256;
      g[1] = h[1] + (m[1] / 32) + m[2] * 8 + (m[3] % 4) * 2048;
      g[2] = h[2] + (m[3] / 4) + (m[4] % 128) * 64;
      g[3] = h[3] + (m[4] / 128) + m[5] * 2 + (m[6] % 16) * 512;
      g[4] = h[4] + (m[6] / 16) + m[7] * 16 + (m[8] % 2) * 4096;
      g[5] = h[5] + (m[8] / 2) + (m[9] % 64) * 128;
      g[6] = h[6] + (m[9] / 64) + m[10] * 4 + (m[11] % 8) * 1024;
      g[7] = h[7] + (m[11] / 8) + m[12] * 32;
      g[8] = h[8] + m[13] + (m[14] % 32) * 256;
      g[9] = h[9] + (m[14] / 32) + m[15] * 8 + hibit;
      /* h = g * r mod 2^130 - 5, partly reduced */
      c = 0;
      w = c; PM(0,r,0) PM(1,s,9) PM(2,s,8) PM(3,s,7) PM(4,s,6) PM(5,s,5) PM(6,s,4) PM(7,s,3) PM(8,s,2) PM(9,s,1) PC(0)
      w = c; PM(0,r,1) PM(1,r,0) PM(2,s,9) PM(3,s,8) PM(4,s,7) PM(5,s,6) PM(6,s,5) PM(7,s,4) PM(8,s,3) PM(9,s,2) PC(1)
      w = c; PM(0,r,2) PM(1,r,1) PM(2,r,0) PM(3,s,9) PM(4,s,8) PM(5,s,7) PM(6,s,6) PM(7,s,5) PM(8,s,4) PM(9,s,3) PC(2)
      w = c; PM(0,r,3) PM(1,r,2) PM(2,r,1) PM(3,r,0) PM(4,s,9) PM(5,s,8) PM(6,s,7) PM(7,s,6) PM(8,s,5) PM(9,s,4) PC(3)
      w = c; PM(0,r,4) PM(1,r,3) PM(2,r,2) PM(3,r,1) PM(4,r,0) PM(5,s,9) PM(6,s,8) PM(7,s,7) PM(8,s,6) PM(9,s,5) PC(4)
      w = c; PM(0,r,5) PM(1,r,4) PM(2,r,3) PM(3,r,2) PM(4,r,1) PM(5,r,0) PM(6,s,9) PM(7,s,8) PM(8,s,7) PM(9,s,6) PC(5)
      w = c; PM(0,r,6) PM(1,r,5) PM(2,r,4) PM(3,r,3) PM(4,r,2) PM(5,r,1) PM(6,r,0) PM(7,s,9) PM(8,s,8) PM(9,s,7) PC(6)
      w = c; PM(0,r,7) PM(1,r,6) PM(2,r,5) PM(3,r,4) PM(4,r,3) PM(5,r,2) PM(6,r,1) PM(7,r,0) PM(8,s,9) PM(9,s,8) PC(7)
      w = c; PM(0,r,8) PM(1,r,7) PM(2,r,6) PM(3,r,5) PM(4,r,4) PM(5,r,3) PM(6,r,2) PM(7,r,1) PM(8,r,0) PM(9,s,9) PC(8)
      w = c; PM(0,r,9) PM(1,r,8) PM(2,r,7) PM(3,r,6) PM(4,r,5) PM(5,r,4) PM(6,r,3) PM(7,r,2) PM(8,r,1) PM(9,r,0) PC(9)
      /* the carry out of limb 9 is a multiple of 2^130 = 5 */
      w = o[0] + 5 * c;
      q = w / 8192;
      h[0] = w - q * 8192;
      h[1] = o[1] + q;
      h[2] = o[2]; h[3] = o[3]; h[4] = o[4]; h[5] = o[5];
      h[6] = o[6]; h[7] = o[7]; h[8] = o[8]; h[9] = o[9];
      m += 16;
      inlen -= 16;
   }
}

int poly1305_init(poly1305_state *st, const unsigned char *key, unsigned long keylen)
{
   unsigned char k[16];
   const unsigned char *m = k;
   int i;

   LTC_ARGCHK(st  != NULL);
   LTC_ARGCHK(key != NULL);
   LTC_ARGCHK(keylen == 32);

   /* r &= 0x0ffffffc0ffffffc0ffffffc0fffffff, on the bytes */
   for (i = 0; i < 16; i++) k[i] = key[i];
   k[3] %= 16; k[7] %= 16; k[11] %= 16; k[15] %= 16;
   k[4] -= k[4] % 4; k[8] -= k[8] % 4; k[12] -= k[12] % 4;
   st->r[0] = m[0] + (m[1] % 32) * 256;
   st->r[1] = (m[1] / 32) + m[2] * 8 + (m[3] % 4) * 2048;
   st->r[2] = (m[3] / 4) + (m[4] % 128) * 64;
   st->r[3] = (m[4] / 128) + m[5] * 2 + (m[6] % 16) * 512;
   st->r[4] = (m[6] / 16) + m[7] * 16 + (m[8] % 2) * 4096;
   st->r[5] = (m[8] / 2) + (m[9] % 64) * 128;
   st->r[6] = (m[9] / 64) + m[10] * 4 + (m[11] % 8) * 1024;
   st->r[7] = (m[11] / 8) + m[12] * 32;
   st->r[8] = m[13] + (m[14] % 32) * 256;
   st->r[9] = (m[14] / 32) + m[15] * 8;
   for (i = 0; i < 10; i++) {
      st->s[i] = 5 * st->r[i];
      st->h[i] = 0;
   }
   for (i = 0; i < 16; i++) st->pad[i] = key[16 + i];
   zeromem(k, sizeof k);
   st->leftover = 0;
   st->final = 0;
   return CRYPT_OK;
}
#else
/* internal only */
static void _poly1305_block(poly1305_state *st, const unsigned char *in, unsigned long inlen)
{
   const unsigned long hibit = (st->final) ? 0 : (1UL << 24); /* 1 << 128 */
   ulong32 r0,r1,r2,r3,r4;
   ulong32 s1,s2,s3,s4;
   ulong32 h0,h1,h2,h3,h4;
   ulong32 tmp;
   ulong64 d0,d1,d2,d3,d4;
   ulong32 c;

   r0 = st->r[0];
   r1 = st->r[1];
   r2 = st->r[2];
   r3 = st->r[3];
   r4 = st->r[4];

   s1 = r1 * 5;
   s2 = r2 * 5;
   s3 = r3 * 5;
   s4 = r4 * 5;

   h0 = st->h[0];
   h1 = st->h[1];
   h2 = st->h[2];
   h3 = st->h[3];
   h4 = st->h[4];

   while (inlen >= 16) {
      /* h += in[i] */
      LOAD32L(tmp, in+ 0); h0 += (tmp     ) & 0x3ffffff;
      LOAD32L(tmp, in+ 3); h1 += (tmp >> 2) & 0x3ffffff;
      LOAD32L(tmp, in+ 6); h2 += (tmp >> 4) & 0x3ffffff;
      LOAD32L(tmp, in+ 9); h3 += (tmp >> 6) & 0x3ffffff;
      LOAD32L(tmp, in+12); h4 += (tmp >> 8) | hibit;

      /* h *= r */
      d0 = ((ulong64)h0 * r0) + ((ulong64)h1 * s4) + ((ulong64)h2 * s3) + ((ulong64)h3 * s2) + ((ulong64)h4 * s1);
      d1 = ((ulong64)h0 * r1) + ((ulong64)h1 * r0) + ((ulong64)h2 * s4) + ((ulong64)h3 * s3) + ((ulong64)h4 * s2);
      d2 = ((ulong64)h0 * r2) + ((ulong64)h1 * r1) + ((ulong64)h2 * r0) + ((ulong64)h3 * s4) + ((ulong64)h4 * s3);
      d3 = ((ulong64)h0 * r3) + ((ulong64)h1 * r2) + ((ulong64)h2 * r1) + ((ulong64)h3 * r0) + ((ulong64)h4 * s4);
      d4 = ((ulong64)h0 * r4) + ((ulong64)h1 * r3) + ((ulong64)h2 * r2) + ((ulong64)h3 * r1) + ((ulong64)h4 * r0);

      /* (partial) h %= p */
                    c = (ulong32)(d0 >> 26); h0 = (ulong32)d0 & 0x3ffffff;
      d1 += c;      c = (ulong32)(d1 >> 26); h1 = (ulong32)d1 & 0x3ffffff;
      d2 += c;      c = (ulong32)(d2 >> 26); h2 = (ulong32)d2 & 0x3ffffff;
      d3 += c;      c = (ulong32)(d3 >> 26); h3 = (ulong32)d3 & 0x3ffffff;
      d4 += c;      c = (ulong32)(d4 >> 26); h4 = (ulong32)d4 & 0x3ffffff;
      h0 += c * 5;  c =          (h0 >> 26); h0 =          h0 & 0x3ffffff;
      h1 += c;

      in += 16;
      inlen -= 16;
   }

   st->h[0] = h0;
   st->h[1] = h1;
   st->h[2] = h2;
   st->h[3] = h3;
   st->h[4] = h4;
}

/**
   Initialize an POLY1305 context.
   @param st       The POLY1305 state
   @param key      The secret key
   @param keylen   The length of the secret key (octets)
   @return CRYPT_OK if successful
*/
int poly1305_init(poly1305_state *st, const unsigned char *key, unsigned long keylen)
{
   LTC_ARGCHK(st  != NULL);
   LTC_ARGCHK(key != NULL);
   LTC_ARGCHK(keylen == 32);

   /* r &= 0xffffffc0ffffffc0ffffffc0fffffff */
   LOAD32L(st->r[0], key +  0); st->r[0] = (st->r[0]     ) & 0x3ffffff;
   LOAD32L(st->r[1], key +  3); st->r[1] = (st->r[1] >> 2) & 0x3ffff03;
   LOAD32L(st->r[2], key +  6); st->r[2] = (st->r[2] >> 4) & 0x3ffc0ff;
   LOAD32L(st->r[3], key +  9); st->r[3] = (st->r[3] >> 6) & 0x3f03fff;
   LOAD32L(st->r[4], key + 12); st->r[4] = (st->r[4] >> 8) & 0x00fffff;

   /* h = 0 */
   st->h[0] = 0;
   st->h[1] = 0;
   st->h[2] = 0;
   st->h[3] = 0;
   st->h[4] = 0;

   /* save pad for later */
   LOAD32L(st->pad[0], key + 16);
   LOAD32L(st->pad[1], key + 20);
   LOAD32L(st->pad[2], key + 24);
   LOAD32L(st->pad[3], key + 28);

   st->leftover = 0;
   st->final = 0;
   return CRYPT_OK;
}

#endif /* __trivm__ */

/**
  Process data through POLY1305
  @param st      The POLY1305 state
  @param in      The data to send through HMAC
  @param inlen   The length of the data to HMAC (octets)
  @return CRYPT_OK if successful
*/
int poly1305_process(poly1305_state *st, const unsigned char *in, unsigned long inlen)
{
   unsigned long i;

   if (inlen == 0) return CRYPT_OK; /* nothing to do */
   LTC_ARGCHK(st != NULL);
   LTC_ARGCHK(in != NULL);

   /* handle leftover */
   if (st->leftover) {
      unsigned long want = (16 - st->leftover);
      if (want > inlen) want = inlen;
      for (i = 0; i < want; i++) st->buffer[st->leftover + i] = in[i];
      inlen -= want;
      in += want;
      st->leftover += want;
      if (st->leftover < 16) return CRYPT_OK;
      _poly1305_block(st, st->buffer, 16);
      st->leftover = 0;
   }

   /* process full blocks */
   if (inlen >= 16) {
      unsigned long want = (inlen & ~(16 - 1));
      _poly1305_block(st, in, want);
      in += want;
      inlen -= want;
   }

   /* store leftover */
   if (inlen) {
      for (i = 0; i < inlen; i++) st->buffer[st->leftover + i] = in[i];
      st->leftover += inlen;
   }
   return CRYPT_OK;
}

#ifdef __trivm__
int poly1305_done(poly1305_state *st, unsigned char *mac, unsigned long *maclen)
{
   long h[10], g[10], c, acc;
   int i, nb, j;

   LTC_ARGCHK(st     != NULL);
   LTC_ARGCHK(mac    != NULL);
   LTC_ARGCHK(maclen != NULL);
   LTC_ARGCHK(*maclen >= 16);

   if (st->leftover) {
      unsigned long i = st->leftover;
      st->buffer[i++] = 1;
      for (; i < 16; i++) st->buffer[i] = 0;
      st->final = 1;
      _poly1305_block(st, st->buffer, 16);
   }

   /* carry h fully: limbs 0..8191 (floor carries), twice around */
   for (i = 0; i < 10; i++) h[i] = st->h[i];
   for (j = 0; j < 2; j++) {
      for (i = 0; i < 9; i++) {
         c = h[i] >> 13;
         h[i] -= c * 8192;
         h[i + 1] += c;
      }
      c = h[9] >> 13;
      h[9] -= c * 8192;
      h[0] += 5 * c;
   }
   c = h[0] >> 13; h[0] -= c * 8192; h[1] += c;
   /* h < 2^130 + a little: h - p = h + 5 - 2^130; take it if not negative */
   c = 5;
   for (i = 0; i < 10; i++) {
      g[i] = h[i] + c;
      c = g[i] >> 13;
      g[i] -= c * 8192;
   }
   if (c > 0) for (i = 0; i < 10; i++) h[i] = g[i];   /* h >= p */
   /* mac = (h + pad) mod 2^128, byte by byte */
   acc = 0; nb = 0; j = 0; c = 0;
   for (i = 0; i < 10 && j < 16; i++) {
      acc += h[i] << nb;
      nb += 13;
      while (nb >= 8 && j < 16) {
         c += acc % 256 + st->pad[j];
         mac[j++] = (unsigned char)(c % 256);
         c /= 256;
         acc /= 256;
         nb -= 8;
      }
   }
   zeromem(st, sizeof(poly1305_state));
   *maclen = 16;
   return CRYPT_OK;
}
#else
/**
   Terminate a POLY1305 session
   @param st      The POLY1305 state
   @param mac     [out] The destination of the POLY1305 authentication tag
   @param maclen  [in/out]  The max size and resulting size of the POLY1305 authentication tag
   @return CRYPT_OK if successful
*/
int poly1305_done(poly1305_state *st, unsigned char *mac, unsigned long *maclen)
{
   ulong32 h0,h1,h2,h3,h4,c;
   ulong32 g0,g1,g2,g3,g4;
   ulong64 f;
   ulong32 mask;

   LTC_ARGCHK(st     != NULL);
   LTC_ARGCHK(mac    != NULL);
   LTC_ARGCHK(maclen != NULL);
   LTC_ARGCHK(*maclen >= 16);

   /* process the remaining block */
   if (st->leftover) {
      unsigned long i = st->leftover;
      st->buffer[i++] = 1;
      for (; i < 16; i++) st->buffer[i] = 0;
      st->final = 1;
      _poly1305_block(st, st->buffer, 16);
   }

   /* fully carry h */
   h0 = st->h[0];
   h1 = st->h[1];
   h2 = st->h[2];
   h3 = st->h[3];
   h4 = st->h[4];

                c = h1 >> 26; h1 = h1 & 0x3ffffff;
   h2 +=     c; c = h2 >> 26; h2 = h2 & 0x3ffffff;
   h3 +=     c; c = h3 >> 26; h3 = h3 & 0x3ffffff;
   h4 +=     c; c = h4 >> 26; h4 = h4 & 0x3ffffff;
   h0 += c * 5; c = h0 >> 26; h0 = h0 & 0x3ffffff;
   h1 +=     c;

   /* compute h + -p */
   g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
   g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
   g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
   g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
   g4 = h4 + c - (1UL << 26);

   /* select h if h < p, or h + -p if h >= p */
   mask = (g4 >> 31) - 1;
   g0 &= mask;
   g1 &= mask;
   g2 &= mask;
   g3 &= mask;
   g4 &= mask;
   mask = ~mask;
   h0 = (h0 & mask) | g0;
   h1 = (h1 & mask) | g1;
   h2 = (h2 & mask) | g2;
   h3 = (h3 & mask) | g3;
   h4 = (h4 & mask) | g4;

   /* h = h % (2^128) */
   h0 = ((h0      ) | (h1 << 26)) & 0xffffffff;
   h1 = ((h1 >>  6) | (h2 << 20)) & 0xffffffff;
   h2 = ((h2 >> 12) | (h3 << 14)) & 0xffffffff;
   h3 = ((h3 >> 18) | (h4 <<  8)) & 0xffffffff;

   /* mac = (h + pad) % (2^128) */
   f = (ulong64)h0 + st->pad[0]            ; h0 = (ulong32)f;
   f = (ulong64)h1 + st->pad[1] + (f >> 32); h1 = (ulong32)f;
   f = (ulong64)h2 + st->pad[2] + (f >> 32); h2 = (ulong32)f;
   f = (ulong64)h3 + st->pad[3] + (f >> 32); h3 = (ulong32)f;

   STORE32L(h0, mac +  0);
   STORE32L(h1, mac +  4);
   STORE32L(h2, mac +  8);
   STORE32L(h3, mac + 12);

   /* zero out the state */
   st->h[0] = 0;
   st->h[1] = 0;
   st->h[2] = 0;
   st->h[3] = 0;
   st->h[4] = 0;
   st->r[0] = 0;
   st->r[1] = 0;
   st->r[2] = 0;
   st->r[3] = 0;
   st->r[4] = 0;
   st->pad[0] = 0;
   st->pad[1] = 0;
   st->pad[2] = 0;
   st->pad[3] = 0;

   *maclen = 16;
   return CRYPT_OK;
}
#endif /* __trivm__ */

#endif

/* ref:         $Format:%D$ */
/* git commit:  $Format:%H$ */
/* commit time: $Format:%ai$ */
