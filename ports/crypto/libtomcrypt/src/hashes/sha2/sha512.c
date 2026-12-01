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
   @param sha512.c
   LTC_SHA512 by Tom St Denis
*/

#ifdef LTC_SHA512

const struct ltc_hash_descriptor sha512_desc =
{
    "sha512",
    5,
    64,
    128,

    /* OID */
   { 2, 16, 840, 1, 101, 3, 4, 2, 3,  },
   9,

    &sha512_init,
    &sha512_process,
    &sha512_done,
    &sha512_test,
    NULL
};

/* the K array */
#ifndef __trivm__   /* trinix: K2 below, as 32-bit halves */
static const ulong64 K[80] = {
CONST64(0x428a2f98d728ae22), CONST64(0x7137449123ef65cd),
CONST64(0xb5c0fbcfec4d3b2f), CONST64(0xe9b5dba58189dbbc),
CONST64(0x3956c25bf348b538), CONST64(0x59f111f1b605d019),
CONST64(0x923f82a4af194f9b), CONST64(0xab1c5ed5da6d8118),
CONST64(0xd807aa98a3030242), CONST64(0x12835b0145706fbe),
CONST64(0x243185be4ee4b28c), CONST64(0x550c7dc3d5ffb4e2),
CONST64(0x72be5d74f27b896f), CONST64(0x80deb1fe3b1696b1),
CONST64(0x9bdc06a725c71235), CONST64(0xc19bf174cf692694),
CONST64(0xe49b69c19ef14ad2), CONST64(0xefbe4786384f25e3),
CONST64(0x0fc19dc68b8cd5b5), CONST64(0x240ca1cc77ac9c65),
CONST64(0x2de92c6f592b0275), CONST64(0x4a7484aa6ea6e483),
CONST64(0x5cb0a9dcbd41fbd4), CONST64(0x76f988da831153b5),
CONST64(0x983e5152ee66dfab), CONST64(0xa831c66d2db43210),
CONST64(0xb00327c898fb213f), CONST64(0xbf597fc7beef0ee4),
CONST64(0xc6e00bf33da88fc2), CONST64(0xd5a79147930aa725),
CONST64(0x06ca6351e003826f), CONST64(0x142929670a0e6e70),
CONST64(0x27b70a8546d22ffc), CONST64(0x2e1b21385c26c926),
CONST64(0x4d2c6dfc5ac42aed), CONST64(0x53380d139d95b3df),
CONST64(0x650a73548baf63de), CONST64(0x766a0abb3c77b2a8),
CONST64(0x81c2c92e47edaee6), CONST64(0x92722c851482353b),
CONST64(0xa2bfe8a14cf10364), CONST64(0xa81a664bbc423001),
CONST64(0xc24b8b70d0f89791), CONST64(0xc76c51a30654be30),
CONST64(0xd192e819d6ef5218), CONST64(0xd69906245565a910),
CONST64(0xf40e35855771202a), CONST64(0x106aa07032bbd1b8),
CONST64(0x19a4c116b8d2d0c8), CONST64(0x1e376c085141ab53),
CONST64(0x2748774cdf8eeb99), CONST64(0x34b0bcb5e19b48a8),
CONST64(0x391c0cb3c5c95a63), CONST64(0x4ed8aa4ae3418acb),
CONST64(0x5b9cca4f7763e373), CONST64(0x682e6ff3d6b2b8a3),
CONST64(0x748f82ee5defb2fc), CONST64(0x78a5636f43172f60),
CONST64(0x84c87814a1f0ab72), CONST64(0x8cc702081a6439ec),
CONST64(0x90befffa23631e28), CONST64(0xa4506cebde82bde9),
CONST64(0xbef9a3f7b2c67915), CONST64(0xc67178f2e372532b),
CONST64(0xca273eceea26619c), CONST64(0xd186b8c721c0c207),
CONST64(0xeada7dd6cde0eb1e), CONST64(0xf57d4f7fee6ed178),
CONST64(0x06f067aa72176fba), CONST64(0x0a637dc5a2c898a6),
CONST64(0x113f9804bef90dae), CONST64(0x1b710b35131c471b),
CONST64(0x28db77f523047d84), CONST64(0x32caab7b40c72493),
CONST64(0x3c9ebe0a15c9bebc), CONST64(0x431d67c49c100d4c),
CONST64(0x4cc5d4becb3e42b6), CONST64(0x597f299cfc657e2a),
CONST64(0x5fcb6fab3ad6faec), CONST64(0x6c44198c4a475817)
};
#endif

