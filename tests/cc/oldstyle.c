/* old-style (K&R) function definitions: the identifier list and the
 * declarations between ')' and '{'; arguments arrive promoted */
#include "t.h"

int add(a, b)
int a;
int b;
{
    return a + b;
}

static char *which(n)
int n;
{
    return n ? "yes" : "no";
}

int mixed(i, s, p)
int i;
char s;
int *p;
{
    return i + s + *p;
}

int twice(x)
float x;
{
    return (int)(x + x);
}

int main()
{
    int v = 7;
    show("add", add(2, 3));
    pstr(which(0));
    putchar('\n');
    show("mixed", mixed(1, 2, &v));
    show("twice", twice(1.0));
    show("char", add('A', 1));
    return 0;
}
