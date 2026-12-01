/* biotest - binary stdio: trytes of every value, -1 included (which
 * getc cannot tell from EOF), written with putc and read back with
 * fread across buffer boundaries. */
#include <stdio.h>

/* -1 at every BUFSIZ boundary, where fread refills through fgetc */
static long want(long i) { return i % BUFSIZ == 0 ? -1 : i % 7 - 3; }

int main(void)
{
    FILE *f = fopen("/tmp/bio", "w");
    long n = 0, bad = 0;
    char out[6000];
    for (long i = 0; i < 6000; i++) out[i] = (char)want(i);
    if (fwrite(out, 1, 3000, f) != 3000) bad++;               /* -1 at a buffer flush */
    for (long i = 3000; i < 6000; i++) putc(out[i], f);
    fclose(f);
    f = fopen("/tmp/bio", "r");
    char buf[100];
    long k;
    while ((k = (long)fread(buf, 1, sizeof buf, f)) > 0)
        for (long i = 0; i < k; i++, n++) if (buf[i] != want(n)) bad++;
    fclose(f);
    if (n == 6000 && !bad) printf("biotest ok\n");
    else printf("biotest FAIL n=%ld bad=%ld\n", n, bad);
    return 0;
}
