/* tbytes [-d] [FILE] - the byte view of a tryte file (<tbytes.h>), as a
 * filter: encode trytes to bytes, or with -d decode bytes back to
 * trytes. The encoding takes any tryte, so a file survives a trip
 * through anything that carries bytes (sockets, a binary machine):
 *     tbytes < /bin/sh | nc host 7777     nc -l 7777 | tbytes -d > sh */
#include <stdio.h>
#include <string.h>
#include <tbytes.h>

int main(int argc, char **argv)
{
    int dec = argc > 1 && !strcmp(argv[1], "-d");
    char *path = argc > 1 + dec ? argv[1 + dec] : 0;
    FILE *in = path ? fopen(path, "rb") : stdin;
    unsigned char buf[2187];
    struct tbstate s;
    long n;
    if (!in) { perror(path); return 1; }
    memset(&s, 0, sizeof s);
    if (dec) {
        while ((n = (long)fread(buf, 1, sizeof buf, in)) > 0)
            if (tb_write(stdout, buf, n, &s) < 0) { perror("tbytes"); return 1; }
        tb_flush(stdout, &s);
    } else {
        while ((n = tb_read(in, buf, sizeof buf, &s)) > 0)
            if ((long)fwrite(buf, 1, n, stdout) != n) { perror("tbytes"); return 1; }
    }
    return fflush(stdout) == 0 ? 0 : 1;
}
