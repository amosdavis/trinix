/* i32p.c - #pragma trc int32 (unsigned to int wraps as on 32 bits) must
 * not touch conversions to 64-bit types: u32 -> u64 keeps the value */
#ifdef __trivm__
#pragma trc int32
#endif
#include "t.h"
typedef unsigned long long u64;
typedef unsigned int u32;
static void phex(u64 v)
{
    char d[17];
    for (int i = 15; i >= 0; i--) { d[i] = "0123456789abcdef"[v % 16]; v /= 16; }
    d[16] = 0; pstr(d); putchar('\n');
}
int main(void)
{
    u64 a = 0xffffffffffffffffULL, b = 0x8000000000000000ULL;
    u64 a0 = (u32)a; phex(a0);
    u64 a1 = a >> 32; phex(a1);
    u64 b1 = b >> 32; phex(b1);
    u64 p = a0 * b1; phex(p);
    u64 q = a1 * b1; phex(q);
    u64 t = (p >> 32) + (u32)p; phex(t);
    u32 u = (u32)p; phex(u);
    u64 z = (u64)u; phex(z);
    phex(q + (p >> 32));
    return 0;
}
