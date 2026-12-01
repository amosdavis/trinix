/* regs.c - locals in registers (tools/trc/regs.c): values must survive
 * calls and recursion, more variables than registers, address-taken
 * locals stay in memory, variadic functions, goto into loops, scopes
 * that reuse a register, pointer walks with *p++ loads and stores. */
#include "t.h"
#include <stdarg.h>

static long fib(long n)
{
    long a, b;
    if (n < 2) return n;
    a = fib(n - 1);
    b = fib(n - 2);
    return a + b;
}

/* every local is hot: more than the 14 registers */
static long many(long n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i = 9, j = 10;
    long k = 11, l = 12, m = 13, o = 14, p = 15, q = 16, r = 17, s = 18;
    for (long t = 0; t < n; t++) {
        a += b; b += c; c += d; d += e; e += f; f += g; g += h; h += i; i += j;
        j += k; k += l; l += m; m += o; o += p; p += q; q += r; r += s; s += a;
        a %= 1000; b %= 1000; c %= 1000; d %= 1000; e %= 1000; f %= 1000;
        g %= 1000; h %= 1000; i %= 1000; j %= 1000; k %= 1000; l %= 1000;
        m %= 1000; o %= 1000; p %= 1000; q %= 1000; r %= 1000; s %= 1000;
    }
    return a + b + c + d + e + f + g + h + i + j + k + l + m + o + p + q + r + s;
}

static void bump(long *p) { *p += 100; }

static long taken(long n)
{
    long x = 0, y = 0;
    for (long i = 0; i < n; i++) { x += i; y += 2 * i; }
    bump(&x);                      /* x stays in memory, y may not */
    return x * 1000 + y;
}

static long vsum(int n, ...)
{
    va_list ap;
    long t = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) t += va_arg(ap, long);
    va_end(ap);
    return t;
}

static long jumpy(long n)
{
    long i = 0, t = 0;
    goto inside;
    for (; i < n; i++) {
        t += i;
    inside:
        t += 1000;
    }
    return t;
}

static long scopes(long n)
{
    long t = 0;
    for (long i = 0; i < n; i++) {
        long u = i * 2;
        t += u;
    }
    for (long j = 0; j < n; j++) {
        long v = j * 3;
        {
            long w = v + 1;
            t += w;
        }
    }
    return t;
}

static void copy(char *d, char *s) { while ((*d++ = *s++)) ; }

static long walk(long *a, long n)
{
    long *p = a, *e = a + n, t = 0;
    while (p < e) *p++ *= 2;
    p = a;
    while (p < e) t += *p++;
    return t;
}

struct pt { long x, y; char c; };

static long members(struct pt *p, int n)
{
    long t = 0;
    for (int i = 0; i < n; i++, p++) {
        p->x = i;
        p->y = p->x * 10;
        p->c = (char)('a' + i);
        t += p->y + p->c;
    }
    return t;
}

static long nested(long n)
{
    long t = 0, i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < i; j++)
            t += i * j - (t > 1000 ? t / 3 : 0);
    return t;
}

int main(void)
{
    long arr[10];
    struct pt pts[5];
    char buf[32];
    for (int i = 0; i < 10; i++) arr[i] = i + 1;
    show("fib", fib(15));
    show("many", many(50));
    show("taken", taken(10));
    show("vsum", vsum(4, 10L, 20L, 30L, 40L));
    show("jumpy", jumpy(5));
    show("scopes", scopes(10));
    copy(buf, "register");
    pstr(buf);
    putchar('\n');
    show("walk", walk(arr, 10));
    show("members", members(pts, 5));
    show("nested", nested(30));
    long k = 5;
    k++;
    ++k;
    k -= 3;
    long m = k++;
    m += ++k;
    show("incs", k * 100 + m);
    return 0;
}
