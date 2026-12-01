/* bitconst.c - C bit operators with a constant operand (inlined by
 * trc, tools/trc/gen.c bit_const) and with two variables (os/lib/arch/trivm/rt.c),
 * over positive and negative values inside the 41-bit window. */
#include "t.h"

static long vals[] = { 0, 1, -1, 2, -2, 5, -5, 255, -255, 256, -256, 1000, -1000,
    65535, -65536, 123456789, -123456789, 1099511627775L, -1099511627776L,
    549755813888L, -549755813889L, 77777777777L, -77777777777L };

static long sum;

static void mix(long v)
{
    sum = (sum * 31 + v) % 1000000007L;
}

int main(void)
{
    int n = sizeof vals / sizeof vals[0];
    for (int i = 0; i < n; i++) {
        long x = vals[i];
        mix(x & 0);    mix(x & -1);  mix(x & 1);    mix(x & 0xff);  mix(x & 0xffff);
        mix(x & 0xfffff); mix(x & 0xffffffff); mix(x & 0xffffffffffL);
        mix(x & 2);    mix(x & 0x80); mix(x & 0x40000); mix(x & 0x8000000000L);
        mix(x & ~1);   mix(x & ~0x80); mix(x & ~0x40000L); mix(x & ~0x8000000000L);
        mix(x | 0);    mix(x | 1);   mix(x | 0x80); mix(x | 0x100000); mix(x | 0x4000000000L);
        mix(x ^ 0);    mix(x ^ -1);  mix(x ^ 1);    mix(x ^ 0x80); mix(x ^ 0x2000000);
        mix(x >> 0);   mix(x >> 1);  mix(x >> 3);   mix(x >> 17); mix(x >> 18); mix(x >> 30); mix(x >> 40);
        mix(x << 0);   mix((x % 1000) << 20); mix((x % 100) << 33);
        for (int j = 0; j < n; j++) {
            long y = vals[j];
            mix(x & y); mix(x | y); mix(x ^ y);
        }
        for (int k = 0; k < 29; k += 7) { mix(x >> k); mix((x % 1000) << k); }
    }
    unsigned u = 4000000000u;
    show("u", (u >> 4) + (u & 0xff) + (u >> 31));
    unsigned v = 3735928559u;                     /* 0xdeadbeef */
    show("ushl", (v << 1) % 1000003 + (v << 4) % 1000003 + (v << 9) % 1000003 + (v << 17) % 1000003 +
                 (v << 24) % 1000003 + (v << 31) % 1000003 + (v << 0) % 1000003);
    unsigned char c = 200;
    int cs = 0;
    for (int i = 0; i < 100; i++) { c = c + 1; cs += c > 0; }   /* a char local in a register */
    show("uchar", cs > 0);
    int f = 0;
    f |= 4; f |= 16; f &= ~4; f ^= 1;
    show("flags", f);
    show("test", (f & 16) ? 1 : 0);
    show("sum", sum);
    return 0;
}
