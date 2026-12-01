#include "t.h"

int main(void)
{
    long x = 0x5A, y = 0x0F, n = -6;
    show("and", x & y);
    show("or", x | y);
    show("xor", x ^ y);
    show("not", ~x);
    show("shl", x << 3);
    show("shr", x >> 2);
    show("nand", n & 7);
    show("nor", n | 1);
    show("nshr", n >> 1);
    show("nshr2", -7 >> 1);
    long h = 0;
    char *s = "hash me";
    while (*s) { h = (h << 5) ^ (h >> 2) ^ *s++; h &= 0xFFFFFF; }
    show("hash", h);
    int v = 1;
    v <<= 10;
    v |= 3;
    v &= ~1;
    show("ops", v);
    show("mask", (1000 >> 3) & 0x7);
    return 0;
}
