/* mul128.c - a 64x64->128-bit multiply in 32-bit halves (SQLite's
 * sqlite3Multiply128 without __uint128_t): u64 arithmetic, u32 casts,
 * shifts and masks */
#include "t.h"
typedef unsigned long long u64;
typedef unsigned int u32;
static u64 mul128(u64 a, u64 b, u64 *pLo)
{
    u64 a0 = (u32)a, a1 = a >> 32, b0 = (u32)b, b1 = b >> 32;
    u64 a0b0 = a0 * b0, a1b1 = a1 * b1, a0b1 = a0 * b1, a1b0 = a1 * b0;
    u64 t = (a0b0 >> 32) + (u32)a0b1 + (u32)a1b0;
    *pLo = (a0b0 & 0xffffffffULL) | (t << 32);
    return a1b1 + (a0b1 >> 32) + (a1b0 >> 32) + (t >> 32);
}
static void phex(u64 v)
{
    char d[17];
    for (int i = 15; i >= 0; i--) { d[i] = "0123456789abcdef"[v % 16]; v /= 16; }
    d[16] = 0;
    pstr(d);
    putchar(' ');
}
int main(void)
{
    u64 lo, x[] = { 0x8000000000000000ULL, 0xde0b6b3a76400000ULL, 0xffffffffffffffffULL, 0x123456789abcdef1ULL };
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) { phex(mul128(x[i], x[j], &lo)); phex(lo); putchar('\n'); }
    u32 u = 0xfffffffeU;
    u64 w = (u64)u * u;
    phex(w);
    putchar('\n');
    return 0;
}
