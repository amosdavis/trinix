/* arralloc.c - SQLite's sqlite3ArrayAllocate size arithmetic: a 64-bit
 * value from an int through a ?: of int and 64-bit operands, times an int */
#include "t.h"
typedef long long i64;
static i64 grow(int *pnEntry, int *pIdx, int szEntry)
{
    i64 n = *pIdx = *pnEntry;
    if ((n & (n - 1)) == 0) {
        i64 sz = (n == 0) ? 1 : 2 * n;
        return sz * szEntry;
    }
    return -1;
}
int main(void)
{
    int idx, ns[] = { 0, 1, 2, 3, 4, 8, 1024 };
    for (int i = 0; i < 7; i++) { pnum((long)grow(&ns[i], &idx, 24)); pnum(idx); }
    return 0;
}
