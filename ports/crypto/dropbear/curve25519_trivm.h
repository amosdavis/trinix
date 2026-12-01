/* curve25519_trivm.h - trinix: the field arithmetic of curve25519.c
 * (TweetNaCl) in native words.
 *
 * An element of GF(2^255 - 19) is 16 limbs of 16 bits, as upstream,
 * but each limb is a signed machine word (27 trits, |x| < 3.8e12, a
 * bit under 2^41.8) instead of a long long, which trc computes in
 * software. Limbs are signed and only roughly reduced: after a product
 * every limb is below 2^16 + 2^12 in magnitude (truncating carries),
 * a sum or difference of two such elements below 2^17.1, a sum of
 * three (ed25519's add, E in dbl) below 2^17.6 and F = G - C in dbl
 * below 2^18.1. M() multiplies by product scanning: the high columns
 * 16..30 first, carried as they are made, so 38 times each of them is
 * small when it is folded into the low columns (2^256 = 38 mod p). The
 * largest product, E F in dbl, is below 2^35.7, so a column of 16 is
 * below 2^39.7, inside the 41.8 bits of a word. See TRINIX.md.
 */

/* o = a mod p, limbs below 2^16 + 2^12: c is the carry into the next
 * column, h[] the high half, r[] the result (o may be a or b) */
#define HI(k) q = w / 65536; h[k - 16] = w - q * 65536; c = q;
#define LO(k) w += 38 * h[k]; q = w / 65536; r[k] = w - q * 65536; c = q;

static void fold(gf o, long *r, long c)
{
  long q;
  r[0] += 38 * c;               /* the carry out of limb 15 */
  q = r[0] / 65536;
  r[0] -= q * 65536;
  r[1] += q;
  o[0] = r[0]; o[1] = r[1]; o[2] = r[2]; o[3] = r[3];
  o[4] = r[4]; o[5] = r[5]; o[6] = r[6]; o[7] = r[7];
  o[8] = r[8]; o[9] = r[9]; o[10] = r[10]; o[11] = r[11];
  o[12] = r[12]; o[13] = r[13]; o[14] = r[14]; o[15] = r[15];
}

#define MA(i, j) x = a[i]; y = b[j]; w += x * y;

