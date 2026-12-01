/* trivm_trits.c - trinix: the tables of tomcrypt_trivm.h, made on
 * first use (about half a million instructions, mostly ltc_trivm_t16). */
#include "tomcrypt.h"

#ifdef __trivm__
#include "tomcrypt_trivm.h"

long ltc_trivm_t16[65536];
static signed char l8tab[6561];
signed char *ltc_trivm_l8 = l8tab + 3280;
int ltc_trivm_ready;

void ltc_trivm_init(void)
{
   long p, k, v, t, d, base, t8[256], *q, *s, *e;
   signed char *l8 = ltc_trivm_l8;

   /* t8[v]: the 8 trits of a byte, bit i the trit 1 - 2 b_i at 3^i;
    * setting bit k takes 2 * 3^k off */
   t8[0] = 3280;
   for (k = 0, p = 1, v = 1; k < 8; k++, p *= 3, v *= 2) {
      for (t = v; t < 2 * v; t++) t8[t] = t8[t - v] - 2 * p;
   }
   /* t16[256 h + l] = t8[h] 3^8 + t8[l], four at a time */
   q = ltc_trivm_t16;
   for (k = 0; k < 256; k++) {
      base = t8[k] * 6561;
      for (s = t8, e = t8 + 256; s < e; s += 4, q += 4) {
         t = s[0]; q[0] = base + t;
         t = s[1]; q[1] = base + t;
         t = s[2]; q[2] = base + t;
         t = s[3]; q[3] = base + t;
      }
   }
   /* l8[t] = sum t_i 2^i over the balanced digits of t: the lowest digit
    * plus twice the rest, which is smaller, so in order of |t| */
   l8[0] = 0;
   for (t = 1; t <= 3280; t++) {
      d = t % 3;                       /* balanced digit of t: -1, 0, 1 */
      if (d == 2) d = -1;
      l8[t] = (signed char)(d + 2 * l8[(t - d) / 3]);
      l8[-t] = (signed char)-l8[t];
   }
   ltc_trivm_ready = 1;
}
#endif