#ifdef __trivm__
/* trinix: as sha256.c, on trits (tomcrypt_trivm.h). A 64-bit word is
 * four words of 16 trits (q0 = bits 0..15 .. q3 = bits 48..63) for the
 * bitwise work, and two binary 32-bit halves for the additions. A
 * rotation by 16 k + m renames the words by k and shifts by m. The
 * 64-bit literals are split as K2 (hi, lo): trc reads no 64-bit literal
 * of 2^63 and above. The code of a round is generated (the rotations
 * pick their words by number); TRINIX.md says how. */
static const long K2[160] = {
   1116352408L, 3609767458L, 1899447441L, 602891725L,
   3049323471L, 3964484399L, 3921009573L, 2173295548L,
   961987163L, 4081628472L, 1508970993L, 3053834265L,
   2453635748L, 2937671579L, 2870763221L, 3664609560L,
   3624381080L, 2734883394L, 310598401L, 1164996542L,
   607225278L, 1323610764L, 1426881987L, 3590304994L,
   1925078388L, 4068182383L, 2162078206L, 991336113L,
   2614888103L, 633803317L, 3248222580L, 3479774868L,
   3835390401L, 2666613458L, 4022224774L, 944711139L,
   264347078L, 2341262773L, 604807628L, 2007800933L,
   770255983L, 1495990901L, 1249150122L, 1856431235L,
   1555081692L, 3175218132L, 1996064986L, 2198950837L,
   2554220882L, 3999719339L, 2821834349L, 766784016L,
   2952996808L, 2566594879L, 3210313671L, 3203337956L,
   3336571891L, 1034457026L, 3584528711L, 2466948901L,
   113926993L, 3758326383L, 338241895L, 168717936L,
   666307205L, 1188179964L, 773529912L, 1546045734L,
   1294757372L, 1522805485L, 1396182291L, 2643833823L,
   1695183700L, 2343527390L, 1986661051L, 1014477480L,
   2177026350L, 1206759142L, 2456956037L, 344077627L,
   2730485921L, 1290863460L, 2820302411L, 3158454273L,
   3259730800L, 3505952657L, 3345764771L, 106217008L,
   3516065817L, 3606008344L, 3600352804L, 1432725776L,
   4094571909L, 1467031594L, 275423344L, 851169720L,
   430227734L, 3100823752L, 506948616L, 1363258195L,
   659060556L, 3750685593L, 883997877L, 3785050280L,
   958139571L, 3318307427L, 1322822218L, 3812723403L,
   1537002063L, 2003034995L, 1747873779L, 3602036899L,
   1955562222L, 1575990012L, 2024104815L, 1125592928L,
   2227730452L, 2716904306L, 2361852424L, 442776044L,
   2428436474L, 593698344L, 2756734187L, 3733110249L,
   3204031479L, 2999351573L, 3329325298L, 3815920427L,
   3391569614L, 3928383900L, 3515267271L, 566280711L,
   3940187606L, 3454069534L, 4118630271L, 4000239992L,
   116418474L, 1914138554L, 174292421L, 2731055270L,
   289380356L, 3203993006L, 460393269L, 320620315L,
   685471733L, 587496836L, 852142971L, 1086792851L,
   1017036298L, 365543100L, 1126000580L, 2618297676L,
   1288033470L, 3409855158L, 1501505948L, 4234509866L,
   1607167915L, 987167468L, 1816402316L, 1246189591L
};

