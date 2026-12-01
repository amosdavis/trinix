/* rt64.c - 64-bit integers for trc (long long, int64_t, uint64_t).
 *
 * A 64-bit value is two words in memory: lo then hi, each holding 32
 * bits as a number 0..2^32-1. Signed values are two's complement over
 * the 64 bits, exactly as on a binary machine. The compiler hands these
 * helpers pointers (dst, a, b); results are written to dst. Every
 * intermediate stays below 2^34, well inside a 27-trit word.
 */
#define M16 65536L
#define M32 4294967296L
#define H31 2147483648L

struct w64 { long lo, hi; };
void __neg64(struct w64 *d, struct w64 *a);

static void set(struct w64 *d, long lo, long hi)
{
    d->lo = lo;
    d->hi = hi;
}

void __from_long64(struct w64 *d, long v)
{
    /* |v| < 3^27/2 < 2^42: split into 32-bit limbs, then negate */
    long u = v < 0 ? -v : v;
    set(d, u % M32, u / M32);
    if (v < 0) __neg64(d, d);
}

void __from_ulong64(struct w64 *d, long v) { set(d, v % M32, v / M32 % M32); }

long __to_long64(struct w64 *a)
{
    /* exact when the value fits a word (|v| < 3.8e12), else wraps */
    if (a->hi >= H31) {
        long hi = M32 - 1 - a->hi, lo = M32 - a->lo;   /* -(value) */
        if (lo == M32) { lo = 0; hi = hi + 1; }
        return -(hi * M32 + lo);
    }
    return a->hi * M32 + a->lo;
}

long __to_ulong64(struct w64 *a) { return a->hi * M32 + a->lo; }

/* the value modulo m, for a conversion to an unsigned type that wraps
 * at m (2^32, 2^16, 2^8, or 3^9 for a tryte): exact for any value */
long __to_umod64(struct w64 *a, long m)
{
    if (M32 % m == 0) return a->lo % m;
    return (a->hi % m * (M32 % m) + a->lo % m) % m;
}

long __test64(struct w64 *a) { return a->lo != 0 || a->hi != 0; }

void __add64(struct w64 *d, struct w64 *a, struct w64 *b)
{
    long lo = a->lo + b->lo, c = lo >= M32;
    set(d, lo % M32, (a->hi + b->hi + c) % M32);
}

void __sub64(struct w64 *d, struct w64 *a, struct w64 *b)
{
    long lo = a->lo - b->lo, br = lo < 0;
    if (br) lo += M32;
    long hi = a->hi - b->hi - br;
    if (hi < 0) hi += M32;
    set(d, lo, hi);
}

void __neg64(struct w64 *d, struct w64 *a)
{
    struct w64 z;
    set(&z, 0, 0);
    __sub64(d, &z, a);
}

void __not64(struct w64 *d, struct w64 *a) { set(d, M32 - 1 - a->lo, M32 - 1 - a->hi); }

/* 16-bit digits for multiplication */
static void digs(struct w64 *a, long *x)
{
    x[0] = a->lo % M16;
    x[1] = a->lo / M16;
    x[2] = a->hi % M16;
    x[3] = a->hi / M16;
}

void __mul64(struct w64 *d, struct w64 *a, struct w64 *b)
{
    long x[4], y[4], r[4];
    digs(a, x);
    digs(b, y);
    long carry = 0;
    for (int k = 0; k < 4; k++) {
        long s = carry;
        for (int i = 0; i <= k; i++) s += x[i] * y[k - i];
        r[k] = s % M16;
        carry = s / M16;
    }
    set(d, r[0] + r[1] * M16, r[2] + r[3] * M16);
}

long __ucmp64(struct w64 *a, struct w64 *b)
{
    if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    return 0;
}

long __cmp64(struct w64 *a, struct w64 *b)
{
    int na = a->hi >= H31, nb = b->hi >= H31;
    if (na != nb) return na ? -1 : 1;
    return __ucmp64(a, b);
}

static int bit(struct w64 *a, int i)
{
    long w = i < 32 ? a->lo : a->hi;
    for (int k = 0; k < i % 32; k++) w = w / 2;
    return (int)(w % 2);
}

void __shl64(struct w64 *d, struct w64 *a, long n)
{
    long lo = a->lo, hi = a->hi;
    if (n <= 0) { set(d, lo, hi); return; }
    if (n >= 64) { set(d, 0, 0); return; }
    while (n-- > 0) {
        hi = (hi * 2 + lo / H31) % M32;
        lo = (lo * 2) % M32;
    }
    set(d, lo, hi);
}

static void shr(struct w64 *d, struct w64 *a, long n, int arith)
{
    long lo = a->lo, hi = a->hi, sign = arith && hi >= H31;
    if (n <= 0) { set(d, lo, hi); return; }
    if (n >= 64) { set(d, sign ? M32 - 1 : 0, sign ? M32 - 1 : 0); return; }
    while (n-- > 0) {
        lo = lo / 2 + (hi % 2) * H31;
        hi = hi / 2 + (sign ? H31 : 0);
    }
    set(d, lo, hi);
}

