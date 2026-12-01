#include "t.h"
struct range { int start, end, quant; char tag; };
static int rangelen(struct range r) { r.start = 100; return (r.end - r.start + 1) * r.quant + r.tag; }
struct pair { int q, r; long big[3]; };
static struct pair split(int a, int b) { struct pair p = { a / b, a % b, { 1, 2, 3 } }; return p; }
union inner { int i; char *s; };
struct outer { int k; union inner u; int arr[3]; } od = { .u.i = 5, .arr[1] = 8, .k = 2 };
static int mix(int a, struct range r, int b) { return a * 1000 + r.end * 10 + b; }
int main(void)
{
    struct range set[2] = { { 1, 5, 2, 0 }, { 3, 4, 1, 1 } };
    show("len", rangelen(set[0]) + rangelen(set[1]));
    show("orig", set[0].start);
    show("mix", mix(7, set[1], 9));
    struct pair pr = split(47, 5);
    show("split", pr.q * 10 + pr.r + (int)pr.big[2] * 100);
    show("split2", split(9, 4).r);
    show("desig", od.u.i + od.arr[1] * 10 + od.k * 100);
    unsigned int flags = 0;
    struct bits { unsigned int a : 1, b : 3; int c; } bb;
    bb.a = 1; bb.b = 5; bb.c = 2;
    show("bits", bb.a + bb.b * 10 + bb.c * 100 + (int)flags);
    return 0;
}
