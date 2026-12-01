/* sqlitec.c - C that SQLite's amalgamation needs (ports/sqlite):
 * tentative definitions defined later with an initializer, offsetof in
 * a constant expression (an array size), 64-bit constants (UINT64_C)
 * in static data, and assert switched off by NDEBUG. */
#define NDEBUG 1
#include "t.h"
#include <stddef.h>
#include <stdint.h>
#include <assert.h>

struct key { int n; char tag[5]; long long big; char *p[2]; };

unsigned trace;                 /* tentative ... */
unsigned trace = 0x2a;          /* ... then defined */
int zeroed;                     /* tentative only: zero */
int twice;
int twice;

static char space[offsetof(struct key, big)];
static char space2[offsetof(struct key, p) + 2 * sizeof(char *)];

static const uint64_t pow10[] = {
    UINT64_C(0xba43b74000000000), UINT64_C(0x8ac7230489e80000), UINT64_C(1), UINT64_C(0xffffffffffffffff),
};
static const int64_t neg = INT64_C(-9223372036854775807) - 1;

static void phex(uint64_t v)
{
    char d[17];
    for (int i = 15; i >= 0; i--) { d[i] = "0123456789abcdef"[v % 16]; v /= 16; }
    d[16] = 0;
    pstr(d);
    putchar('\n');
}

int main(void)
{
    int calls = 0;
    assert(calls++ == 99);      /* NDEBUG: neither evaluated nor fatal */
    pnum(calls);
    pnum(trace);
    pnum(zeroed + twice);
    pnum(sizeof space == offsetof(struct key, big));
    pnum(sizeof space2 == offsetof(struct key, p) + 2 * sizeof(char *));
    for (int i = 0; i < 4; i++) phex(pow10[i]);
    phex((uint64_t)neg);
    return 0;
}
