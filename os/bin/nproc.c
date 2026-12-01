/* nproc - how many processors (harts) the system runs on */
#include <stdio.h>
#include <string.h>

int main(void)
{
    FILE *f = fopen("/proc/cpuinfo", "r");
    char line[256];
    int n = 0;
    if (!f) { printf("1\n"); return 0; }
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "processor", 9)) n++;
    fclose(f);
    printf("%d\n", n ? n : 1);
    return 0;
}
