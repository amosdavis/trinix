/* gcm.c - GHASH for AES-GCM (NIST SP 800-38D), with Shoup's 4-bit
 * tables. A 128-bit value is four 32-bit words in longs, the first the
 * most significant (the block's first four bytes); the bits are only
 * shifted by constants, so trc divides, and XOR is its one helper call
 * per word. */
#include "tlsint.h"

/* the reduction of the four bits shifted out, for the top 16 bits */
static const long last4[16] = {
    0x0000, 0x1c20, 0x3840, 0x2460, 0x7080, 0x6ca0, 0x48c0, 0x54e0,
    0xe100, 0xfd20, 0xd940, 0xc560, 0x9180, 0x8da0, 0xa9c0, 0xb5e0
};

static void load(long *w, const unsigned char *p)
{
    int i;
    for (i = 0; i < 4; i++)
        w[i] = (((long)p[4 * i] * 256 + p[4 * i + 1]) * 256 + p[4 * i + 2]) * 256 + p[4 * i + 3];
}

/* h[n] = H times the polynomial of the four bits of n (bit 8 first) */
void ghash_init(struct ghash *g, const unsigned char *h)
{
    long v[4];
    int i, j, k;
    load(v, h);
    for (k = 0; k < 4; k++) { g->h[0][k] = 0; g->h[8][k] = v[k]; }
    for (i = 4; i > 0; i /= 2) {
        long t = v[3] % 2 ? 0xe1000000L : 0;
        v[3] = v[3] / 2 + v[2] % 2 * 2147483648L;
        v[2] = v[2] / 2 + v[1] % 2 * 2147483648L;
        v[1] = v[1] / 2 + v[0] % 2 * 2147483648L;
        v[0] = v[0] / 2 ^ t;
        for (k = 0; k < 4; k++) g->h[i][k] = v[k];
    }
    for (i = 2; i <= 8; i *= 2)
        for (j = 1; j < i; j++)
            for (k = 0; k < 4; k++) g->h[i + j][k] = g->h[i][k] ^ g->h[j][k];
}

/* z = z * x^4 + t */
static void step(long *z, const long *t)
{
    long rem = z[3] % 16;
    z[3] = (z[3] / 16 + z[2] % 16 * 268435456L) ^ t[3];
    z[2] = (z[2] / 16 + z[1] % 16 * 268435456L) ^ t[2];
    z[1] = (z[1] / 16 + z[0] % 16 * 268435456L) ^ t[1];
    z[0] = z[0] / 16 ^ last4[rem] * 65536 ^ t[0];
}

/* y = y * H */
static void mult(struct ghash *g, long *y)
{
    static const long sh[4] = { 16777216L, 65536L, 256L, 1L };
    long z[4], x[16];
    int i, k;
    for (i = 0; i < 16; i++) x[i] = y[i / 4] / sh[i % 4] % 256;
    for (k = 0; k < 4; k++) z[k] = g->h[x[15] % 16][k];
    for (i = 15; i >= 0; i--) {
        if (i != 15) step(z, g->h[x[i] % 16]);
        step(z, g->h[x[i] / 16]);
    }
    for (k = 0; k < 4; k++) y[k] = z[k];
}

/* y = GHASH over p (n bytes, the last block padded with zeros) */
void ghash_add(struct ghash *g, long *y, const unsigned char *p, long n)
{
    unsigned char b[16];
    long w[4], off;
    int k;
    for (off = 0; off < n; off += 16) {
        if (n - off < 16) {
            memset(b, 0, 16);
            memcpy(b, p + off, n - off);
            load(w, b);
        } else load(w, p + off);
        for (k = 0; k < 4; k++) y[k] ^= w[k];
        mult(g, y);
    }
}

/* the tag: GHASH of the lengths in bits, XOR E(K, J0) */
void ghash_tag(struct ghash *g, long *y, long alen, long clen, const unsigned char *ej0, unsigned char *tag)
{
    long a = alen * 8, c = clen * 8;
    int i;
    y[0] ^= a / 4294967296L;
    y[1] ^= a % 4294967296L;
    y[2] ^= c / 4294967296L;
    y[3] ^= c % 4294967296L;
    mult(g, y);
    for (i = 0; i < 16; i++)
        tag[i] = (unsigned char)((y[i / 4] / (i % 4 == 0 ? 16777216L : i % 4 == 1 ? 65536L : i % 4 == 2 ? 256L : 1L) % 256) ^ ej0[i]);
}
