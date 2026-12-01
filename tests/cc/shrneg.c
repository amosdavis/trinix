/* shrneg.c - >> of a negative int is floor division by a power of two
 * (an arithmetic shift, as every compiler trinix's ports meet does it;
 * SQLite's float conversions count on it) */
#include "t.h"
int main(void)
{
    int a = -5, p = -20;
    long long b = -5;
    pnum(a >> 1);
    pnum((p * 108853) >> 15);
    pnum((p * 78913) >> 18);
    pnum((int)(b >> 1));
    pnum(-1 >> 3);
    return 0;
}
