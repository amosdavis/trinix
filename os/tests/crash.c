/* crash null|text|div|priv - misbehave on purpose (kernel must survive) */
#include <stdio.h>
#include <string.h>
int zero;
int main(int argc, char **argv)
{
    char *what = argc > 1 ? argv[1] : "null";
    printf("crash: %s\n", what);
    fflush(stdout);
    if (!strcmp(what, "null")) return *(int *)0;
    if (!strcmp(what, "text")) { *(int *)main = 0; return 0; }
    if (!strcmp(what, "div")) return 10 / zero;
    if (!strcmp(what, "priv")) return *(int *)-1;
    if (!strcmp(what, "stack")) { char big[200000]; big[0] = 1; return big[0] - 1; }
    return 0;
}
