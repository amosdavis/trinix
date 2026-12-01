/* t.h - shared by compiler tests; builds with host cc and with trc. */
#if defined(__trivm__) || defined(__TRC__)
int putchar(int c);
void exit(int code);
#else
#include <stdio.h>
#include <stdlib.h>
#endif

static void pstr(char *s) { while (*s) putchar(*s++); }

static void pnum(long n)
{
    char buf[30];
    int i = 0;
    if (n < 0) { putchar('-'); n = -n; }
    do { buf[i++] = '0' + n % 10; n /= 10; } while (n);
    while (i > 0) putchar(buf[--i]);
}

static void show(char *label, long v) { pstr(label); putchar('='); pnum(v); putchar('\n'); }
