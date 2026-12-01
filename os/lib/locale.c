/* locale.c - setlocale and localeconv for the one locale, "C"
 * (<locale.h>), in their own object so a program may bring its own. */
#include <string.h>
#include <locale.h>

char *setlocale(int category, char *locale)
{
    if (category < LC_CTYPE || category > LC_ALL) return NULL;
    if (!locale || !*locale || !strcmp(locale, "C") || !strcmp(locale, "POSIX")) return "C";
    return NULL;                               /* no other locale exists */
}

struct lconv *localeconv(void)
{
    static struct lconv c = { ".", "", "", "", "", "", "", "", "", "",
                              127, 127, 127, 127, 127, 127, 127, 127 };
    return &c;
}
