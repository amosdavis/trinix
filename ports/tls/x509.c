/* x509.c - X.509 certificates in DER (RFC 5280): the fields the chain
 * check needs. The parse keeps pointers into the DER. */
#include "tlsint.h"
#include <time.h>

struct der { const unsigned char *p, *e; };

/* the next TLV: its tag, content and the whole TLV; -1 if malformed */
static int tlv(struct der *d, int *tag, struct der *v, struct der *all)
{
    const unsigned char *p = d->p;
    long len, k;
    if (d->e - p < 2) return -1;
    *tag = p[0];
    len = p[1];
    p += 2;
    if (len >= 128) {
        k = len - 128;
        if (k < 1 || k > 3 || d->e - p < k) return -1;
        for (len = 0; k > 0; k--) len = len * 256 + *p++;
    }
    if (len > d->e - p) return -1;
    v->p = p;
    v->e = p + len;
    if (all) { all->p = d->p; all->e = v->e; }
    d->p = v->e;
    return 0;
}

/* the next TLV, which must have this tag */
static int want(struct der *d, int tag, struct der *v, struct der *all)
{
    int t;
    if (tlv(d, &t, v, all) || t != tag) return -1;
    return 0;
}

static int oid_is(struct der *o, const char *hex)
{
    long n = strlen(hex) / 2, i;
    if (o->e - o->p != n) return 0;
    for (i = 0; i < n; i++) {
        int hi = hex[2 * i] <= '9' ? hex[2 * i] - '0' : hex[2 * i] - 'a' + 10;
        int lo = hex[2 * i + 1] <= '9' ? hex[2 * i + 1] - '0' : hex[2 * i + 1] - 'a' + 10;
        if (o->p[i] != hi * 16 + lo) return 0;
    }
    return 1;
}

/* an AlgorithmIdentifier's signature algorithm (S_*) */
static int sigalg(struct der *a)
{
    struct der o;
    if (want(a, 6, &o, 0)) return S_NONE;
    if (oid_is(&o, "2a864886f70d010105")) return S_RSA_SHA1;
    if (oid_is(&o, "2a864886f70d01010b")) return S_RSA_SHA256;
    if (oid_is(&o, "2a864886f70d01010c")) return S_RSA_SHA384;
    if (oid_is(&o, "2a864886f70d01010d")) return S_RSA_SHA512;
    if (oid_is(&o, "2a8648ce3d040302")) return S_ECDSA_SHA256;
    if (oid_is(&o, "2a8648ce3d040303")) return S_ECDSA_SHA384;
    if (oid_is(&o, "2a8648ce3d040304")) return S_ECDSA_SHA512;
    if (oid_is(&o, "2b6570")) return S_ED25519;
    return S_NONE;
}

static long num(const unsigned char *p, int n)
{
    long v = 0;
    for (; n > 0; n--, p++) {
        if (*p < '0' || *p > '9') return -1;
        v = v * 10 + *p - '0';
    }
    return v;
}

