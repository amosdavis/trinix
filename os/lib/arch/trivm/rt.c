/* rt.c - runtime helpers the compiler calls for C bit operators.
 *
 * trivm words are balanced ternary. C's & | ^ << >> keep their binary
 * two's-complement meaning on a 41-bit window (2^41 < 3^27/2): values
 * within +-2^40 behave exactly as on a binary machine. Written without
 * bit operators, of course.
 */
void *__rt_alloc(long n);         /* malloc (stdlib.c); a bare program may return 0 */

#define BITS 41
#define MOD  2199023255552L          /* 2^41 */
#define HALF 1099511627776L          /* 2^40 */

static long tobin(long v)
{
    v = v % MOD;
    if (v < 0) v = v + MOD;
    return v;
}

static long frombin(long u)
{
    if (u >= HALF) u = u - MOD;
    return u;
}

/* op: 0 and, 1 or, 2 xor, four bits per step through a 16x16 table
 * (filled on first use). trc inlines the forms with a constant operand
 * (tools/trc/gen.c, bit_const); these are for the general case. */
static char tab[3][256];
static int ready;
static long p2[46];                  /* 2^0 .. 2^45 */

static void init(void)
{
    long p = 1;
    for (int i = 0; i < 46; i++) { p2[i] = p; p = p * 2; }
    for (int x = 0; x < 16; x++)
        for (int y = 0; y < 16; y++) {
            int a = 0, o = 0, e = 0, q = 1, u = x, v = y;
            for (int i = 0; i < 4; i++) {
                int bx = u % 2, by = v % 2;
                a = a + bx * by * q;
                o = o + (bx + by - bx * by) * q;
                e = e + (bx + by) % 2 * q;
                u = u / 2;
                v = v / 2;
                q = q * 2;
            }
            tab[0][x * 16 + y] = (char)a;
            tab[1][x * 16 + y] = (char)o;
            tab[2][x * 16 + y] = (char)e;
        }
    ready = 1;
}

/* A program that does many bit operations (a CRC, a hash) gets a byte
 * table for each operator after HOT calls: four steps for 32 bits
 * instead of eight. 65536 trytes each, from malloc, so programs that
 * use them rarely pay nothing. */
#define HOT 4096
static char *tab8[3];
static long calls[3];

/* threads start (os/lib/pthread.c): the small tables are made now, and
 * no byte table later (a plain store would not publish it to the other
 * harts in order) */
void __rt_threads(void)
{
    if (!ready) init();
    for (int op = 0; op < 3; op++) if (!tab8[op]) calls[op] = -1000000000000L;
}

static void make8(int op)
{
    char *t = __rt_alloc(65536), *n = tab[op];
    if (!t) return;
    for (int x = 0; x < 256; x++)
        for (int y = 0; y < 256; y++)
            t[x * 256 + y] = (char)(n[x % 16 * 16 + y % 16] + 16 * n[x / 16 * 16 + y / 16]);
    tab8[op] = t;
}

static long bitop(long a, long b, int op)
{
    if (!ready) init();
    long x = a >= 0 && a < MOD ? a : tobin(a), y = b >= 0 && b < MOD ? b : tobin(b);
    long r = 0, p = 1;
    char *t = tab8[op];
    if (!t && ++calls[op] == HOT) make8(op), t = tab8[op];
    if (t) {
        for (;;) {
            r = r + t[x % 256 * 256 + y % 256] * p;
            x = x / 256;
            y = y / 256;
            if (x == 0 || y == 0) break;
            p = p * 256;
        }
        if (op != 0 && (x || y)) r = r + (x + y) * p * 256;
        return r >= HALF ? r - MOD : r;
    }
    t = tab[op];
    for (;;) {
        r = r + t[x % 16 * 16 + y % 16] * p;
        x = x / 16;
        y = y / 16;
        if (x == 0 || y == 0) break;
        p = p * 16;
    }
    /* one side is used up: and gives nothing more, or and xor the rest */
    if (op != 0 && (x || y)) r = r + (x + y) * p * 16;
    return r >= HALF ? r - MOD : r;
}

/* x & (2^k - 1) is a remainder: inflate's masks change all the time,
 * so find k by a binary search over the powers of two */
long __and(long a, long b)
{
    if (!ready) init();
    if (b > 0 && b < p2[40]) {
        long t = b + 1;
        int lo = 1, hi = 40;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (p2[mid] < t) lo = mid + 1; else hi = mid;
        }
        if (p2[lo] == t) {
            long r = a % t;
            return r < 0 ? r + t : r;
        }
    }
    return bitop(a, b, 0);
}

long __or(long a, long b) { return bitop(a, b, 1); }
long __xor(long a, long b) { return bitop(a, b, 2); }

long __shl(long a, long n)
{
    if (n < 0) return a;
    if (!ready) init();
    if (n < 46) return a * p2[n];
    while (n-- > 0) a = a * 2;
    return a;
}

/* arithmetic shift right = floor division by 2^n */
long __shr(long a, long n)
{
    long d, q;
    if (n <= 0) return a;
    if (n > 45) return a < 0 ? -1 : 0;
    if (!ready) init();
    d = p2[n];
    q = a / d;
    if (a < 0 && q * d != a) q = q - 1;
    return q;
}

/* unsigned 32-bit multiply and shift, modulo 2^32: the full product of
 * two 32-bit values does not fit a 27-trit word, so work in 16-bit
 * halves (each partial product stays below 2^33) */
#define M16 65536L
#define M32 4294967296L

long __umul32(long a, long b)
{
    long al = a % M16, ah = a / M16 % M16, bl = b % M16, bh = b / M16 % M16;
    long mid = (ah * bl + al * bh) % M16;
    return (al * bl + mid * M16) % M32;
}

long __ushl32(long a, long n)
{
    if (n <= 0) return a;
    if (n >= 32) return 0;
    if (!ready) init();
    return a % p2[32 - n] * p2[n];
}
