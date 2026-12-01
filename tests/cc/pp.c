#include "t.h"
#include <stdarg.h>
#define STR(x) #x
#define CAT3(a, b, c) a + b + c
#define MAX2(a, b) ((a) > (b) ? (a) : (b))
#define LOG(e) (pstr(#e " = "), pnum(e), putchar('\n'))
#define SUM(...) sum(sizeof((long[]){__VA_ARGS__}) / sizeof(long), __VA_ARGS__)
#define SHOWV(label, ...) show(label, 0 __VA_OPTS(__VA_ARGS__))
#define __VA_OPTS(...) , ##__VA_ARGS__
#define IF_ON(...) __VA_ARGS__
#define IF_OFF(...)
#define VSTR(...) #__VA_ARGS__
#define NAMED(fmt, rest...) show(fmt, rest)
#define OBJ (7)
static long sum(long n, ...)
{
    va_list ap;
    long s = 0;
    va_start(ap, n);
    while (n--) s += va_arg(ap, long);
    va_end(ap);
    return s;
}
enum { E0 = 0, IF_ON(E1,) IF_OFF(EX,) E2 };
#define TWICE(x) ((x) * 2)
#define ALIAS TWICE              /* an object-like name for a function-like one */
#define ALIAS2 ALIAS

int main(void)
{
    pstr(STR(hello   world)); putchar('\n');
    pstr(STR(1+2)); putchar('\n');
    LOG(CAT3(1, 2, 3) * 2);
    show("nested", MAX2(1, MAX2(5, MAX2(3, 4))));
    show("line", __LINE__);
    char *f = __FILE__;
    show("file_ok", f[0] != 0);
    show("sum", SUM(1, 2, 3, 4));
    show("enum", E2);
    pstr(VSTR(a, b,  c)); putchar('\n');
    NAMED("named", 42);
    show("obj", OBJ);
    show("alias", ALIAS(21));
    show("alias2", ALIAS2(5) + ALIAS (1));
    return 0;
}
