/* fptest.c - floating point end to end inside trinix: libm accuracy,
 * printf/strtod round trips and ternary-specific facts. Prints
 * "fptest ok" when every check passes. On a binary machine (IEEE
 * doubles) the tolerances are a few units in the last place and the
 * ternary facts become their binary counterparts. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <sys/wait.h>

#ifdef __trivm__
#define T20 1e-20                       /* 45 trits: about 21 digits */
#define T19 1e-19
#else
#define T20 4.5e-16                     /* 53 bits: 2 ulp */
#define T19 4.5e-16
#endif

static int bad;

static void near(char *what, double got, double want, double tol)
{
    double d = got - want;
    if (d < 0) d = -d;
    if (!(d <= tol * (want < 0 ? -want : want > 1 ? want : 1))) {
        printf("FAIL %s: %.22g, want %.22g\n", what, got, want);
        bad++;
    }
}

static void text(char *what, char *got, char *want)
{
    if (strcmp(got, want)) { printf("FAIL %s: [%s], want [%s]\n", what, got, want); bad++; }
}

int main(void)
{
    char buf[200];
    double third = 1.0 / 3;
    near("sqrt", sqrt(2.0) * sqrt(2.0), 2, T20);
    near("exp", exp(1.0), 2.718281828459045235360287, T20);
    near("exp-", exp(-50.0), 1.928749847963917783e-22, T19);
    near("log", log(10.0), 2.302585092994045684017991, T20);
    near("log-e", log(exp(3.5)), 3.5, T20);
    near("sin", sin(M_PI / 6), 0.5, T20);
    near("cos", cos(2.0), -0.4161468365471423869975683, T19);
    near("tan", tan(1.0), 1.557407724654902230506975, T19);
    near("atan", atan(1.0) * 4, M_PI, T20);
    near("atan2", atan2(-1.0, -1.0), -3 * M_PI / 4, T20);
    near("asin", asin(0.5) * 6, M_PI, T19);
    near("pow", pow(2.0, 0.5), M_SQRT2, T20);
    near("pow-int", pow(3.0, 40), 12157665459056928801.0, 0);
    near("cbrt", cbrt(-27.0), -3, T20);
    near("sinh", sinh(1.0), 1.175201193643801456882382, T19);
    near("floor", floor(-2.5) + ceil(-2.5) + round(2.5) + trunc(-7.9), -3 - 2 + 3 - 7, 0);
    near("fmod", fmod(7.5, 2), 1.5, T20);
    if (log2(8.0) != 3 || log10(1000.0) != 3) { printf("FAIL log2/log10 exact\n"); bad++; }
#ifdef __trivm__
    if (third * 3 != 1) { printf("FAIL 1/3 is exact in ternary\n"); bad++; }
    if (0.1 + 0.2 == 0.3) printf("0.1+0.2 == 0.3\n"); else printf("0.1+0.2 != 0.3\n");
    sprintf(buf, "%.25f", third);
    text("third", buf, "0.3333333333333333333333333");
#else
    if (0.5 + 0.25 != 0.75) { printf("FAIL 1/2 + 1/4 is exact in binary\n"); bad++; }
    if (0.1 + 0.2 == 0.3) printf("0.1+0.2 == 0.3\n"); else printf("0.1+0.2 != 0.3\n");
    sprintf(buf, "%.25f", third);
    text("third", buf, "0.3333333333333333148296163");
    sprintf(buf, "%a %.3a %g %g", 1.0, M_PI, -0.0, 5e-324);
    text("hex", buf, "0x1p+0 0x1.922p+1 -0 4.94066e-324");
    if (strtod("0x1.8p1", 0) != 3 || signbit(-0.0) == 0 || fpclassify(1e-310) != FP_SUBNORMAL) {
        printf("FAIL hex input, signbit or fpclassify\n");
        bad++;
    }
#endif
    sprintf(buf, "%g %g %e %.3f %G", 0.0001, 1e6, 12345.678, -2.0006, 1e-10);
    text("formats", buf, "0.0001 1e+06 1.234568e+04 -2.001 1E-10");
    sprintf(buf, "[%10.3f|%-9.2e|%+g|%08.2f]", M_PI, 12345.678, 0.5, -2.5);
    text("flags", buf, "[     3.142|1.23e+04 |+0.5|-0002.50]");
    sprintf(buf, "%f %f %g", HUGE_VAL, -HUGE_VAL, NAN);
    text("special", buf, "inf -inf nan");
    sprintf(buf, "%.22g", DBL_MAX);
    if (strtod(buf, 0) != DBL_MAX) { printf("FAIL DBL_MAX round trip\n"); bad++; }
    sprintf(buf, "%.23g", M_E);
    if (strtod(buf, 0) != M_E) { printf("FAIL e round trip: %s\n", buf); bad++; }
    float f = strtof("0.1", 0);
    if (f != 0.1f) { printf("FAIL strtof\n"); bad++; }
    printf("FLT_RADIX=%d DBL_DIG=%d eps=%g\n", FLT_RADIX, DBL_DIG, DBL_EPSILON);
    printf(bad ? "fptest FAILED\n" : "fptest ok\n");
    return bad != 0;
}