#define RL  LTC_TRIVM_RL
#define CONS2(x, y, z) z = __tmul(x, y); z = __tmax(z, 0); x = __tmul(x, z);
#define L32(s, lo, hi, y) \
   s = l8[__text(hi, 8, 8)]; y = l8[__text(hi, 0, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(lo, 8, 8)]; s = s * 256; s = s + y; \
   y = l8[__text(lo, 0, 8)]; s = s * 256; s = s + y;
/* p[o..o+3] = the trits of the 64-bit (hi, lo), p[o+4] = lo, p[o+5] = hi */
#define TRI64(p, o, lo, hi, y) \
   p[o + 4] = lo; p[o + 5] = hi; \
   y = lo % 65536; y = t16[y]; p[o] = y; y = lo / 65536; y = t16[y]; p[o + 1] = y; \
   y = hi % 65536; y = t16[y]; p[o + 2] = y; y = hi / 65536; y = t16[y]; p[o + 3] = y;

/* W[16..79] for the words at p (8 longs each: q0..q3, lo, hi, then
 * W + K as lo, hi) */
static void sha512_trivm_schedule(long *p)
{
   long q0, q1, q2, q3, x0, x1, x2, x3, u0, u1, u2, u3, y, lo, hi, *t16 = ltc_trivm_t16, *end = p + 8 * 80;
   signed char *l8 = ltc_trivm_l8;
   const long *k = K2;
   for (p += 8 * 16; p < end; p += 8) {
      q0 = p[-16]; q1 = p[-15]; q2 = p[-14]; q3 = p[-13];      /* W[i-2] */
      x0 = RL(q1, q2, 3); y = RL(q3, q0, 13); x0 = __tmul(x0, y); y = RL(q0, q1, 6); x0 = __tmul(x0, y);
      x1 = RL(q2, q3, 3); y = RL(q0, q1, 13); x1 = __tmul(x1, y); y = RL(q1, q2, 6); x1 = __tmul(x1, y);
      x2 = RL(q3, q0, 3); y = RL(q1, q2, 13); x2 = __tmul(x2, y); y = RL(q2, q3, 6); x2 = __tmul(x2, y);
      x3 = RL(q0, q1, 3); y = RL(q2, q3, 13); x3 = __tmul(x3, y); y = RL(q3, LTC_TRIVM_ONES, 6); x3 = __tmul(x3, y);
      q0 = p[-120]; q1 = p[-119]; q2 = p[-118]; q3 = p[-117];  /* W[i-15] */
      u0 = RL(q0, q1, 1); y = RL(q0, q1, 8); u0 = __tmul(u0, y); y = RL(q0, q1, 7); u0 = __tmul(u0, y);
      u1 = RL(q1, q2, 1); y = RL(q1, q2, 8); u1 = __tmul(u1, y); y = RL(q1, q2, 7); u1 = __tmul(u1, y);
      u2 = RL(q2, q3, 1); y = RL(q2, q3, 8); u2 = __tmul(u2, y); y = RL(q2, q3, 7); u2 = __tmul(u2, y);
      u3 = RL(q3, q0, 1); y = RL(q3, q0, 8); u3 = __tmul(u3, y); y = RL(q3, LTC_TRIVM_ONES, 7); u3 = __tmul(u3, y);
      CONS2(x0, u0, y) CONS2(x1, u1, y) CONS2(x2, u2, y) CONS2(x3, u3, y)
      L32(lo, x0, x1, y) L32(hi, x2, x3, y)
      lo = LTC_TRIVM_M32 - 1 - lo; hi = LTC_TRIVM_M32 - 1 - hi;   /* sigma1 + sigma0, 32-bit halves */
      y = p[-52]; lo = lo + y; y = p[-124]; lo = lo + y;   /* + W[i-7] + W[i-16] */
      y = p[-51]; hi = hi + y; y = p[-123]; hi = hi + y;
      y = lo / LTC_TRIVM_M32; lo = lo - y * LTC_TRIVM_M32; hi = hi + y; hi = hi % LTC_TRIVM_M32;
      TRI64(p, 0, lo, hi, y)
   }
   for (p = end - 8 * 80; p < end; p += 8, k += 2) {
      lo = p[4] + k[1];
      hi = p[5] + k[0];
      y = lo / LTC_TRIVM_M32;
      p[6] = lo - y * LTC_TRIVM_M32;
      p[7] = hi + y;           /* below 2^33: the round reduces */
   }
}

/* round i reads a = A[i+3], b = A[i+2], c = A[i+1], d = A[i] (6 longs
 * each: q0..q3, lo, hi) and makes A[i+4]; E the same */
static void sha512_trivm_rounds(long *pa, long *pe, long *pw)
{
   long q0, q1, q2, q3, x0, x1, x2, x3, u, y, lo, hi, tl, th, *t16 = ltc_trivm_t16, *end = pa + 6 * 80;
   signed char *l8 = ltc_trivm_l8;
   for (; pa < end; pa += 6, pe += 6, pw += 8) {
      q0 = pe[18]; q1 = pe[19]; q2 = pe[20]; q3 = pe[21];      /* e: Sigma1 = ror 14, 18, 41 */
      x0 = RL(q0, q1, 14); y = RL(q1, q2, 2); x0 = __tmul(x0, y); y = RL(q2, q3, 9); x0 = __tmul(x0, y);
      x1 = RL(q1, q2, 14); y = RL(q2, q3, 2); x1 = __tmul(x1, y); y = RL(q3, q0, 9); x1 = __tmul(x1, y);
      x2 = RL(q2, q3, 14); y = RL(q3, q0, 2); x2 = __tmul(x2, y); y = RL(q0, q1, 9); x2 = __tmul(x2, y);
      x3 = RL(q3, q0, 14); y = RL(q0, q1, 2); x3 = __tmul(x3, y); y = RL(q1, q2, 9); x3 = __tmul(x3, y);
      /* Ch(e,f,g) = g ^ (e & (f ^ g)) */
      u = pe[6]; y = pe[12]; y = __tmul(y, u); y = __tmax(q0, y); u = __tmul(u, y); CONS2(x0, u, y)
      u = pe[7]; y = pe[13]; y = __tmul(y, u); y = __tmax(q1, y); u = __tmul(u, y); CONS2(x1, u, y)
      u = pe[8]; y = pe[14]; y = __tmul(y, u); y = __tmax(q2, y); u = __tmul(u, y); CONS2(x2, u, y)
      u = pe[9]; y = pe[15]; y = __tmul(y, u); y = __tmax(q3, y); u = __tmul(u, y); CONS2(x3, u, y)
      L32(lo, x0, x1, y) L32(hi, x2, x3, y)
      lo = LTC_TRIVM_M32 - 1 - lo; hi = LTC_TRIVM_M32 - 1 - hi;   /* Sigma1 + Ch */
      y = pe[4]; lo = lo + y; y = pw[6]; lo = lo + y;   /* + h + W + K: T1 */
      y = pe[5]; hi = hi + y; y = pw[7]; hi = hi + y;
      tl = lo; th = hi;
      y = pa[4]; lo = lo + y; y = pa[5]; hi = hi + y;    /* e = d + T1 */
      y = lo / LTC_TRIVM_M32; lo = lo - y * LTC_TRIVM_M32; hi = hi + y; hi = hi % LTC_TRIVM_M32;
      TRI64(pe, 24, lo, hi, y)
      q0 = pa[18]; q1 = pa[19]; q2 = pa[20]; q3 = pa[21];      /* a: Sigma0 = ror 28, 34, 39 */
      x0 = RL(q1, q2, 12); y = RL(q2, q3, 2); x0 = __tmul(x0, y); y = RL(q2, q3, 7); x0 = __tmul(x0, y);
      x1 = RL(q2, q3, 12); y = RL(q3, q0, 2); x1 = __tmul(x1, y); y = RL(q3, q0, 7); x1 = __tmul(x1, y);
      x2 = RL(q3, q0, 12); y = RL(q0, q1, 2); x2 = __tmul(x2, y); y = RL(q0, q1, 7); x2 = __tmul(x2, y);
      x3 = RL(q0, q1, 12); y = RL(q1, q2, 2); x3 = __tmul(x3, y); y = RL(q1, q2, 7); x3 = __tmul(x3, y);
      /* Maj(a,b,c) = (a & b) | (c & (a | b)) */
      u = pa[12]; y = __tmin(q0, u); u = __tmax(q0, u); lo = pa[6]; y = __tmax(y, lo); u = __tmin(u, y); CONS2(x0, u, y)
      u = pa[13]; y = __tmin(q1, u); u = __tmax(q1, u); lo = pa[7]; y = __tmax(y, lo); u = __tmin(u, y); CONS2(x1, u, y)
      u = pa[14]; y = __tmin(q2, u); u = __tmax(q2, u); lo = pa[8]; y = __tmax(y, lo); u = __tmin(u, y); CONS2(x2, u, y)
      u = pa[15]; y = __tmin(q3, u); u = __tmax(q3, u); lo = pa[9]; y = __tmax(y, lo); u = __tmin(u, y); CONS2(x3, u, y)
      L32(lo, x0, x1, y) L32(hi, x2, x3, y)
      lo = LTC_TRIVM_M32 - 1 - lo; hi = LTC_TRIVM_M32 - 1 - hi;   /* Sigma0 + Maj */
      lo = lo + tl; hi = hi + th;                          /* a = T1 + Sigma0 + Maj */
      y = lo / LTC_TRIVM_M32; lo = lo - y * LTC_TRIVM_M32; hi = hi + y; hi = hi % LTC_TRIVM_M32;
      TRI64(pa, 24, lo, hi, y)
   }
}

static int sha512_compress(hash_state * md, unsigned char *buf)
{
   long W[80 * 8], A[84 * 6], E[84 * 6], lo, hi, y, *t16, *p, *st = md->sha512.st;
   int i, j;

   LTC_TRIVM_INIT();
   t16 = ltc_trivm_t16;
   for (i = 0; i < 16; i++) {        /* big-endian 64-bit words */
      hi = 0; lo = 0;
      for (j = 0; j < 4; j++) hi = hi * 256 + buf[8 * i + j];
      for (j = 4; j < 8; j++) lo = lo * 256 + buf[8 * i + j];
      p = W + 8 * i;
      TRI64(p, 0, lo, hi, y)
   }
   sha512_trivm_schedule(W);
   /* A[3] = a .. A[0] = d, E[3] = e .. E[0] = h */
   for (i = 0; i < 4; i++) {
      hi = st[2 * (3 - i)]; lo = st[2 * (3 - i) + 1];
      p = A + 6 * i;
      TRI64(p, 0, lo, hi, y)
      hi = st[2 * (7 - i)]; lo = st[2 * (7 - i) + 1];
      p = E + 6 * i;
      TRI64(p, 0, lo, hi, y)
   }
   sha512_trivm_rounds(A, E, W);
   for (i = 0; i < 4; i++) {
      lo = st[2 * (3 - i) + 1] + A[6 * (80 + i) + 4];
      hi = st[2 * (3 - i)] + A[6 * (80 + i) + 5] + lo / LTC_TRIVM_M32;
      st[2 * (3 - i)] = hi % LTC_TRIVM_M32;
      st[2 * (3 - i) + 1] = lo % LTC_TRIVM_M32;
      lo = st[2 * (7 - i) + 1] + E[6 * (80 + i) + 4];
      hi = st[2 * (7 - i)] + E[6 * (80 + i) + 5] + lo / LTC_TRIVM_M32;
      st[2 * (7 - i)] = hi % LTC_TRIVM_M32;
      st[2 * (7 - i) + 1] = lo % LTC_TRIVM_M32;
   }
#ifdef LTC_CLEAN_STACK
   zeromem(W, sizeof W); zeromem(A, sizeof A); zeromem(E, sizeof E);
#endif
   return CRYPT_OK;
}
#undef RL
#undef CONS2
#undef L32
#undef TRI64
#else
/* Various logical functions */
#define Ch(x,y,z)       (z ^ (x & (y ^ z)))
#define Maj(x,y,z)      (((x | y) & z) | (x & y))
#define S(x, n)         ROR64c(x, n)
#define R(x, n)         (((x)&CONST64(0xFFFFFFFFFFFFFFFF))>>((ulong64)n))
#define Sigma0(x)       (S(x, 28) ^ S(x, 34) ^ S(x, 39))
#define Sigma1(x)       (S(x, 14) ^ S(x, 18) ^ S(x, 41))
#define Gamma0(x)       (S(x, 1) ^ S(x, 8) ^ R(x, 7))
#define Gamma1(x)       (S(x, 19) ^ S(x, 61) ^ R(x, 6))

/* compress 1024-bits */
#ifdef LTC_CLEAN_STACK
static int _sha512_compress(hash_state * md, unsigned char *buf)
#else
static int  sha512_compress(hash_state * md, unsigned char *buf)
#endif
{
    ulong64 S[8], W[80], t0, t1;
    int i;

    /* copy state into S */
    for (i = 0; i < 8; i++) {
        S[i] = md->sha512.state[i];
    }

    /* copy the state into 1024-bits into W[0..15] */
    for (i = 0; i < 16; i++) {
        LOAD64H(W[i], buf + (8*i));
    }

    /* fill W[16..79] */
    for (i = 16; i < 80; i++) {
        W[i] = Gamma1(W[i - 2]) + W[i - 7] + Gamma0(W[i - 15]) + W[i - 16];
    }

    /* Compress */
#ifdef LTC_SMALL_CODE
    for (i = 0; i < 80; i++) {
        t0 = S[7] + Sigma1(S[4]) + Ch(S[4], S[5], S[6]) + K[i] + W[i];
        t1 = Sigma0(S[0]) + Maj(S[0], S[1], S[2]);
        S[7] = S[6];
        S[6] = S[5];
        S[5] = S[4];
        S[4] = S[3] + t0;
        S[3] = S[2];
        S[2] = S[1];
        S[1] = S[0];
        S[0] = t0 + t1;
    }
#else
#define RND(a,b,c,d,e,f,g,h,i)                    \
     t0 = h + Sigma1(e) + Ch(e, f, g) + K[i] + W[i];   \
     t1 = Sigma0(a) + Maj(a, b, c);                  \
     d += t0;                                        \
     h  = t0 + t1;

    for (i = 0; i < 80; i += 8) {
        RND(S[0],S[1],S[2],S[3],S[4],S[5],S[6],S[7],i+0);
        RND(S[7],S[0],S[1],S[2],S[3],S[4],S[5],S[6],i+1);
        RND(S[6],S[7],S[0],S[1],S[2],S[3],S[4],S[5],i+2);
        RND(S[5],S[6],S[7],S[0],S[1],S[2],S[3],S[4],i+3);
        RND(S[4],S[5],S[6],S[7],S[0],S[1],S[2],S[3],i+4);
        RND(S[3],S[4],S[5],S[6],S[7],S[0],S[1],S[2],i+5);
        RND(S[2],S[3],S[4],S[5],S[6],S[7],S[0],S[1],i+6);
        RND(S[1],S[2],S[3],S[4],S[5],S[6],S[7],S[0],i+7);
    }
#endif


    /* feedback */
    for (i = 0; i < 8; i++) {
        md->sha512.state[i] = md->sha512.state[i] + S[i];
    }

    return CRYPT_OK;
}

/* compress 1024-bits */
#ifdef LTC_CLEAN_STACK
static int sha512_compress(hash_state * md, unsigned char *buf)
{
    int err;
    err = _sha512_compress(md, buf);
    burn_stack(sizeof(ulong64) * 90 + sizeof(int));
    return err;
}
#endif

#endif /* __trivm__ */

/**
   Initialize the hash state
   @param md   The hash state you wish to initialize
   @return CRYPT_OK if successful
*/
int sha512_init(hash_state * md)
{
    LTC_ARGCHK(md != NULL);
    md->sha512.curlen = 0;
    md->sha512.length = 0;
#ifdef __trivm__
    md->sha512.st[0] = 1779033703L; md->sha512.st[1] = 4089235720L;
    md->sha512.st[2] = 3144134277L; md->sha512.st[3] = 2227873595L;
    md->sha512.st[4] = 1013904242L; md->sha512.st[5] = 4271175723L;
    md->sha512.st[6] = 2773480762L; md->sha512.st[7] = 1595750129L;
    md->sha512.st[8] = 1359893119L; md->sha512.st[9] = 2917565137L;
    md->sha512.st[10] = 2600822924L; md->sha512.st[11] = 725511199L;
    md->sha512.st[12] = 528734635L; md->sha512.st[13] = 4215389547L;
    md->sha512.st[14] = 1541459225L; md->sha512.st[15] = 327033209L;
#else
    md->sha512.state[0] = CONST64(0x6a09e667f3bcc908);
    md->sha512.state[1] = CONST64(0xbb67ae8584caa73b);
    md->sha512.state[2] = CONST64(0x3c6ef372fe94f82b);
    md->sha512.state[3] = CONST64(0xa54ff53a5f1d36f1);
    md->sha512.state[4] = CONST64(0x510e527fade682d1);
    md->sha512.state[5] = CONST64(0x9b05688c2b3e6c1f);
    md->sha512.state[6] = CONST64(0x1f83d9abfb41bd6b);
    md->sha512.state[7] = CONST64(0x5be0cd19137e2179);
#endif
    return CRYPT_OK;
}

/**
   Process a block of memory though the hash
   @param md     The hash state
   @param in     The data to hash
   @param inlen  The length of the data (octets)
   @return CRYPT_OK if successful
*/
HASH_PROCESS(sha512_process, sha512_compress, sha512, 128)

/**
   Terminate the hash to get the digest
   @param md  The hash state
   @param out [out] The destination of the hash (64 bytes)
   @return CRYPT_OK if successful
*/
int sha512_done(hash_state * md, unsigned char *out)
{
    int i;

    LTC_ARGCHK(md  != NULL);
    LTC_ARGCHK(out != NULL);

    if (md->sha512.curlen >= sizeof(md->sha512.buf)) {
       return CRYPT_INVALID_ARG;
    }

    /* increase the length of the message */
#ifdef __trivm__
    md->sha512.length += md->sha512.curlen * 8;
#else
    md->sha512.length += md->sha512.curlen * CONST64(8);
#endif

    /* append the '1' bit */
    md->sha512.buf[md->sha512.curlen++] = (unsigned char)0x80;

    /* if the length is currently above 112 bytes we append zeros
     * then compress.  Then we can fall back to padding zeros and length
     * encoding like normal.
     */
    if (md->sha512.curlen > 112) {
        while (md->sha512.curlen < 128) {
            md->sha512.buf[md->sha512.curlen++] = (unsigned char)0;
        }
        sha512_compress(md, md->sha512.buf);
        md->sha512.curlen = 0;
    }

    /* pad upto 120 bytes of zeroes
     * note: that from 112 to 120 is the 64 MSB of the length.  We assume that you won't hash
     * > 2^64 bits of data... :-)
     */
    while (md->sha512.curlen < 120) {
        md->sha512.buf[md->sha512.curlen++] = (unsigned char)0;
    }

    /* store length */
#ifdef __trivm__
    LTC_TRIVM_STORE_LEN(md->sha512.length, md->sha512.buf+120);
#else
    STORE64H(md->sha512.length, md->sha512.buf+120);
#endif
    sha512_compress(md, md->sha512.buf);

    /* copy output */
#ifdef __trivm__
    for (i = 0; i < 16; i++) {
        long v = md->sha512.st[i];
        out[4 * i] = (unsigned char)(v / 16777216);
        out[4 * i + 1] = (unsigned char)(v / 65536 % 256);
        out[4 * i + 2] = (unsigned char)(v / 256 % 256);
        out[4 * i + 3] = (unsigned char)(v % 256);
    }
#else
    for (i = 0; i < 8; i++) {
        STORE64H(md->sha512.state[i], out+(8*i));
    }
#endif
#ifdef LTC_CLEAN_STACK
    zeromem(md, sizeof(hash_state));
#endif
    return CRYPT_OK;
}

/**
  Self-test the hash
  @return CRYPT_OK if successful, CRYPT_NOP if self-tests have been disabled
*/
int  sha512_test(void)
{
 #ifndef LTC_TEST
    return CRYPT_NOP;
 #else
  static const struct {
      const char *msg;
      unsigned char hash[64];
  } tests[] = {
    { "abc",
     { 0xdd, 0xaf, 0x35, 0xa1, 0x93, 0x61, 0x7a, 0xba,
       0xcc, 0x41, 0x73, 0x49, 0xae, 0x20, 0x41, 0x31,
       0x12, 0xe6, 0xfa, 0x4e, 0x89, 0xa9, 0x7e, 0xa2,
       0x0a, 0x9e, 0xee, 0xe6, 0x4b, 0x55, 0xd3, 0x9a,
       0x21, 0x92, 0x99, 0x2a, 0x27, 0x4f, 0xc1, 0xa8,
       0x36, 0xba, 0x3c, 0x23, 0xa3, 0xfe, 0xeb, 0xbd,
       0x45, 0x4d, 0x44, 0x23, 0x64, 0x3c, 0xe8, 0x0e,
       0x2a, 0x9a, 0xc9, 0x4f, 0xa5, 0x4c, 0xa4, 0x9f }
    },
    { "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
     { 0x8e, 0x95, 0x9b, 0x75, 0xda, 0xe3, 0x13, 0xda,
       0x8c, 0xf4, 0xf7, 0x28, 0x14, 0xfc, 0x14, 0x3f,
       0x8f, 0x77, 0x79, 0xc6, 0xeb, 0x9f, 0x7f, 0xa1,
       0x72, 0x99, 0xae, 0xad, 0xb6, 0x88, 0x90, 0x18,
       0x50, 0x1d, 0x28, 0x9e, 0x49, 0x00, 0xf7, 0xe4,
       0x33, 0x1b, 0x99, 0xde, 0xc4, 0xb5, 0x43, 0x3a,
       0xc7, 0xd3, 0x29, 0xee, 0xb6, 0xdd, 0x26, 0x54,
       0x5e, 0x96, 0xe5, 0x5b, 0x87, 0x4b, 0xe9, 0x09 }
    },
  };

  int i;
  unsigned char tmp[64];
  hash_state md;

  for (i = 0; i < (int)(sizeof(tests) / sizeof(tests[0])); i++) {
      sha512_init(&md);
      sha512_process(&md, (unsigned char *)tests[i].msg, (unsigned long)strlen(tests[i].msg));
      sha512_done(&md, tmp);
      if (compare_testvector(tmp, sizeof(tmp), tests[i].hash, sizeof(tests[i].hash), "SHA512", i)) {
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