sv M(gf o, const gf a, const gf b)
{
  long w, c, q, x, y, top, h[16], r[16];
  c = 0;
  w = c; MA(1,15) MA(2,14) MA(3,13) MA(4,12) MA(5,11) MA(6,10) MA(7,9) MA(8,8)
         MA(9,7) MA(10,6) MA(11,5) MA(12,4) MA(13,3) MA(14,2) MA(15,1) HI(16)
  w = c; MA(2,15) MA(3,14) MA(4,13) MA(5,12) MA(6,11) MA(7,10) MA(8,9) MA(9,8)
         MA(10,7) MA(11,6) MA(12,5) MA(13,4) MA(14,3) MA(15,2) HI(17)
  w = c; MA(3,15) MA(4,14) MA(5,13) MA(6,12) MA(7,11) MA(8,10) MA(9,9) MA(10,8)
         MA(11,7) MA(12,6) MA(13,5) MA(14,4) MA(15,3) HI(18)
  w = c; MA(4,15) MA(5,14) MA(6,13) MA(7,12) MA(8,11) MA(9,10) MA(10,9) MA(11,8)
         MA(12,7) MA(13,6) MA(14,5) MA(15,4) HI(19)
  w = c; MA(5,15) MA(6,14) MA(7,13) MA(8,12) MA(9,11) MA(10,10) MA(11,9) MA(12,8)
         MA(13,7) MA(14,6) MA(15,5) HI(20)
  w = c; MA(6,15) MA(7,14) MA(8,13) MA(9,12) MA(10,11) MA(11,10) MA(12,9) MA(13,8)
         MA(14,7) MA(15,6) HI(21)
  w = c; MA(7,15) MA(8,14) MA(9,13) MA(10,12) MA(11,11) MA(12,10) MA(13,9) MA(14,8)
         MA(15,7) HI(22)
  w = c; MA(8,15) MA(9,14) MA(10,13) MA(11,12) MA(12,11) MA(13,10) MA(14,9) MA(15,8) HI(23)
  w = c; MA(9,15) MA(10,14) MA(11,13) MA(12,12) MA(13,11) MA(14,10) MA(15,9) HI(24)
  w = c; MA(10,15) MA(11,14) MA(12,13) MA(13,12) MA(14,11) MA(15,10) HI(25)
  w = c; MA(11,15) MA(12,14) MA(13,13) MA(14,12) MA(15,11) HI(26)
  w = c; MA(12,15) MA(13,14) MA(14,13) MA(15,12) HI(27)
  w = c; MA(13,15) MA(14,14) MA(15,13) HI(28)
  w = c; MA(14,15) MA(15,14) HI(29)
  w = c; MA(15,15) HI(30)
  h[15] = c;                    /* column 31: the last carry */
  c = 0;
  w = c; MA(0,0) LO(0)
  w = c; MA(0,1) MA(1,0) LO(1)
  w = c; MA(0,2) MA(1,1) MA(2,0) LO(2)
  w = c; MA(0,3) MA(1,2) MA(2,1) MA(3,0) LO(3)
  w = c; MA(0,4) MA(1,3) MA(2,2) MA(3,1) MA(4,0) LO(4)
  w = c; MA(0,5) MA(1,4) MA(2,3) MA(3,2) MA(4,1) MA(5,0) LO(5)
  w = c; MA(0,6) MA(1,5) MA(2,4) MA(3,3) MA(4,2) MA(5,1) MA(6,0) LO(6)
  w = c; MA(0,7) MA(1,6) MA(2,5) MA(3,4) MA(4,3) MA(5,2) MA(6,1) MA(7,0) LO(7)
  w = c; MA(0,8) MA(1,7) MA(2,6) MA(3,5) MA(4,4) MA(5,3) MA(6,2) MA(7,1) MA(8,0) LO(8)
  w = c; MA(0,9) MA(1,8) MA(2,7) MA(3,6) MA(4,5) MA(5,4) MA(6,3) MA(7,2) MA(8,1)
         MA(9,0) LO(9)
  w = c; MA(0,10) MA(1,9) MA(2,8) MA(3,7) MA(4,6) MA(5,5) MA(6,4) MA(7,3) MA(8,2)
         MA(9,1) MA(10,0) LO(10)
  w = c; MA(0,11) MA(1,10) MA(2,9) MA(3,8) MA(4,7) MA(5,6) MA(6,5) MA(7,4) MA(8,3)
         MA(9,2) MA(10,1) MA(11,0) LO(11)
  w = c; MA(0,12) MA(1,11) MA(2,10) MA(3,9) MA(4,8) MA(5,7) MA(6,6) MA(7,5) MA(8,4)
         MA(9,3) MA(10,2) MA(11,1) MA(12,0) LO(12)
  w = c; MA(0,13) MA(1,12) MA(2,11) MA(3,10) MA(4,9) MA(5,8) MA(6,7) MA(7,6) MA(8,5)
         MA(9,4) MA(10,3) MA(11,2) MA(12,1) MA(13,0) LO(13)
  w = c; MA(0,14) MA(1,13) MA(2,12) MA(3,11) MA(4,10) MA(5,9) MA(6,8) MA(7,7) MA(8,6)
         MA(9,5) MA(10,4) MA(11,3) MA(12,2) MA(13,1) MA(14,0) LO(14)
  w = c; MA(0,15) MA(1,14) MA(2,13) MA(3,12) MA(4,11) MA(5,10) MA(6,9) MA(7,8) MA(8,7)
         MA(9,6) MA(10,5) MA(11,4) MA(12,3) MA(13,2) MA(14,1) MA(15,0) LO(15)
  top = c;
  fold(o, r, top);
}

/* squaring: each product a_i a_j (i < j) once, with a_i doubled */
#define SA(i, j) x = d[i]; y = a[j]; w += x * y;
#define SD(i) x = a[i]; w += x * x;

