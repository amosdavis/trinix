#include "t.h"

int g = 5;
int arr[10];
char msg[] = "hello";
char *ptr = "world";

int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

int sum(int *a, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

int slen(char *s) { char *p = s; while (*p) p++; return p - s; }

void swap(int *a, int *b) { int t = *a; *a = *b; *b = t; }

int main(void)
{
    int i, x = 7, y = -3;
    show("add", x + y);
    show("sub", x - y);
    show("mul", x * y);
    show("div", x / y);
    show("mod", x % y);
    show("neg", -x);
    show("prec", 2 + 3 * 4 - 10 / 2);
    show("fib20", fib(20));
    for (i = 0; i < 10; i++) arr[i] = i * i;
    show("sum", sum(arr, 10));
    show("g", g);
    g += 10;
    show("g2", g);
    show("slen", slen(msg) + slen(ptr));
    pstr(msg); putchar(' '); pstr(ptr); putchar('\n');
    swap(&x, &y);
    show("x", x);
    show("y", y);
    int *p = arr + 3;
    show("p", *p);
    show("p2", p[2]);
    show("pd", (arr + 9) - p);
    p++;
    show("p3", *p);
    char c = 'A';
    c += 2;
    show("c", c);
    char buf[8];
    buf[0] = 'o'; buf[1] = 'k'; buf[2] = 0;
    pstr(buf); putchar('\n');
    long big = 1000000000L;
    show("big", big * 1000);
    show("cmp", (x < y) + (x > y) * 2 + (x == 7) * 4 + (y != 7) * 8);
    show("not", !x + !0);
    show("land", (x && y) + (x || 0) + (0 && x));
    return 0;
}
