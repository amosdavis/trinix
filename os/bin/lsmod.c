/* lsmod - the loaded kernel modules (/proc/modules) */
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    FILE *f = fopen("/proc/modules", "r");
    char name[32], line[128];
    long size, base;
    if (!f) { perror("/proc/modules"); return 1; }
    printf("Module           Size  Address\n");
    while (fgets(line, sizeof line, f)) {
        char *p = line, *e;
        int k = 0;
        while (*p && *p != ' ' && k < 31) name[k++] = *p++;
        name[k] = 0;
        size = strtol(p, &e, 10);
        base = strtol(e, &p, 10);
        if (k && p != e) printf("%-12s %8ld  %ld\n", name, size, base);
    }
    fclose(f);
    return 0;
}