/* days since 1970-01-01 of a date (Howard Hinnant's days_from_civil) */
static long days(long y, long m, long d)
{
    long era, yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* UTCTime or GeneralizedTime, "...Z", as seconds since 1970 */
static int gettime(struct der *d, long *out)
{
    struct der v;
    int tag;
    long y, n;
    const unsigned char *p;
    if (tlv(d, &tag, &v, 0)) return -1;
    p = v.p;
    n = v.e - v.p;
    if (tag == 0x17 && n == 13) {
        y = num(p, 2);
        y += y < 50 ? 2000 : 1900;
        p += 2;
    } else if (tag == 0x18 && n == 15) {
        y = num(p, 4);
        p += 4;
    } else return -1;
    if (y < 0 || p[10] != 'Z') return -1;
    *out = days(y, num(p, 2), num(p + 2, 2)) * 86400 + num(p + 4, 2) * 3600 + num(p + 6, 2) * 60 + num(p + 8, 2);
    return 0;
}

long x509_time_now(void) { return (long)time(0); }

/* subjectPublicKeyInfo: the key type and the key's bytes */
static int pubkey(struct x509 *c, struct der *spki)
{
    struct der alg, o, bits, par;
    if (want(spki, 0x30, &alg, 0) || want(&alg, 6, &o, 0) || want(spki, 3, &bits, 0)) return -1;
    if (bits.e - bits.p < 2 || bits.p[0]) return -1;
    c->key = bits.p + 1;
    c->keylen = bits.e - bits.p - 1;
    if (oid_is(&o, "2a864886f70d010101")) c->keytype = K_RSA;
    else if (oid_is(&o, "2b6570")) c->keytype = K_ED25519;
    else if (oid_is(&o, "2a8648ce3d0201")) {
        if (want(&alg, 6, &par, 0)) return -1;
        if (oid_is(&par, "2a8648ce3d030107")) c->keytype = K_P256;
        else if (oid_is(&par, "2b81040022")) c->keytype = K_P384;
    }
    return 0;
}

static int extension(struct x509 *c, struct der *e)
{
    struct der o, v, x, y;
    int crit = 0;
    if (want(e, 6, &o, 0)) return -1;
    if (e->p < e->e && e->p[0] == 1) {
        if (want(e, 1, &v, 0)) return -1;
        crit = v.e > v.p && v.p[0];
    }
    if (want(e, 4, &v, 0)) return -1;
    if (oid_is(&o, "551d13")) {                         /* basicConstraints */
        if (want(&v, 0x30, &x, 0)) return -1;
        c->ca = 0;
        if (x.p < x.e && x.p[0] == 1) {
            if (want(&x, 1, &y, 0)) return -1;
            c->ca = y.e > y.p && y.p[0];
        }
        if (x.p < x.e) {
            if (want(&x, 2, &y, 0) || y.e - y.p > 2) return -1;
            for (c->pathlen = 0; y.p < y.e; y.p++) c->pathlen = c->pathlen * 256 + *y.p;
        }
    } else if (oid_is(&o, "551d0f")) {                  /* keyUsage */
        if (want(&v, 3, &x, 0) || x.e - x.p < 2) return -1;
        c->keyusage = x.p[1];
    } else if (oid_is(&o, "551d25")) {                  /* extendedKeyUsage */
        if (want(&v, 0x30, &x, 0)) return -1;
        c->eku = 0;
        while (x.p < x.e) {
            if (want(&x, 6, &y, 0)) return -1;
            if (oid_is(&y, "2b06010505070301") || oid_is(&y, "551d2500")) c->eku = 1;
        }
    } else if (oid_is(&o, "551d0e")) {                  /* subjectKeyIdentifier */
        if (want(&v, 4, &x, 0)) return -1;
        c->ski = x.p;
        c->skilen = x.e - x.p;
    } else if (oid_is(&o, "551d23")) {                  /* authorityKeyIdentifier: [0] keyIdentifier */
        if (want(&v, 0x30, &x, 0)) return -1;
        if (x.p < x.e && x.p[0] == 0x80) {
            if (want(&x, 0x80, &y, 0)) return -1;
            c->aki = y.p;
            c->akilen = y.e - y.p;
        }
    } else if (oid_is(&o, "551d11")) {                  /* subjectAltName */
        if (want(&v, 0x30, &x, 0)) return -1;
        c->san = x.p;
        c->sanlen = x.e - x.p;
    } else if (crit && !oid_is(&o, "551d20") && !oid_is(&o, "551d24") && !oid_is(&o, "551d36")) {
        c->critical = 1;                                /* not even policies: name constraints and others */
    }
    return 0;
}

int x509_parse(struct x509 *c, const unsigned char *der, long n)
{
    struct der d, cert, tbs, tbsall, alg, alg2, sig, v, val, spki, exts, e;
    int tag;
    memset(c, 0, sizeof *c);
    c->pathlen = -1;
    c->keyusage = -1;
    c->eku = -1;
    c->der = der;
    d.p = der;
    d.e = der + n;
    if (want(&d, 0x30, &cert, &v)) return -1;
    c->derlen = v.e - v.p;
    if (want(&cert, 0x30, &tbs, &tbsall) || want(&cert, 0x30, &alg, &v) || want(&cert, 3, &sig, 0)) return -1;
    c->tbs = tbsall.p;
    c->tbslen = tbsall.e - tbsall.p;
    c->sigalg = sigalg(&alg);
    if (sig.e - sig.p < 1 || sig.p[0]) return -1;
    c->sig = sig.p + 1;
    c->siglen = sig.e - sig.p - 1;
    if (tbs.p < tbs.e && tbs.p[0] == 0xa0 && tlv(&tbs, &tag, &val, 0)) return -1;   /* version */
    if (want(&tbs, 2, &val, 0) || want(&tbs, 0x30, &alg2, &val)) return -1;
    if (val.e - val.p != v.e - v.p || memcmp(val.p, v.p, v.e - v.p)) c->sigalg = S_NONE;  /* must match */
    if (want(&tbs, 0x30, &val, &v)) return -1;
    c->issuer = v.p;
    c->issuerlen = v.e - v.p;
    if (want(&tbs, 0x30, &val, 0) || gettime(&val, &c->notbefore) || gettime(&val, &c->notafter)) return -1;
    if (want(&tbs, 0x30, &val, &v)) return -1;
    c->subject = v.p;
    c->subjectlen = v.e - v.p;
    if (want(&tbs, 0x30, &spki, 0) || pubkey(c, &spki)) return -1;
    while (tbs.p < tbs.e) {
        if (tlv(&tbs, &tag, &val, 0)) return -1;
        if (tag != 0xa3) continue;
        if (want(&val, 0x30, &exts, 0)) return -1;
        while (exts.p < exts.e)
            if (want(&exts, 0x30, &e, 0) || extension(c, &e)) return -1;
    }
    return 0;
}

int x509_name_eq(const unsigned char *a, long alen, const unsigned char *b, long blen)
{
    return alen == blen && !memcmp(a, b, alen);
}
