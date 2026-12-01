/* LibTomCrypt, modular cryptographic library -- Tom St Denis
 *
 * LibTomCrypt is a library that provides various cryptographic
 * algorithms in a highly modular and flexible manner.
 *
 * The library is free for all purposes without any express
 * guarantee it works.
 */
#include "tomcrypt.h"
#ifdef __trivm__
#include "tomcrypt_trivm.h"
#endif

/**
  @file sha1.c
  LTC_SHA1 code by Tom St Denis
*/


#ifdef LTC_SHA1

const struct ltc_hash_descriptor sha1_desc =
{
    "sha1",
    2,
    20,
    64,

    /* OID */
   { 1, 3, 14, 3, 2, 26,  },
   6,

    &sha1_init,
    &sha1_process,
    &sha1_done,
    &sha1_test,
    NULL
};

#define F0(x,y,z)  (z ^ (x & (y ^ z)))
#define F1(x,y,z)  (x ^ y ^ z)
#define F2(x,y,z)  ((x & y) | (z & (x | y)))
#define F3(x,y,z)  (x ^ y ^ z)

#ifdef __trivm__
/* trinix: on trits (tomcrypt_trivm.h), as sha256.c. Every word of
 * the state is an earlier a: at round t, a = H[t+4], b = H[t+3],
 * c = rol30(H[t+2]), d = rol30(H[t+1]), e = rol30(H[t]). An entry of
 * H holds the trits (lo, hi) of the word and of its rol30, and the
 * binary of its rol30 (e is only added). */
