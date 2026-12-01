/* fortune [N] - a saying from /pkg/share/fortune/sayings, the Nth
 * (counting from 1) or one chosen at random: a package with a program
 * and a data file (pkg/recipes/fortune.recipe). Sayings are separated
 * by lines holding a single '%'. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SAYINGS "/pkg/share/fortune/sayings"

int main(int argc, char **argv)
{
    FILE *f = fopen(SAYINGS, "r");
    char line[512];
    long n = 0, want, k = 1;
    if (!f) { perror(SAYINGS); return 1; }
    while (fgets(line, sizeof line, f)) if (!strcmp(line, "%\n")) n++;
    n++;
    if (argc > 1) want = atol(argv[1]);
    else { srand((unsigned)time(0) ^ (unsigned)getpid()); want = rand() % n + 1; }
    if (want < 1 || want > n) { fprintf(stderr, "fortune: %ld sayings\n", n); return 2; }
    rewind(f);
    while (fgets(line, sizeof line, f)) {
        if (!strcmp(line, "%\n")) { k++; continue; }
        if (k == want) fputs(line, stdout);
    }
    fclose(f);
    return 0;
}
