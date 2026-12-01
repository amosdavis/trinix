/* fpsat.c - what C leaves undefined and riscv64 defines: a NaN or an
 * out-of-range value converted to an integer saturates (FCVT with rtz:
 * NaN and anything above the range give the largest value, anything
 * below it the smallest; an unsigned target takes 0 for a negative).
 * trc folds constants the same way the machine converts at run time.
 * The host's answers differ (arm64, x86), so fpsat.want is riscv64's. */
#include "../../cc/t.h"

static void phex(unsigned long v)
{
    for (int i = 15; i >= 0; i--) putchar("0123456789abcdef"[(v >> (4 * i)) % 16]);
    putchar(' ');
}

static double vals[] = { 0.0 / 0.0, 1.0 / 0.0, -1.0 / 0.0, 1e300, -1e300, 3e9, -3e9, 5e9, -1.5, 1.8446744073709552e19 };
static long folded[] = { (long)(0.0 / 0.0), (long)(1.0 / 0.0), (long)-1e300, (long)(unsigned long)-1.5,
                         (long)(unsigned long)1e300, (int)3e9, (int)-3e9, (unsigned)5e9, (unsigned)-1.5,
                         (long)(unsigned)(0.0 / 0.0) };

int main(void)
{
    volatile double d;
    volatile float f;
    for (int i = 0; i < (int)(sizeof vals / sizeof vals[0]); i++) {
        d = vals[i];
        f = (float)d;
        phex((long)d); phex((unsigned long)d); phex((int)d); phex((unsigned)d);
        phex((long)f); phex((unsigned long)f); phex((int)f); phex((unsigned)f);
        putchar('\n');
    }
    for (int i = 0; i < (int)(sizeof folded / sizeof folded[0]); i++) phex(folded[i]);
    putchar('\n');
    d = 0.0 / 0.0;
    phex((long)d); phex((long)(unsigned long)-1.5); phex((long)(int)3e9);
    putchar('\n');
    return 0;
}
