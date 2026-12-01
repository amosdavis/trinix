/* cval.c - the toolchain's exact 64-bit constants (tools/trc/cval.c)
 * against unsigned long long: the host's, and under trc trivm's
 * (os/lib/rt64.c). Both runs must print the same lines. */
#include "t.h"
#include "../../tools/trc/cval.c"

typedef unsigned long long u64;
typedef long long i64;

static u64 seed = 88172645463325252ULL;

static u64 next64(void)
{
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return seed;
}

static void tocv(struct cval *c, u64 x)
{
    c->lo = (long)(x % 4294967296ULL);
    c->hi = (long)(x / 4294967296ULL);
}

static int same(struct cval *c, u64 x)
{
    return c->lo == (long)(x % 4294967296ULL) && c->hi == (long)(x / 4294967296ULL);
}

static long bad;
static void check(char *what, int ok)
{
    if (!ok) { pstr("FAIL "); pstr(what); putchar('\n'); bad++; }
}

/* a value of interest: random, small, or near a power of two */
static u64 pick(int i)
{
    u64 r = next64();
    switch (i % 6) {
    case 0: return r;
    case 1: return r % 1000;
    case 2: return 0 - r % 1000;
    case 3: return (1ULL << (r % 64)) - r % 3;
    case 4: return r / 4294967296ULL;
    }
    return 9223372036854775808ULL - r % 2;
}

int main(void)
{
    struct cval a, b, r, m;
    long n = 0;
    for (int i = 0; i < 150; i++) {
        u64 x = pick(i), y = pick(i / 6 + i % 5), q, rem;
        int s = (int)(y % 64);
        i64 sx = (i64)x, sy = (i64)y;
        tocv(&a, x);
        tocv(&b, y);
        cv_add(&r, &a, &b); check("add", same(&r, x + y));
        cv_sub(&r, &a, &b); check("sub", same(&r, x - y));
        cv_mul(&r, &a, &b); check("mul", same(&r, x * y));
        cv_neg(&r, &a); check("neg", same(&r, 0 - x));
        cv_not(&r, &a); check("not", same(&r, ~x));
        cv_and(&r, &a, &b); check("and", same(&r, x & y));
        cv_or(&r, &a, &b); check("or", same(&r, x | y));
        cv_xor(&r, &a, &b); check("xor", same(&r, x ^ y));
        cv_shl(&r, &a, s); check("shl", same(&r, x << s));
        cv_shr(&r, &a, s, 1); check("shr u", same(&r, x >> s));
        cv_shr(&r, &a, s, 0); check("shr s", same(&r, (u64)(sx >> s)));
        if (y) {
            cv_div(&r, &m, &a, &b, 1);
            q = x / y; rem = x % y;
            check("div u", same(&r, q) && same(&m, rem));
            if (!(sy == -1 && x == 9223372036854775808ULL)) {
                cv_div(&r, &m, &a, &b, 0);
                check("div s", same(&r, (u64)(sx / sy)) && same(&m, (u64)(sx % sy)));
            }
        }
        check("cmp u", cv_cmp(&a, &b, 1) == (x < y ? -1 : x > y ? 1 : 0));
        check("cmp s", cv_cmp(&a, &b, 0) == (sx < sy ? -1 : sx > sy ? 1 : 0));
        for (int w = 8; w <= 64; w += 8) {
            u64 mask = w == 64 ? ~0ULL : (1ULL << w) - 1, v = x & mask;
            u64 sv = w < 64 && (v >> (w - 1)) ? v | ~mask : v;
            cv_wrap(&r, &a, w, 1); check("wrap u", same(&r, v));
            cv_wrap(&r, &a, w, 0); check("wrap s", same(&r, sv));
        }
        n++;
    }
    /* text, digits and host longs */
    char buf[32];
    struct cval t;
    t.lo = 0; t.hi = 0;
    char *d = "18446744073709551615";
    for (int k = 0; d[k]; k++) cv_digit(&t, 10, d[k] - '0');
    cv_text(buf, &t, 1); pstr(buf); putchar('\n');
    cv_text(buf, &t, 0); pstr(buf); putchar('\n');
    check("wrapped", cv_digit(&t, 10, 0));
    cv_set(&t, -3812798742493L);
    long v = 0;
    check("get", cv_get(&t, &v) && v == -3812798742493L);
    cv_set(&t, 3812798742493L);
    cv_add(&t, &t, &t);
    check("get out of range", !cv_get(&t, &v));
    cv_text(buf, &t, 0); pstr(buf); putchar('\n');
    tocv(&t, 0x123456789abcdefULL);
    check("field", cv_field(&t, 4, 12) == 0xcde && cv_field(&t, 32, 32) == 0x1234567);
    show("cases", n);
    show("bad", bad);
    return 0;
}
