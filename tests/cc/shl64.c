/* shl64.c - 64-bit shifts by a 64-bit count, as SQLite's OP_ShiftLeft
 * does them (u64 <<= i64, >>= too) */
#include "t.h"
typedef unsigned long long u64;
typedef long long i64;
static void phex(u64 v)
{
    char d[17];
    for (int i = 15; i >= 0; i--) { d[i] = "0123456789abcdef"[v % 16]; v /= 16; }
    d[16] = 0; pstr(d); putchar('\n');
}
int main(void)
{
    u64 x = 1; i64 b = 62, c = 63; int k = 40;
    x <<= b; phex(x);
    x = 1; x <<= c; phex(x);
    x = 1; x = x << b; phex(x);
    x = 0xf000000000000000ULL; x >>= b; phex(x);
    i64 y = -8; y >>= b; phex((u64)y);
    x = 3; x <<= k; phex(x);
    return 0;
}
