/* abi.c - what the riscv64 back end must get right beyond tests/cc:
 * structs of every size class by value (in one register, two, a7 and
 * the stack, by reference) and as results, more arguments than
 * registers, variadic calls past a7, function pointers, frames beyond
 * a 12-bit offset, a function long enough that branches are relaxed,
 * conversions between every integer width, unsigned compares and
 * switches. Built by the host cc (-funsigned-char) and by trc; both
 * must print the same. */
#include "../../cc/t.h"
#include <stdarg.h>

struct s1 { char a; };
struct s3 { char a, b, c; };
struct s8 { int a; short b; char c; };
struct s12 { int a, b, c; };
struct s16 { long a; int b; };
struct s17 { char a[17]; };
struct s40 { long a[5]; };

static long sum1(struct s1 x) { return x.a; }
static long sum3(struct s3 x) { return x.a + x.b * 10 + x.c * 100; }
static long sum8(struct s8 x) { return x.a + x.b + x.c; }
static long sum12(struct s12 x) { return x.a + x.b + x.c; }
static long sum16(struct s16 x) { return x.a + x.b; }
static long sum17(struct s17 x) { long s = 0; for (int i = 0; i < 17; i++) s += x.a[i]; x.a[0] = 99; return s; }
static long sum40(struct s40 x) { return x.a[0] + x.a[4]; }

/* seven longs, then a 16-byte struct: half in a7, half on the stack */
static long split(long a, long b, long c, long d, long e, long f, long g, struct s16 x, int h)
{
    return a + b + c + d + e + f + g + x.a * 1000 + x.b * 100 + h;
}

static long many(char a, short b, int c, long d, unsigned char e, unsigned short f, unsigned g,
                 unsigned long h, int i, long j, char k, int l)
{
    return a + b + c + d + e + f + g + h + i + j + k + l;
}

static struct s3 mk3(int k) { struct s3 r = { (char)k, (char)(k + 1), (char)(k + 2) }; return r; }
static struct s12 mk12(int k) { struct s12 r = { k, k * 2, k * 3 }; return r; }
static struct s16 mk16(long k) { struct s16 r = { k, (int)k + 1 }; return r; }
static struct s40 mk40(long k) { struct s40 r; for (int i = 0; i < 5; i++) r.a[i] = k + i; return r; }

static long vsum(int n, ...)
{
    va_list ap;
    long s = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) s = s * 3 + va_arg(ap, long);
    va_end(ap);
    return s;
}

static int vmix(char *fmt, ...)
{
    va_list ap;
    int s = 0;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt == 'i') s = s * 7 + va_arg(ap, int);
        else if (*fmt == 'l') s = s * 7 + (int)(va_arg(ap, long) % 1000);
        else if (*fmt == 'p') s = s * 7 + *va_arg(ap, char *);
    }
    va_end(ap);
    return s;
}

static long apply(long (*f)(long, long, long, long, long, long, long, long, long, long), long x)
{
    return f(x, 2, 3, 4, 5, 6, 7, 8, 9, 10);
}

static long ten(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    return a * 1000000000L + b + c * 10 + d * 100 + e * 1000 + f * 10000 + g * 100000 + h * 1000000 + i * 10000000 + j;
}

/* a frame of more than 4 KiB: offsets beyond 12 bits */
static long big_frame(int k)
{
    long a[700];
    char b[3000];
    long x = k;
    for (int i = 0; i < 700; i++) a[i] = i * k;
    for (int i = 0; i < 3000; i++) b[i] = (char)i;
    return a[699] + b[2999] + x + sum3(mk3(k));
}

/* more than 4 KiB of code between a loop's test and its body */
static long long_body(int n)
{
    long s = 0, t = 1;
    for (int i = 0; i < n; i++) {
#define STEP s = s * 3 + t; t = t * 5 + i; s = s ^ t; t = t - (s >> 3);
#define STEP8 STEP STEP STEP STEP STEP STEP STEP STEP
        STEP8 STEP8 STEP8 STEP8 STEP8 STEP8 STEP8 STEP8
        if (s == 12345) break;
        STEP8 STEP8 STEP8 STEP8 STEP8 STEP8 STEP8 STEP8
    }
    return s;
}

static int sw(unsigned u)
{
    switch (u) {
    case 0: return 1;
    case 0xFFFFFFFFu: return 2;
    case 0x80000000u: return 3;
    case 7: return 4;
    }
    return 5;
}

static int swl(long v)
{
    switch (v) {
    case -1: return 1;
    case 1000000000000L: return 2;
    case 3: return 3;
    default: return 4;
    }
}

