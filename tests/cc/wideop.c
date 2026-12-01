/* wideop.c - compound assignment of a 64-bit value to a narrower lvalue
 * (u32 += i64 added the address of the 64-bit value: SQLite's StrAccum)
 * and pointer arithmetic with a 64-bit offset. */
#include "t.h"
struct s { unsigned n; int k; };
int main(void)
{
    unsigned u = 5; long long N = 3; int i = 7;
    struct s st = { 10, 20 }, *p = &st;
    u += N; pnum(u);
    i -= N; pnum(i);
    p->n += N; pnum(p->n);
    p->k *= N; pnum(p->k);
    char buf[40]; char *z = buf;
    long long off = 4;
    pnum(&z[p->n - N] - buf);
    pnum((z + off) - buf);
    return 0;
}
