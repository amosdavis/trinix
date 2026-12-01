/* crypttest KEY SETTING - print crypt(KEY, SETTING) and the instructions
 * it took (tests/ssh/run.sh compares it with tests/lib/sha512crypt.py) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pwd.h>

/* the machine's user-mode instruction counter, in thousands, as
 * /proc/cpuinfo shows it ("... (N k user)") */
static long instret(void)
{
    char buf[2048], *p;
    long n = 0;
    FILE *f = fopen("/proc/cpuinfo", "r");
    if (!f) return 0;
    n = (long)fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    p = strstr(buf, "k user)");
    if (!p) return 0;
    while (p > buf && p[-1] >= '0' && p[-1] <= '9') p--;
    return atol(p);
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: crypttest KEY SETTING\n"); return 2; }
    long t0 = instret();
    char *h = crypt(argv[1], argv[2]);
    long t1 = instret();
    printf("%s\n", h ? h : "(null)");
    if (t1 > t0) printf("crypttest: %ld million instructions\n", (t1 - t0) / 1000);
    return h ? 0 : 1;
}