static int swc(char c)
{
    switch (c) {
    case 'a': return 1;
    case 200: return 2;
    }
    return 3;
}

struct node { struct node *next; int v; char tag; };
static struct node n3 = { 0, 3, 'c' }, n2 = { &n3, 2, 'b' }, n1 = { &n2, 1, 'a' };
static struct node *list = &n1;
static char *names[] = { "zero", "one", "two" };
static int grid[2][3] = { { 1, 2, 3 }, { 4, 5, 6 } };
static long big = 0x123456789ABCDEFL;
static unsigned long ubig = 0xFEDCBA9876543210UL;
static short negs = -12345;

int main(void)
{
    struct s1 a1 = { 7 };
    struct s3 a3 = { 1, 2, 3 };
    struct s8 a8 = { 100000, -2, 3 };
    struct s12 a12 = { 1, 2, 3 };
    struct s16 a16 = { 5000000000L, -7 };
    struct s17 a17;
    struct s40 a40 = { { 1, 2, 3, 4, 5 } };
    for (int i = 0; i < 17; i++) a17.a[i] = (char)(i * 3);
    show("s1", sum1(a1));
    show("s3", sum3(a3));
    show("s8", sum8(a8));
    show("s12", sum12(a12));
    show("s16", sum16(a16));
    show("s17", sum17(a17));
    show("s17copy", a17.a[0]);
    show("s40", sum40(a40));
    show("split", split(1, 2, 3, 4, 5, 6, 7, a16, 9));
    show("many", many(-1, -2, -3, -4, 250, 65000, 4000000000u, 10000000000UL, 5, 6, 'x', 7));
    show("mk3", sum3(mk3(10)));
    show("mk12", mk12(4).c);
    show("mk16", mk16(1L << 40).a + mk16(9).b);
    show("mk40", mk40(100).a[4] + mk40(1).a[0]);
    struct s40 c40 = mk40(7);
    c40 = mk40(c40.a[1]);
    show("c40", c40.a[0] + c40.a[4]);
    show("vsum", vsum(11, 1L, 2L, 3L, 4L, 5L, 6L, 7L, 8L, 9L, 10L, 11L));
    show("vmix", vmix("ilpil", 1, 2L, "q", 3, 4000000004L));
    show("apply", apply(ten, 3));
    show("frame", big_frame(3));
    show("long", long_body(50) % 1000000);
    show("sw", sw(0) + sw(0xFFFFFFFF) * 10 + sw(0x80000000u) * 100 + sw(7) * 1000 + sw(8) * 10000);
    show("swl", swl(-1) + swl(1000000000000L) * 10 + swl(3) * 100 + swl(4) * 1000);
    show("swc", swc('a') + swc((char)200) * 10 + swc('b') * 100);
    /* conversions */
    int i300 = 300, im1 = -1;
    long l = -5000000000L;
    show("c1", (char)i300);
    show("c2", (signed char)200);
    show("c3", (short)70000);
    show("c4", (unsigned short)im1);
    show("c5", (long)(unsigned)im1);
    show("c6", (int)l);
    show("c7", (unsigned long)im1 % 1000);
    show("c8", (long)(unsigned char)im1 + (long)(signed char)im1);
    unsigned u = 0xFFFFFFFFu;
    show("u1", u > 1);
    show("u2", (unsigned long)-1 > 0);
    show("u3", -1 < 0u);
    show("u4", (long)u + 1);
    show("u5", u + 1L);
    show("u6", u / 3);
    show("u7", -7 / 2 * 100 + -7 % 2);
    show("u8", (unsigned)-7 / 2);
    show("u9", (unsigned long)-7 % 10);
    show("sh1", -256 >> 4);
    show("sh2", u >> 28);
    show("sh3", 1L << 62 >> 60);
    show("sh4", (int)(1u << 31) < 0);
    int k = 33;
    show("sh5", 1L << k);
    /* data */
    long s = 0;
    for (struct node *p = list; p; p = p->next) s = s * 10 + p->v + (p->tag - 'a') * 100;
    show("list", s);
    show("names", names[2][1] + names[0][0]);
    show("grid", grid[1][2] * 10 + grid[0][1]);
    show("big", big % 1000000007);
    show("ubig", ubig % 1000000007);
    show("negs", negs);
    show("sizes", sizeof(struct s3) + sizeof(struct s8) * 10 + sizeof(struct s16) * 100 + sizeof(struct node) * 1000);
    return 0;
}
