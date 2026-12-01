/* scantest - sscanf against what C99 says it returns; prints
 * "scantest ok" or each case that differs */
#include <stdio.h>
#include <string.h>

static int bad;

static void check(char *what, long got, long want)
{
    if (got != want) { printf("scantest: %s: got %ld, want %ld\n", what, got, want); bad = 1; }
}

static void checks(char *what, char *got, char *want)
{
    if (strcmp(got, want)) { printf("scantest: %s: got '%s', want '%s'\n", what, got, want); bad = 1; }
}

int main(void)
{
    long a = 0, b = 0, c = 0;
    char s[32], t[32], u[8];
    long long big = 0;
    double d = 0;
    float f = 0;
    int n = 0;

    check("count", sscanf("12 34", "%ld %ld", &a, &b), 2);
    check("a", a, 12); check("b", b, 34);
    check("width int", sscanf("123456", "%3ld%ld", &a, &b), 2);
    check("a3", a, 123); check("b3", b, 456);
    check("width str", sscanf("hello world", "%3s%s", s, t), 2);
    checks("s3", s, "hel"); checks("t", t, "lo");
    check("%31s", sscanf("abcdefghijklmnopqrstuvwxyz0123456789", "%31s", s), 1);
    check("len31", (long)strlen(s), 31);
    check("hex", sscanf("0x1F ff", "%lx %lx", &a, &b), 2);
    check("0x1F", a, 31); check("ff", b, 255);
    check("%i", sscanf("0x10 010 10", "%li %li %li", &a, &b, &c), 3);
    check("i16", a, 16); check("i8", b, 8); check("i10", c, 10);
    check("neg", sscanf("-42", "%ld", &a), 1); check("-42", a, -42);
    check("suppress", sscanf("1 2 3", "%*d %ld %ld", &a, &b), 2);
    check("s2", a, 2); check("s3", b, 3);
    check("set", sscanf("key=value;rest", "%[^=]=%[^;]", s, t), 2);
    checks("key", s, "key"); checks("value", t, "value");
    check("set range", sscanf("abc123", "%[a-z]%ld", s, &a), 2);
    checks("abc", s, "abc"); check("123", a, 123);
    check("chars", sscanf("xyz", "%2c", u), 1);
    check("c0", u[0], 'x'); check("c1", u[1], 'y');
    check("%n", sscanf("abc  def", "%s %n", s, &n), 1); check("n", n, 5);
    check("literal", sscanf("[7]", "[%ld]", &a), 1); check("7", a, 7);
    check("percent", sscanf("50%", "%ld%%", &a), 1);
    check("mismatch", sscanf("abc", "%ld", &a), 0);
    check("empty", sscanf("", "%ld", &a), EOF);
    check("spaces only", sscanf("   ", "%s", s), EOF);
    check("ll", sscanf("123456789012345", "%lld", &big), 1);
    check("big", (long)(big / 1000000), 123456789);
    check("double", sscanf("3.25e2", "%lf", &d), 1); check("325", (long)d, 325);
    check("float", sscanf("-1.5", "%f", &f), 1); check("-15", (long)(f * 10), -15);
    check("modules line", sscanf("inet4 45927 1141614", "%15s %ld %ld", s, &a, &b), 3);
    checks("modname", s, "inet4"); check("size", a, 45927);
#ifdef __trivm__
    check("code point", sscanf("\x43f\x440\x438 x", "%s", s), 1);   /* a char is a code point */
    check("cp0", s[0], 0x43f);
#endif
    if (!bad) printf("scantest ok\n");
    return bad;
}
