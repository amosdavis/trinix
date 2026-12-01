/* test_tri.c - codec and trit-op sanity tests. */
#include "tri.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>

static int fails;

#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main(void)
{
    tri_init();

    /* codec roundtrip across the range */
    int64_t vals[] = {0, 1, -1, 2, -2, 41, -41, 9841, -9841,
                      TRI_MAX, TRI_MIN, 1234567890123, -1234567890123};
    for (unsigned i = 0; i < sizeof(vals)/sizeof(*vals); i++)
        CHECK(tri_decode(tri_encode(vals[i])) == vals[i]);

    /* overflow wraps mod 3^27 into balanced range */
    CHECK(tri_decode(tri_encode(TRI_MAX + 1)) == TRI_MIN);

    /* tritwise ops vs scalar reference */
    bct a = tri_encode(1234567), b = tri_encode(-7654321);
    for (int i = 0; i < 27; i++) {
        trit ta = tri_get(a, i), tb = tri_get(b, i);
        trit tmin = ta < tb ? ta : tb, tmax = ta > tb ? ta : tb;
        CHECK(tri_get(tri_min(a,b), i) == tmin);
        CHECK(tri_get(tri_max(a,b), i) == tmax);
        CHECK(tri_get(tri_not(a), i) == (trit)-ta);
    }

    /* shift = multiply by 3^n */
    bct x = tri_encode(5);
    CHECK(tri_decode(tri_shift(x, 2)) == 45);
    CHECK(tri_decode(tri_shift(tri_encode(45), -2)) == 5);
    CHECK(tri_decode(tri_shift(tri_encode(46), -2)) == 5); /* trunc = round */

    /* fields */
    bct w = tri_setfield(0, 0, 5, -13);
    CHECK(tri_field(w, 0, 5) == -13);
    CHECK(tri_field(tri_setfield(0, 10, 6, 100), 10, 6) == 100);

    /* arithmetic through words */
    bct s = tri_add(tri_encode(1000), tri_encode(-334));
    CHECK(tri_decode(s) == 666);
    bct m = tri_mul(tri_encode(-7), tri_encode(93));
    CHECK(tri_decode(m) == -651);

    /* string form */
    char buf[40];
    tri_str(tri_encode(1), buf);
    CHECK(strcmp(buf, "00000000000000000000000000+") == 0);
    tri_str(tri_encode(-1), buf);
    CHECK(buf[26] == '-');

    printf("%s (%d failures)\n", fails ? "FAILED" : "OK", fails);
    return fails != 0;
}
