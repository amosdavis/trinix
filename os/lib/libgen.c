/* libgen.c - basename and dirname, in their own object so a program
 * may define its own basename (the linker pulls this one only when it
 * is still undefined). */
#include <string.h>
#include <libgen.h>

char *basename(char *p)
{
    static char dot[2] = ".";
    if (!p || !*p) return dot;
    long n = (long)strlen(p);
    while (n > 1 && p[n - 1] == '/') p[--n] = 0;
    char *s = strrchr(p, '/');
    return s && s[1] ? s + 1 : p;
}

char *dirname(char *p)
{
    static char dot[2] = ".";
    if (!p || !*p) return dot;
    long n = (long)strlen(p);
    while (n > 1 && p[n - 1] == '/') p[--n] = 0;
    char *s = strrchr(p, '/');
    if (!s) return dot;
    while (s > p && *s == '/') s--;
    s[1] = 0;
    return p;
}