#define RL  LTC_TRIVM_RL
#define CONS2(x, y, z) z = __tmul(x, y); z = __tmax(z, 0); x = __tmul(x, z);
#define L32(s, lo, hi, y) \
   s = l8[__text(hi, 8, 8)]; y = l8[__text(hi, 0, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(lo, 8, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(lo, 0, 8)]; s = s * 256; s = s + y;
/* an H entry at p[o..o+4] from the binary s < 2^32 */
#define HENT(p, o, s, y, l, h) \
   y = s % 65536; l = t16[y]; y = s / 65536; h = t16[y]; p[o] = l; p[o + 1] = h; \
   y = RL(l, h, 2); p[o + 2] = y; y = RL(h, l, 2); p[o + 3] = y; \
   y = s % 4; y = y * 1073741824; s = s / 4; s = s + y; p[o + 4] = s;

/* W[16..79] at p (3 longs each: lo, hi, binary + K) */
static void sha1_trivm_schedule(long *p)
{
   long lo, hi, x, y, s, *t16 = ltc_trivm_t16, *end = p + 3 * 80;
   signed char *l8 = ltc_trivm_l8;
   for (p += 3 * 16; p < end; p += 3) {
      lo = p[-9]; x = p[-24]; lo = __tmul(lo, x); x = p[-42]; lo = __tmul(lo, x); x = p[-48]; lo = __tmul(lo, x);
      hi = p[-8]; x = p[-23]; hi = __tmul(hi, x); x = p[-41]; hi = __tmul(hi, x); x = p[-47]; hi = __tmul(hi, x);
      x = RL(hi, lo, 15); hi = RL(lo, hi, 15); lo = x;      /* rol 1 = ror 31 */
      p[0] = lo; p[1] = hi;
      L32(s, lo, hi, y)
      p[2] = (LTC_TRIVM_M32 - 1 - s) / 2;
   }
   for (p = end - 3 * 80; p < end; p += 3) {
      s = p - (end - 3 * 80) < 3 * 20 ? 0x5a827999L : p - (end - 3 * 80) < 3 * 40 ? 0x6ed9eba1L :
          p - (end - 3 * 80) < 3 * 60 ? 0x8f1bbcdcL : 0xca62c1d6L;
      p[2] += s;
   }
}

static void sha1_trivm_rounds(long *ph, long *pw)
{
   long lo, hi, x, y, z, u, s, t, *t16 = ltc_trivm_t16;
   signed char *l8 = ltc_trivm_l8;
   int i;
   for (i = 0; i < 80; i++, ph += 5, pw += 3) {
      lo = ph[20]; hi = ph[21];                    /* a */
      x = RL(hi, lo, 11); u = RL(lo, hi, 11);        /* rol 5 = ror 27 */
      lo = ph[15]; hi = ph[16];                    /* b; c = ph[12..13], d = ph[7..8] */
      if (i < 20) {                                /* d ^ (b & (c ^ d)) */
         y = ph[12]; z = ph[7]; y = __tmul(y, z); y = __tmax(lo, y); y = __tmul(y, z);
         CONS2(x, y, z)
         y = ph[13]; z = ph[8]; y = __tmul(y, z); y = __tmax(hi, y); y = __tmul(y, z);
         CONS2(u, y, z)
      } else if (i >= 40 && i < 60) {              /* (b & c) | (d & (b | c)) */
         y = ph[12]; z = __tmin(lo, y); y = __tmax(lo, y); t = ph[7]; z = __tmax(z, t); y = __tmin(y, z);
         CONS2(x, y, z)
         y = ph[13]; z = __tmin(hi, y); y = __tmax(hi, y); t = ph[8]; z = __tmax(z, t); y = __tmin(y, z);
         CONS2(u, y, z)
      } else {                                     /* b ^ c ^ d */
         y = ph[12]; y = __tmul(lo, y); z = ph[7]; y = __tmul(y, z);
         CONS2(x, y, z)
         y = ph[13]; y = __tmul(hi, y); z = ph[8]; y = __tmul(y, z);
         CONS2(u, y, z)
      }
      L32(s, x, u, y)
      t = ph[4]; s = t - s; t = pw[2]; s = s + t; s = s + (LTC_TRIVM_M32 - 1);   /* + e + W + K */
      s = s % LTC_TRIVM_M32;
      HENT(ph, 25, s, y, lo, hi)
   }
}

static int sha1_compress(hash_state *md, unsigned char *buf)
{
   long W[80 * 3], H[85 * 5], lo, hi, s, y, l, h, *t16, *p;
   ulong32 *st = md->sha1.state;
   int i;

   LTC_TRIVM_INIT();
   t16 = ltc_trivm_t16;
   for (i = 0; i < 16; i++) {
      hi = buf[4 * i] * 256 + buf[4 * i + 1];
      lo = buf[4 * i + 2] * 256 + buf[4 * i + 3];
      W[3 * i] = t16[lo];
      W[3 * i + 1] = t16[hi];
      W[3 * i + 2] = hi * 65536 + lo;
   }
   sha1_trivm_schedule(W);
   /* H[4] = a, H[3] = b, H[2] = ror30(c), H[1] = ror30(d), H[0] = ror30(e):
    * ror30 is rol2 */
   for (i = 0; i < 5; i++) {
      s = st[4 - i];
      if (i < 3) { y = s % 1073741824; s = s / 1073741824; s = s + y * 4; }
      p = H;
      HENT(p, 5 * i, s, y, l, h)
   }
   sha1_trivm_rounds(H, W);
   /* a = H[84], b = H[83], c = rol30(H[82]), d = rol30(H[81]), e = rol30(H[80]):
    * the binary rol30 is entry + 4; the plain binary is rol2 of it */
   for (i = 0; i < 5; i++) {
      s = H[5 * (84 - i) + 4];
      if (i < 2) { y = s % 1073741824; s = s / 1073741824; s = s + y * 4; }
      st[i] = (st[i] + s) % LTC_TRIVM_M32;
   }
#ifdef LTC_CLEAN_STACK
   zeromem(W, sizeof W); zeromem(H, sizeof H);
#endif
   return CRYPT_OK;
}
#undef RL
#undef CONS2
#undef L32
#undef HENT
#else
#ifdef LTC_CLEAN_STACK
static int _sha1_compress(hash_state *md, unsigned char *buf)
#else
static int  sha1_compress(hash_state *md, unsigned char *buf)
#endif
{
    ulong32 a,b,c,d,e,W[80],i;
#ifdef LTC_SMALL_CODE
    ulong32 t;
#endif

    /* copy the state into 512-bits into W[0..15] */
    for (i = 0; i < 16; i++) {
        LOAD32H(W[i], buf + (4*i));
    }

    /* copy state */
    a = md->sha1.state[0];
    b = md->sha1.state[1];
    c = md->sha1.state[2];
    d = md->sha1.state[3];
    e = md->sha1.state[4];

    /* expand it */
    for (i = 16; i < 80; i++) {
        W[i] = ROL(W[i-3] ^ W[i-8] ^ W[i-14] ^ W[i-16], 1);
    }

    /* compress */
    /* round one */
    #define FF0(a,b,c,d,e,i) e = (ROLc(a, 5) + F0(b,c,d) + e + W[i] + 0x5a827999UL); b = ROLc(b, 30);
    #define FF1(a,b,c,d,e,i) e = (ROLc(a, 5) + F1(b,c,d) + e + W[i] + 0x6ed9eba1UL); b = ROLc(b, 30);
    #define FF2(a,b,c,d,e,i) e = (ROLc(a, 5) + F2(b,c,d) + e + W[i] + 0x8f1bbcdcUL); b = ROLc(b, 30);
    #define FF3(a,b,c,d,e,i) e = (ROLc(a, 5) + F3(b,c,d) + e + W[i] + 0xca62c1d6UL); b = ROLc(b, 30);

#ifdef LTC_SMALL_CODE

    for (i = 0; i < 20; ) {
       FF0(a,b,c,d,e,i++); t = e; e = d; d = c; c = b; b = a; a = t;
    }

    for (; i < 40; ) {
       FF1(a,b,c,d,e,i++); t = e; e = d; d = c; c = b; b = a; a = t;
    }

    for (; i < 60; ) {
       FF2(a,b,c,d,e,i++); t = e; e = d; d = c; c = b; b = a; a = t;
    }

    for (; i < 80; ) {
       FF3(a,b,c,d,e,i++); t = e; e = d; d = c; c = b; b = a; a = t;
    }

#else

    for (i = 0; i < 20; ) {
       FF0(a,b,c,d,e,i++);
       FF0(e,a,b,c,d,i++);
       FF0(d,e,a,b,c,i++);
       FF0(c,d,e,a,b,i++);
       FF0(b,c,d,e,a,i++);
    }

    /* round two */
    for (; i < 40; )  {
       FF1(a,b,c,d,e,i++);
       FF1(e,a,b,c,d,i++);
       FF1(d,e,a,b,c,i++);
       FF1(c,d,e,a,b,i++);
       FF1(b,c,d,e,a,i++);
    }

    /* round three */
    for (; i < 60; )  {
       FF2(a,b,c,d,e,i++);
       FF2(e,a,b,c,d,i++);
       FF2(d,e,a,b,c,i++);
       FF2(c,d,e,a,b,i++);
       FF2(b,c,d,e,a,i++);
    }

    /* round four */
    for (; i < 80; )  {
       FF3(a,b,c,d,e,i++);
       FF3(e,a,b,c,d,i++);
       FF3(d,e,a,b,c,i++);
       FF3(c,d,e,a,b,i++);
       FF3(b,c,d,e,a,i++);
    }
#endif

    #undef FF0
    #undef FF1
    #undef FF2
    #undef FF3

    /* store */
    md->sha1.state[0] = md->sha1.state[0] + a;
    md->sha1.state[1] = md->sha1.state[1] + b;
    md->sha1.state[2] = md->sha1.state[2] + c;
    md->sha1.state[3] = md->sha1.state[3] + d;
    md->sha1.state[4] = md->sha1.state[4] + e;

    return CRYPT_OK;
}

#ifdef LTC_CLEAN_STACK
static int sha1_compress(hash_state *md, unsigned char *buf)
{
   int err;
   err = _sha1_compress(md, buf);
   burn_stack(sizeof(ulong32) * 87);
   return err;
}
#endif

#endif /* __trivm__ */

/**
   Initialize the hash state
   @param md   The hash state you wish to initialize
   @return CRYPT_OK if successful
*/
int sha1_init(hash_state * md)
{
   LTC_ARGCHK(md != NULL);
   md->sha1.state[0] = 0x67452301UL;
   md->sha1.state[1] = 0xefcdab89UL;
   md->sha1.state[2] = 0x98badcfeUL;
   md->sha1.state[3] = 0x10325476UL;
   md->sha1.state[4] = 0xc3d2e1f0UL;
   md->sha1.curlen = 0;
   md->sha1.length = 0;
   return CRYPT_OK;
}

/**
   Process a block of memory though the hash
   @param md     The hash state
   @param in     The data to hash
   @param inlen  The length of the data (octets)
   @return CRYPT_OK if successful
*/
HASH_PROCESS(sha1_process, sha1_compress, sha1, 64)

/**
   Terminate the hash to get the digest
   @param md  The hash state
   @param out [out] The destination of the hash (20 bytes)
   @return CRYPT_OK if successful
*/
int sha1_done(hash_state * md, unsigned char *out)
{
    int i;

    LTC_ARGCHK(md  != NULL);
    LTC_ARGCHK(out != NULL);

    if (md->sha1.curlen >= sizeof(md->sha1.buf)) {
       return CRYPT_INVALID_ARG;
    }

    /* increase the length of the message */
    md->sha1.length += md->sha1.curlen * 8;

    /* append the '1' bit */
    md->sha1.buf[md->sha1.curlen++] = (unsigned char)0x80;

    /* if the length is currently above 56 bytes we append zeros
     * then compress.  Then we can fall back to padding zeros and length
     * encoding like normal.
     */
    if (md->sha1.curlen > 56) {
        while (md->sha1.curlen < 64) {
            md->sha1.buf[md->sha1.curlen++] = (unsigned char)0;
        }
        sha1_compress(md, md->sha1.buf);
        md->sha1.curlen = 0;
    }

    /* pad upto 56 bytes of zeroes */
    while (md->sha1.curlen < 56) {
        md->sha1.buf[md->sha1.curlen++] = (unsigned char)0;
    }

    /* store length */
#ifdef __trivm__
    LTC_TRIVM_STORE_LEN(md->sha1.length, md->sha1.buf+56);
#else
    STORE64H(md->sha1.length, md->sha1.buf+56);
#endif
    sha1_compress(md, md->sha1.buf);

    /* copy output */
    for (i = 0; i < 5; i++) {
        STORE32H(md->sha1.state[i], out+(4*i));
    }
#ifdef LTC_CLEAN_STACK
    zeromem(md, sizeof(hash_state));
#endif
    return CRYPT_OK;
}

/**
  Self-test the hash
  @return CRYPT_OK if successful, CRYPT_NOP if self-tests have been disabled
*/
int  sha1_test(void)
{
 #ifndef LTC_TEST
    return CRYPT_NOP;
 #else
  static const struct {
      const char *msg;
      unsigned char hash[20];
  } tests[] = {
    { "abc",
      { 0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a,
        0xba, 0x3e, 0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c,
        0x9c, 0xd0, 0xd8, 0x9d }
    },
    { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
      { 0x84, 0x98, 0x3E, 0x44, 0x1C, 0x3B, 0xD2, 0x6E,
        0xBA, 0xAE, 0x4A, 0xA1, 0xF9, 0x51, 0x29, 0xE5,
        0xE5, 0x46, 0x70, 0xF1 }
    }
  };

  int i;
  unsigned char tmp[20];
  hash_state md;

  for (i = 0; i < (int)(sizeof(tests) / sizeof(tests[0]));  i++) {
      sha1_init(&md);
      sha1_process(&md, (unsigned char*)tests[i].msg, (unsigned long)strlen(tests[i].msg));
      sha1_done(&md, tmp);
      if (compare_testvector(tmp, sizeof(tmp), tests[i].hash, sizeof(tests[i].hash), "SHA1", i)) {
         return CRYPT_FAIL_TESTVECTOR;
      }
  }
  return CRYPT_OK;
  #endif
}

#endif



/* ref:         $Format:%D$ */
/* git commit:  $Format:%H$ */
/* commit time: $Format:%ai$ */
