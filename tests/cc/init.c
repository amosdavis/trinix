#include "t.h"

int a[] = { 1, 2, 3, 4 };
char *names[] = { "zero", "one", "two", 0 };
struct kv { char *k; int v; } table[] = { {"a", 1}, {"bb", 2}, {"ccc", 3} };
char s1[] = "abc";
char s2[10] = "xy";
int m[2][3] = { {1, 2, 3}, {4, 5, 6} };
int *pa = &a[2];
static int hidden = 42;
int counter(void) { static int c; return ++c; }

int main(void)
{
    int i;
    show("a", a[0] + a[3] + sizeof(a) / sizeof(a[0]));
    for (i = 0; names[i]; i++) { pstr(names[i]); putchar(' '); }
    putchar('\n');
    show("n", sizeof(names) / sizeof(names[0]));
    for (i = 0; i < 3; i++) { pstr(table[i].k); show("", table[i].v); }
    show("s1", sizeof(s1));
    pstr(s1); pstr(s2); putchar('\n');
    show("m", m[1][2] * 10 + m[0][1]);
    show("pa", *pa);
    show("hidden", hidden);
    counter(); counter();
    show("ctr", counter());
    int la[5] = { 9, 8 };
    show("la", la[0] + la[1] + la[4]);
    char ls[] = "local";
    pstr(ls); putchar('\n');
    show("lsz", sizeof(ls));
    return 0;
}
