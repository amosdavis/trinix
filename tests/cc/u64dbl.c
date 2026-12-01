/* u64dbl.c - conversions between 64-bit integers and double */
#include "t.h"
typedef unsigned long long u64;
typedef long long i64;
int main(void)
{
    u64 big = 6755399441055744ULL;          /* 3 * 2^51 */
    double d = (double)big;
    u64 back = (u64)d;
    pnum(back == big);
    pnum((u64)(d / 2251799813685248.0) == 3);   /* / 2^51 */
    i64 neg = -123456789012345LL;
    double dn = (double)neg;
    pnum((i64)dn == neg);
    double x = 3.0;
    u64 m = (u64)(x * 4503599627370496.0 + 0.5);   /* 3 * 2^52 */
    pnum(m == 13510798882111488ULL);
    u64 h = 9007199254740991ULL;            /* 2^53 - 1 */
    pnum((u64)(double)h == h);
    return 0;
}