sv S(gf o, const gf a)
{
  long w, c, q, x, y, top, h[16], r[16], d[16];
  d[0] = a[0] + a[0]; d[1] = a[1] + a[1]; d[2] = a[2] + a[2]; d[3] = a[3] + a[3];
  d[4] = a[4] + a[4]; d[5] = a[5] + a[5]; d[6] = a[6] + a[6]; d[7] = a[7] + a[7];
  d[8] = a[8] + a[8]; d[9] = a[9] + a[9]; d[10] = a[10] + a[10]; d[11] = a[11] + a[11];
  d[12] = a[12] + a[12]; d[13] = a[13] + a[13]; d[14] = a[14] + a[14];
  c = 0;
  w = c; SA(1,15) SA(2,14) SA(3,13) SA(4,12) SA(5,11) SA(6,10) SA(7,9) SD(8) HI(16)
  w = c; SA(2,15) SA(3,14) SA(4,13) SA(5,12) SA(6,11) SA(7,10) SA(8,9) HI(17)
  w = c; SA(3,15) SA(4,14) SA(5,13) SA(6,12) SA(7,11) SA(8,10) SD(9) HI(18)
  w = c; SA(4,15) SA(5,14) SA(6,13) SA(7,12) SA(8,11) SA(9,10) HI(19)
  w = c; SA(5,15) SA(6,14) SA(7,13) SA(8,12) SA(9,11) SD(10) HI(20)
  w = c; SA(6,15) SA(7,14) SA(8,13) SA(9,12) SA(10,11) HI(21)
  w = c; SA(7,15) SA(8,14) SA(9,13) SA(10,12) SD(11) HI(22)
  w = c; SA(8,15) SA(9,14) SA(10,13) SA(11,12) HI(23)
  w = c; SA(9,15) SA(10,14) SA(11,13) SD(12) HI(24)
  w = c; SA(10,15) SA(11,14) SA(12,13) HI(25)
  w = c; SA(11,15) SA(12,14) SD(13) HI(26)
  w = c; SA(12,15) SA(13,14) HI(27)
  w = c; SA(13,15) SD(14) HI(28)
  w = c; SA(14,15) HI(29)
  w = c; SD(15) HI(30)
  h[15] = c;
  c = 0;
  w = c; SD(0) LO(0)
  w = c; SA(0,1) LO(1)
  w = c; SA(0,2) SD(1) LO(2)
  w = c; SA(0,3) SA(1,2) LO(3)
  w = c; SA(0,4) SA(1,3) SD(2) LO(4)
  w = c; SA(0,5) SA(1,4) SA(2,3) LO(5)
  w = c; SA(0,6) SA(1,5) SA(2,4) SD(3) LO(6)
  w = c; SA(0,7) SA(1,6) SA(2,5) SA(3,4) LO(7)
  w = c; SA(0,8) SA(1,7) SA(2,6) SA(3,5) SD(4) LO(8)
  w = c; SA(0,9) SA(1,8) SA(2,7) SA(3,6) SA(4,5) LO(9)
  w = c; SA(0,10) SA(1,9) SA(2,8) SA(3,7) SA(4,6) SD(5) LO(10)
  w = c; SA(0,11) SA(1,10) SA(2,9) SA(3,8) SA(4,7) SA(5,6) LO(11)
  w = c; SA(0,12) SA(1,11) SA(2,10) SA(3,9) SA(4,8) SA(5,7) SD(6) LO(12)
  w = c; SA(0,13) SA(1,12) SA(2,11) SA(3,10) SA(4,9) SA(5,8) SA(6,7) LO(13)
  w = c; SA(0,14) SA(1,13) SA(2,12) SA(3,11) SA(4,10) SA(5,9) SA(6,8) SD(7) LO(14)
  w = c; SA(0,15) SA(1,14) SA(2,13) SA(3,12) SA(4,11) SA(5,10) SA(6,9) SA(7,8) LO(15)
  top = c;
  fold(o, r, top);
}

/* o = a * 121665 (the ladder's (A - 2) / 4), one product per limb */
sv M121665(gf o, const gf a)
{
  long w, c = 0, q, r[16];
  int i;
  for (i = 0; i < 16; i++) {
    w = a[i] * 121665 + c;
    q = w / 65536;
    r[i] = w - q * 65536;
    c = q;
  }
  fold(o, r, c);
}

#define AL(i) x = a[i]; y = b[i]; o[i] = x + y;
#define ZL(i) x = a[i]; y = b[i]; o[i] = x - y;

sv A(gf o, const gf a, const gf b)
{
  long x, y;
  AL(0) AL(1) AL(2) AL(3) AL(4) AL(5) AL(6) AL(7)
  AL(8) AL(9) AL(10) AL(11) AL(12) AL(13) AL(14) AL(15)
}

sv Z(gf o, const gf a, const gf b)
{
  long x, y;
  ZL(0) ZL(1) ZL(2) ZL(3) ZL(4) ZL(5) ZL(6) ZL(7)
  ZL(8) ZL(9) ZL(10) ZL(11) ZL(12) ZL(13) ZL(14) ZL(15)
}