void __shr64(struct w64 *d, struct w64 *a, long n) { shr(d, a, n, 1); }
void __ushr64(struct w64 *d, struct w64 *a, long n) { shr(d, a, n, 0); }

/* bitwise ops limb by limb, 16 bits at a time with plain arithmetic */
static long op16(long x, long y, int op)
{
    long r = 0, p = 1;
    for (int i = 0; i < 16; i++) {
        long bx = x % 2, by = y % 2;
        long b = op == 0 ? bx * by : op == 1 ? bx + by - bx * by : (bx + by) % 2;
        r += b * p;
        x /= 2;
        y /= 2;
        p *= 2;
    }
    return r;
}

static long op32(long x, long y, int op)
{
    return op16(x % M16, y % M16, op) + op16(x / M16, y / M16, op) * M16;
}

void __and64(struct w64 *d, struct w64 *a, struct w64 *b) { set(d, op32(a->lo, b->lo, 0), op32(a->hi, b->hi, 0)); }
void __or64(struct w64 *d, struct w64 *a, struct w64 *b) { set(d, op32(a->lo, b->lo, 1), op32(a->hi, b->hi, 1)); }
void __xor64(struct w64 *d, struct w64 *a, struct w64 *b) { set(d, op32(a->lo, b->lo, 2), op32(a->hi, b->hi, 2)); }

/* unsigned division: restoring shift-subtract over 64 bits */
static void udivmod(struct w64 *q, struct w64 *r, struct w64 *a, struct w64 *b)
{
    struct w64 rem, quo, one;
    set(&rem, 0, 0);
    set(&quo, 0, 0);
    set(&one, 1, 0);
    if (b->lo == 0 && b->hi == 0) { set(q, 0, 0); set(r, 0, 0); return; }
    for (int i = 63; i >= 0; i--) {
        __shl64(&rem, &rem, 1);
        if (bit(a, i)) rem.lo += 1;
        __shl64(&quo, &quo, 1);
        if (__ucmp64(&rem, b) >= 0) {
            __sub64(&rem, &rem, b);
            quo.lo += 1;
        }
    }
    if (q) set(q, quo.lo, quo.hi);
    if (r) set(r, rem.lo, rem.hi);
}

void __udiv64(struct w64 *d, struct w64 *a, struct w64 *b) { udivmod(d, 0, a, b); }
void __umod64(struct w64 *d, struct w64 *a, struct w64 *b) { udivmod(0, d, a, b); }

static int neg(struct w64 *a) { return a->hi >= H31; }

void __div64(struct w64 *d, struct w64 *a, struct w64 *b)
{
    struct w64 x, y;
    int na = neg(a), nb = neg(b);
    if (na) __neg64(&x, a); else set(&x, a->lo, a->hi);
    if (nb) __neg64(&y, b); else set(&y, b->lo, b->hi);
    udivmod(d, 0, &x, &y);
    if (na != nb) __neg64(d, d);
}

void __mod64(struct w64 *d, struct w64 *a, struct w64 *b)
{
    struct w64 x, y;
    int na = neg(a);
    if (na) __neg64(&x, a); else set(&x, a->lo, a->hi);
    if (neg(b)) __neg64(&y, b); else set(&y, b->lo, b->hi);
    udivmod(0, d, &x, &y);
    if (na) __neg64(d, d);
}

/* decimal / hex text for printf: writes digits into buf, returns length */
long __fmt64(char *buf, struct w64 *a, long base, long is_signed, long upper)
{
    struct w64 v, b, r;
    char tmp[70];
    int n = 0, minus = 0;
    set(&v, a->lo, a->hi);
    if (is_signed && neg(&v)) { minus = 1; __neg64(&v, &v); }
    set(&b, base, 0);
    char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do {
        udivmod(&v, &r, &v, &b);
        tmp[n++] = dg[r.lo];
    } while (v.lo || v.hi);
    int k = 0;
    if (minus) buf[k++] = '-';
    while (n > 0) buf[k++] = tmp[--n];
    buf[k] = 0;
    return k;
}

/* strtoull core: parse digits into a 64-bit value */
void __parse64(struct w64 *d, char *s, char **end, long base)
{
    struct w64 v, b, dig;
    int minus = 0;
    while (*s == ' ' || *s == '\t' || *s == '\n') s++;
    if (*s == '-') { minus = 1; s++; } else if (*s == '+') s++;
    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
    else if (base == 0 && s[0] == '0') base = 8;
    else if (base == 0) base = 10;
    set(&v, 0, 0);
    set(&b, base, 0);
    for (;; s++) {
        long c = *s, x;
        if (c >= '0' && c <= '9') x = c - '0';
        else if (c >= 'a' && c <= 'z') x = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') x = c - 'A' + 10;
        else break;
        if (x >= base) break;
        __mul64(&v, &v, &b);
        set(&dig, x, 0);
        __add64(&v, &v, &dig);
    }
    if (minus) __neg64(&v, &v);
    if (end) *end = s;
    set(d, v.lo, v.hi);
}
