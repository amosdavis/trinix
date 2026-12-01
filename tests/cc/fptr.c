#include "t.h"

#ifdef __trivm__
typedef char *va_list;
#define va_start(ap, last) (ap = (char *)&(last) + 3)
#define va_arg(ap, t) (*(t *)((ap += 3) - 3))
#define va_end(ap)
#else
#include <stdarg.h>
#endif
#define SQ(x) ((x) * (x))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define N 4

#if N > 3 && defined(SQ)
#define BIG 1
#else
#define BIG 0
#endif
#ifdef NOPE
#error should not happen
#endif

int add(int a, int b) { return a + b; }
int mul(int a, int b) { return a * b; }
int apply(int (*f)(int, int), int a, int b) { return f(a, b); }
int (*ops[2])(int, int) = { add, mul };

int vsum(int n, ...)
{
    va_list ap;
    int s = 0;
    va_start(ap, n);
    while (n-- > 0) s += va_arg(ap, int);
    va_end(ap);
    return s;
}

int main(void)
{
    show("apply", apply(add, 3, 4) + apply(mul, 3, 4));
    int (*f)(int, int) = mul;
    show("fp", f(6, 7));
    show("tbl", ops[0](1, 2) * 100 + ops[1](5, 5));
    show("va", vsum(4, 1, 2, 3, 4));
    show("sq", SQ(N + 1));
    show("max", MAX(SQ(3), 7));
    show("big", BIG);
    return 0;
}
