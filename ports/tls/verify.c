/* verify.c - the server's certificate chain (RFC 5280 path validation,
 * reduced; TRINIX.md says what is checked): trust anchors from PEM
 * files, signatures (RSA PKCS#1 v1.5 and PSS, ECDSA P-256/P-384,
 * Ed25519), names (RFC 6125), dates. The error codes and messages are
 * OpenSSL's, which CPython shows as verify_code and verify_message. */
#include "tlsint.h"
#include "tommath.h"
#include "curve25519.h"
#include <stdio.h>

/* ---- trust anchors ---- */

struct tls_ca *tls_ca_new(void)
{
    struct tls_ca *ca = malloc(sizeof *ca);
    if (ca) memset(ca, 0, sizeof *ca);
    return ca;
}

long tls_ca_count(struct tls_ca *ca) { return ca->n; }

void tls_ca_free(struct tls_ca *ca)
{
    if (!ca) return;
    for (long i = 0; i < ca->n; i++) free((void *)ca->c[i].der);
    free(ca->c);
    free(ca);
}

static int b64val(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* base64 to bytes, white space skipped; the length */
static long b64(const char *s, const char *e, unsigned char *out)
{
    long n = 0, acc = 0, bits = 0;
    for (; s < e; s++) {
        int v = b64val(*s);
        if (*s == '=') break;
        if (v < 0) continue;
        acc = acc * 64 + v;
        bits += 6;
        if (bits >= 8) {
            long p = bits == 8 ? 1 : bits == 10 ? 4 : bits == 12 ? 16 : 64;
            out[n++] = (unsigned char)(acc / p);
            acc %= p;
            bits -= 8;
        }
    }
    return n;
}

/* the certificates of a PEM file */
long tls_ca_load(struct tls_ca *ca, const char *path)
{
    static const char *begin = "-----BEGIN CERTIFICATE-----", *end = "-----END CERTIFICATE-----";
    FILE *f = fopen(path, "r");
    long cap = 65536, n = 0, added = 0, r;
    char *s, *p, *q;
    if (!f) return -1;
    s = malloc(cap + 1);
    while (s && (r = (long)fread(s + n, 1, cap - n, f)) > 0) {
        n += r;
        if (n == cap) {
            char *t = malloc(cap * 2 + 1);
            if (t) memcpy(t, s, n);
            free(s);
            s = t;
            cap *= 2;
        }
    }
    fclose(f);
    if (!s) return -1;
    s[n] = 0;
    for (p = strstr(s, begin); p; p = strstr(q, begin)) {
        unsigned char *der;
        p += strlen(begin);
        q = strstr(p, end);
        if (!q) break;
        der = malloc((q - p) * 3 / 4 + 3);
        if (!der) break;
        if (ca->n == ca->cap) {
            long c2 = ca->cap ? ca->cap * 2 : 64;
            struct x509 *nc = malloc(c2 * sizeof(struct x509));
            if (!nc) break;
            if (ca->n) memcpy(nc, ca->c, ca->n * sizeof(struct x509));
            free(ca->c);
            ca->c = nc;
            ca->cap = c2;
        }
        if (!x509_parse(&ca->c[ca->n], der, b64(p, q, der))) { ca->n++; added++; }
        else free(der);
    }
    free(s);
    return added;
}

/* ---- signatures ---- */

static int hash_by(int bits, unsigned char *h, const unsigned char *m, long n)
{
    unsigned long hl = 64;
    int idx = find_hash(bits == 256 ? "sha256" : bits == 384 ? "sha384" : "sha512");
    if (idx < 0 || hash_memory(idx, m, n, h, &hl) != CRYPT_OK) return -1;
    return (int)hl;
}

/* RSA key: n and e of SEQUENCE { INTEGER, INTEGER } */
static int rsakey(struct x509 *k, mp_int *n, mp_int *e)
{
    const unsigned char *p = k->key, *end = k->key + k->keylen;
    long len[2], i;
    const unsigned char *v[2];
    if (end - p < 2 || *p != 0x30) return -1;
    p += p[1] >= 128 ? 2 + p[1] - 128 : 2;
    for (i = 0; i < 2; i++) {
        long l, b;
        if (end - p < 2 || *p != 2) return -1;
        l = p[1];
        p += 2;
        if (l >= 128) {
            for (b = l - 128, l = 0; b > 0; b--) l = l * 256 + *p++;
        }
        if (l > end - p) return -1;
        v[i] = p;
        len[i] = l;
        p += l;
    }
    if (mp_from_ubin(n, v[0], (size_t)len[0]) != MP_OKAY || mp_from_ubin(e, v[1], (size_t)len[1]) != MP_OKAY) return -1;
    return 0;
}

long tls_rsa_bits(struct x509 *k)
{
    mp_int n, e;
    long b = 0;
    if (mp_init_multi(&n, &e, NULL) != MP_OKAY) return 0;
    if (!rsakey(k, &n, &e)) b = mp_count_bits(&n);
    mp_clear_multi(&n, &e, NULL);
    return b;
}

/* MGF1 with hash bits over seed: n bytes XORed into out */
static void mgf1(int bits, const unsigned char *seed, int hl, unsigned char *out, long n)
{
    unsigned char buf[68], h[64];
    long c, i, off = 0;
    memcpy(buf, seed, hl);
    for (c = 0; off < n; c++) {
        tls_put16(buf + hl, c / 65536);
        tls_put16(buf + hl + 2, c % 65536);
        hash_by(bits, h, buf, hl + 4);
        for (i = 0; i < hl && off < n; i++, off++) out[off] = (unsigned char)(out[off] ^ h[i]);
    }
}

/* RSASSA-PKCS1-v1_5 (pss 0) or RSASSA-PSS with salt = hash length */
static int rsa_verify(struct x509 *k, int bits, int pss, const unsigned char *m, long mlen, const unsigned char *sig, long slen)
{
    static const char *info[3] = { "3031300d060960864801650304020105000420", "3041300d060960864801650304020205000430",
                                   "3051300d060960864801650304020305000440" };
    mp_int n, e, s, r;
    unsigned char h[64], em[1024], want[1024];
    long modbits, kl, i, ok = 0;
    int hl = hash_by(bits, h, m, mlen);
    size_t w;
    if (hl < 0 || mp_init_multi(&n, &e, &s, &r, NULL) != MP_OKAY) return 0;
    if (rsakey(k, &n, &e)) goto out;
    modbits = mp_count_bits(&n);
    kl = (modbits + 7) / 8;
    if (slen != kl || kl > 1024 || kl < 64) goto out;
    mp_from_ubin(&s, sig, (size_t)slen);
    if (mp_cmp(&s, &n) != MP_LT || mp_exptmod(&s, &e, &n, &r) != MP_OKAY) goto out;
    memset(em, 0, kl);
    if ((long)mp_ubin_size(&r) > kl) goto out;
    mp_to_ubin(&r, em + kl - mp_ubin_size(&r), kl, &w);
    if (!pss) {
        const char *x = info[bits == 256 ? 0 : bits == 384 ? 1 : 2];
        long il = strlen(x) / 2;
        want[0] = 0;
        want[1] = 1;
        for (i = 2; i < kl - hl - il - 1; i++) want[i] = 0xff;
        want[i++] = 0;
        for (long j = 0; j < il; j++) {
            int a = x[2 * j] <= '9' ? x[2 * j] - '0' : x[2 * j] - 'a' + 10, b = x[2 * j + 1] <= '9' ? x[2 * j + 1] - '0' : x[2 * j + 1] - 'a' + 10;
            want[i++] = (unsigned char)(a * 16 + b);
        }
        memcpy(want + i, h, hl);
        ok = !memcmp(em, want, kl);
    } else {
        long embits = modbits - 1, emlen = (embits + 7) / 8, zbits = 8 * emlen - embits, dbl = emlen - hl - 1, p2 = 256;
        unsigned char *E = em + kl - emlen, mp[8 + 64 + 64], h2[64];
        for (i = 0; i < zbits; i++) p2 /= 2;
        if (kl > emlen && em[0]) goto out;
        if (E[emlen - 1] != 0xbc || E[0] >= p2 || dbl < hl + 1) goto out;
        mgf1(bits, E + dbl, hl, E, dbl);                /* DB, in place */
        E[0] = (unsigned char)(E[0] % p2);
        for (i = 0; i < dbl - hl - 1; i++) if (E[i]) goto out;
        if (E[dbl - hl - 1] != 1) goto out;
        memset(mp, 0, 8);
        memcpy(mp + 8, h, hl);
        memcpy(mp + 8 + hl, E + dbl - hl, hl);
        hash_by(bits, h2, mp, 8 + 2 * hl);
        ok = !memcmp(h2, E + dbl, hl);
    }
out:
    mp_clear_multi(&n, &e, &s, &r, NULL);
    return ok;
}

/* an INTEGER of a DER SEQUENCE { r, s } into an ltc number */
static const unsigned char *dint(const unsigned char *p, const unsigned char *e, void *v)
{
    long l;
    if (!p || e - p < 2 || p[0] != 2 || p[1] >= 128 || p[1] > e - p - 2) return 0;
    l = p[1];
    ltc_mp.unsigned_read(v, (unsigned char *)p + 2, l);
    return p + 2 + l;
}

/* ECDSA (dropbear's ecdsa.c verification over ltc_ecc_mul2add) */
static int ecdsa_verify(struct x509 *k, int bits, const unsigned char *m, long mlen, const unsigned char *sig, long slen)
{
    unsigned char h[64];
    int hl = hash_by(bits, h, m, mlen), ok = 0;
    ecc_key key;
    ecc_point *mG, *mQ;
    void *r, *s, *v, *w, *u1, *u2, *e, *p, *mod;
    const unsigned char *q;
    if (hl < 0 || slen < 8 || sig[0] != 0x30 || sig[1] >= 128 || sig[1] != slen - 2) return 0;
    if (ecc_ansi_x963_import(k->key, k->keylen, &key) != CRYPT_OK) return 0;
    if (key.dp->size != (k->keytype == K_P256 ? 32 : 48)) { ecc_free(&key); return 0; }
    if (hl > key.dp->size) hl = key.dp->size;    /* the leftmost bits of the hash */
    mG = ltc_ecc_new_point();
    mQ = ltc_ecc_new_point();
    if (ltc_init_multi(&r, &s, &v, &w, &u1, &u2, &e, &p, &mod, NULL) != CRYPT_OK) goto done;
    q = dint(sig + 2, sig + slen, r);
    q = dint(q, sig + slen, s);
    if (!q || q != sig + slen) goto out;
    ltc_mp.unsigned_read(e, h, hl);
    ltc_mp.read_radix(p, (char *)key.dp->order, 16);
    ltc_mp.read_radix(mod, (char *)key.dp->prime, 16);
    if (ltc_mp.compare_d(r, 0) == LTC_MP_EQ || ltc_mp.compare_d(s, 0) == LTC_MP_EQ ||
        ltc_mp.compare(r, p) != LTC_MP_LT || ltc_mp.compare(s, p) != LTC_MP_LT) goto out;
    ltc_mp.invmod(s, p, w);
    ltc_mp.mulmod(e, w, p, u1);
    ltc_mp.mulmod(r, w, p, u2);
    ltc_mp.read_radix(mG->x, (char *)key.dp->Gx, 16);
    ltc_mp.read_radix(mG->y, (char *)key.dp->Gy, 16);
    ltc_mp.set_int(mG->z, 1);
    ltc_mp.copy(key.pubkey.x, mQ->x);
    ltc_mp.copy(key.pubkey.y, mQ->y);
    ltc_mp.copy(key.pubkey.z, mQ->z);
    if (ltc_ecc_mul2add(mG, u1, mQ, u2, mG, mod) != CRYPT_OK) goto out;
    ltc_mp.mpdiv(mG->x, p, NULL, v);
    ok = ltc_mp.compare(v, r) == LTC_MP_EQ;
out:
    ltc_deinit_multi(r, s, v, w, u1, u2, e, p, mod, NULL);
done:
    ltc_ecc_del_point(mG);
    ltc_ecc_del_point(mQ);
    ecc_free(&key);
    return ok;
}

/* does key's owner sign msg with sig? alg: a certificate's S_*; or
 * scheme: a TLS 1.3 SignatureScheme (CertificateVerify) */
int sig_verify(struct x509 *key, int alg, int scheme, const unsigned char *msg, long mlen,
               const unsigned char *sig, long slen)
{
    int kind = 0, bits = 256;                   /* 1 PKCS#1, 2 PSS, 3 ECDSA, 4 Ed25519 */
    if (scheme) {
        switch (scheme) {
        case 0x0403: kind = 3; bits = 256; if (key->keytype != K_P256) return 0; break;
        case 0x0503: kind = 3; bits = 384; if (key->keytype != K_P384) return 0; break;
        case 0x0804: kind = 2; bits = 256; break;
        case 0x0805: kind = 2; bits = 384; break;
        case 0x0806: kind = 2; bits = 512; break;
        case 0x0807: kind = 4; break;
        default: return 0;
        }
    } else {
        switch (alg) {
        case S_RSA_SHA256: kind = 1; bits = 256; break;
        case S_RSA_SHA384: kind = 1; bits = 384; break;
        case S_RSA_SHA512: kind = 1; bits = 512; break;
        case S_ECDSA_SHA256: kind = 3; bits = 256; break;
        case S_ECDSA_SHA384: kind = 3; bits = 384; break;
        case S_ECDSA_SHA512: kind = 3; bits = 512; break;
        case S_ED25519: kind = 4; break;
        default: return 0;                      /* SHA-1 and the unknown */
        }
    }
    if (kind <= 2) return key->keytype == K_RSA && rsa_verify(key, bits, kind == 2, msg, mlen, sig, slen);
    if (kind == 3) return (key->keytype == K_P256 || key->keytype == K_P384) && ecdsa_verify(key, bits, msg, mlen, sig, slen);
    return key->keytype == K_ED25519 && key->keylen == 32 &&
           dropbear_ed25519_verify(msg, (unsigned long)mlen, sig, (unsigned long)slen, key->key) == 0;
}
