/* genrandom.c - trinix: dropbear's random source for the crypto port.
 *
 * curve25519.c (ed25519 keys) calls genrandom(), which dropbear's
 * dbrandom.c provides. Until dropbear itself is ported this one does:
 * libtomcrypt's ChaCha20 PRNG, seeded with 256 bits from /dev/urandom
 * (rng_get_bytes) on first use and reseeded every 64 KB. A program
 * that has its own genrandom() (dropbear) links that one instead.
 *
 * Also a random source for libtommath (mp_rand), which dropbear sets
 * in its own startup: trinix_mp_rand_source. */
#include "tomcrypt.h"
#include "tommath.h"
#include <fcntl.h>
#include <time.h>
#include <unistd.h>

void genrandom(unsigned char *buf, unsigned int len);
mp_err trinix_mp_rand_source(void *out, size_t size);

static prng_state prng;
static long ready, since;

/* trinix's /dev/urandom is a clock-seeded LCG in the kernel (dev.c), not
 * a cryptographic source: see TRINIX.md. The time, the process id and
 * the machine's instruction counter go in as well; that is little
 * entropy too, but it does not depend on the LCG's 31-bit state. */
static void extra(unsigned char *e, int n)
{
    long v[4];
    int i, k = 0;
    char buf[256];
    int fd;
    long r;
    v[0] = (long)time(NULL);
    v[1] = (long)getpid();
    v[2] = (long)clock();
    v[3] = 0;
    fd = open("/proc/cpuinfo", O_RDONLY);
    if (fd >= 0) {
        while ((r = read(fd, buf, sizeof buf)) > 0)
            for (i = 0; i < r; i++) v[3] = (v[3] * 31 + buf[i]) % 1099511627776L;
        close(fd);
    }
    for (i = 0; i < n; i++) e[i] = 0;
    for (i = 0; i < 4; i++) {
        long x = v[i] < 0 ? -v[i] : v[i];
        int j;
        for (j = 0; j < 5; j++) { e[k++ % n] ^= (unsigned char)(x % 256); x /= 256; }
    }
}

static void seed(void)
{
    unsigned char e[32];
    if (rng_get_bytes(e, sizeof e, NULL) != sizeof e) {
        fprintf(stderr, "genrandom: cannot read /dev/urandom\n");
        exit(1);
    }
    if (!ready) chacha20_prng_start(&prng);
    chacha20_prng_add_entropy(e, sizeof e, &prng);
    extra(e, sizeof e);
    chacha20_prng_add_entropy(e, sizeof e, &prng);
    chacha20_prng_ready(&prng);
    zeromem(e, sizeof e);
    ready = 1;
    since = 0;
}

void genrandom(unsigned char *buf, unsigned int len)
{
    while (len > 0) {
        unsigned int k = len < 4096 ? len : 4096;
        if (!ready || since >= 65536) seed();
        if (chacha20_prng_read(buf, k, &prng) != k) {
            fprintf(stderr, "genrandom: PRNG failed\n");
            exit(1);
        }
        since += k;
        buf += k;
        len -= k;
    }
}

/* mp_rand fills digit memory: a digit is a word of three trytes, each
 * gets a random byte and mp_rand keeps the low 16 bits of the word */
mp_err trinix_mp_rand_source(void *out, size_t size)
{
    genrandom(out, (unsigned int)size);
    return MP_OKAY;
}
