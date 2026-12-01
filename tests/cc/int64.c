#include "t.h"
#include <stdint.h>

static void p64(char *label, uint64_t v)
{
    char buf[30];
    int i = 0;
    pstr(label);
    putchar('=');
    do { buf[i++] = '0' + (int)(v % 10); v /= 10; } while (v);
    while (i > 0) putchar(buf[--i]);
    putchar('\n');
}

static void s64(char *label, int64_t v)
{
    if (v < 0) { pstr(label); pstr("=-"); p64("", (uint64_t)-v); return; }
    p64(label, (uint64_t)v);
}

int64_t add(int64_t a, int64_t b) { return a + b; }
uint64_t fnv64(char *s)
{
    uint64_t h = 14695981039346656037ULL;
    while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211ULL; }
    return h;
}

struct rec { int tag; int64_t big; };

int main(void)
{
    uint64_t m = 0xFFFFFFFFFFFFFFFFULL;
    p64("max", m);
    p64("wrap", m + 2);
    int64_t n = -5;
    s64("neg", n);
    s64("mul", (int64_t)123456789 * 987654321);
    p64("big", 12345678901234567890ULL / 7);
    p64("mod", 12345678901234567890ULL % 1000);
    s64("sdiv", -1000000000000LL / 3);
    s64("smod", -1000000000007LL % 10);
    p64("shl", (uint64_t)1 << 63);
    p64("shr", 0x8000000000000000ULL >> 60);
    s64("sar", (int64_t)-256 >> 4);
    p64("and", 0xF0F0F0F0F0F0F0F0ULL & 0x0FF00FF00FF00FF0ULL);
    p64("xor", 0xAAAAAAAAAAAAAAAAULL ^ 0x5555555555555555ULL);
    p64("not", ~(uint64_t)0 - 1);
    show("cmp", (m > 1) + ((int64_t)-1 < 0) * 2 + (n == -5) * 4);
    show("tolong", (long)(int64_t)-123456);
    s64("fn", add(1LL << 40, -1));
    p64("fnv", fnv64("hello"));
    int64_t acc = 0;
    for (int i = 0; i < 10; i++) acc += (int64_t)i * 1000000000000LL;
    s64("acc", acc);
    acc++;
    acc -= 2;
    s64("incdec", acc);
    struct rec r;
    r.tag = 1;
    r.big = -9000000000000000000LL;
    s64("rec", r.big);
    if (r.big) show("truth", 1);
    show("sizeof", sizeof(int64_t) == 2 * sizeof(int));
    return 0;
}
