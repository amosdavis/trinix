/* runlevel - print the current runlevel (init sets kernel.runlevel) */
#include <stdio.h>
int main(void)
{
    char v[8];
    FILE *f = fopen("/proc/sys/kernel/runlevel", "r");
    if (!f || !fgets(v, sizeof v, f)) { fprintf(stderr, "runlevel: unknown\n"); return 1; }
    printf("N %s", v);
    return 0;
}
