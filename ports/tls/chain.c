/* chain.c - the server's certificate chain against the trust anchors
 * and the host name, in OpenSSL's order (build the chain, check the
 * extensions, the name, then signatures and dates), with OpenSSL's
 * verify codes and messages. TRINIX.md lists what is checked. */
#include "tlsint.h"
#include <stdio.h>

long tls_rsa_bits(struct x509 *k);

int tls_is_ip(const char *host, unsigned char *ip)
{
    int i;
    for (i = 0; i < 4; i++) {
        long v = 0, d = 0;
        while (*host >= '0' && *host <= '9' && d < 4) { v = v * 10 + *host++ - '0'; d++; }
        if (!d || d > 3 || v > 255) return 0;
        ip[i] = (unsigned char)v;
        if (i < 3 && *host++ != '.') return 0;
    }
    return *host == 0;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int eqn(const unsigned char *a, const char *b, long n)
{
    long i;
    for (i = 0; i < n; i++) if (lower(a[i]) != lower((unsigned char)b[i])) return 0;
    return 1;
}

/* a dNSName against the host (RFC 6125): "*." only as the whole first
 * label, and not right under a top-level domain */
static int dnsmatch(const unsigned char *p, long n, const char *host)
{
    long hl = strlen(host);
    if (hl && host[hl - 1] == '.') hl--;
    if (n >= 2 && p[0] == '*' && p[1] == '.') {
        const char *dot = strchr(host, '.');
        long sl = n - 1, i, dots = 0;
        for (i = 2; i < n; i++) if (p[i] == '.') dots++;
        if (!dots || !dot || dot == host) return 0;
        return hl - (dot - host) == sl && eqn(p + 1, dot, sl);
    }
    return n == hl && eqn(p, host, n);
}

static int namematch(struct x509 *c, const char *host)
{
    unsigned char ip[4];
    int isip = tls_is_ip(host, ip);
    const unsigned char *p = c->san, *e = c->san + c->sanlen;
    while (p && e - p >= 2) {
        int tag = p[0];
        long l = p[1], k;
        p += 2;
        if (l >= 128) {
            for (k = l - 128, l = 0; k > 0 && p < e; k--) l = l * 256 + *p++;
        }
        if (l > e - p) return 0;
        if (isip && tag == 0x87 && l == 4 && !memcmp(p, ip, 4)) return 1;
        if (!isip && tag == 0x82 && dnsmatch(p, l, host)) return 1;
        p += l;
    }
    return 0;
}

static const char *message(int code)
{
    switch (code) {
    case 7: return "certificate signature failure";
    case 9: return "certificate is not yet valid";
    case 10: return "certificate has expired";
    case 18: return "self-signed certificate";
    case 19: return "self-signed certificate in certificate chain";
    case 20: return "unable to get local issuer certificate";
    case 21: return "unable to verify the first certificate";
    case 22: return "certificate chain too long";
    case 24: return "invalid CA certificate";
    case 25: return "path length constraint exceeded";
    case 26: return "unsupported certificate purpose";
    case 32: return "key usage does not include certificate signing";
    case 34: return "unhandled critical extension";
    case 66: return "EE certificate key too weak";
    case 67: return "CA certificate key too weak";
    case 68: return "CA signature digest algorithm too weak";
    }
    return "certificate verify failed";
}

static int vfail(struct tls *t, int code, const char *msg)
{
    int alert = code >= 18 && code <= 21 ? 48 : code == 9 || code == 10 ? 45 : 42;
    t->err.code = code;
    return tls_fail(t, TLS_EVERIFY, alert, "CERTIFICATE_VERIFY_FAILED", msg ? msg : message(code));
}

/* parent's name is child's issuer, and the key identifiers agree when
 * both are there (as OpenSSL matches them) */
static int issued(struct x509 *child, struct x509 *parent)
{
    if (child->aki && parent->ski && (child->akilen != parent->skilen || memcmp(child->aki, parent->ski, child->akilen)))
        return 0;
    return x509_name_eq(child->issuer, child->issuerlen, parent->subject, parent->subjectlen);
}

static int signs(struct x509 *parent, struct x509 *child)
{
    return sig_verify(parent, child->sigalg, 0, child->tbs, child->tbslen, child->sig, child->siglen);
}

int tls_verify_chain(struct tls *t)
{
    struct x509 *path[11], *anchor = 0;
    int used[10], n = 1, i, j;
    long now = x509_time_now();
    char msg[200];
    memset(used, 0, sizeof used);
    path[0] = &t->chain[0];
    used[0] = 1;
    for (;;) {
        struct x509 *cur = path[n - 1], *next = 0;
        /* a trust anchor that issued cur (several with the name: the
         * one whose signature verifies; signatures cost, so only then) */
        int cands = 0;
        for (i = 0; t->ca && i < t->ca->n; i++)
            if (issued(cur, &t->ca->c[i]) && !cands++) anchor = &t->ca->c[i];
        for (i = 0; cands > 1 && i < t->ca->n; i++)
            if (issued(cur, &t->ca->c[i]) && signs(&t->ca->c[i], cur)) { anchor = &t->ca->c[i]; break; }
        if (anchor) break;
        if (n == 10) return vfail(t, 22, 0);
        if (x509_name_eq(cur->subject, cur->subjectlen, cur->issuer, cur->issuerlen))
            return vfail(t, n == 1 ? 18 : 19, 0);
        /* an intermediate the server sent, chosen the same way */
        cands = 0;
        for (i = 1; i < t->nchain; i++)
            if (!used[i] && issued(cur, &t->chain[i]) && !cands++) j = i;
        for (i = 1; cands > 1 && i < t->nchain; i++)
            if (!used[i] && issued(cur, &t->chain[i]) && signs(&t->chain[i], cur)) { j = i; break; }
        if (!cands) return vfail(t, 20, 0);
        next = &t->chain[j];
        used[j] = 1;
        path[n++] = next;
    }
    path[n] = anchor;
    /* extensions: issuers are CAs that may sign certificates */
    for (i = 0; i <= n; i++) {
        struct x509 *c = path[i];
        if (c->critical) return vfail(t, 34, 0);
        if (i == 0) continue;
        if (i < n || !x509_name_eq(c->subject, c->subjectlen, c->issuer, c->issuerlen)) {
            if (!c->ca) return vfail(t, 24, 0);
            if (c->keyusage >= 0 && !(c->keyusage / 4 % 2)) return vfail(t, 32, 0);
            if (c->pathlen >= 0 && i - 1 > c->pathlen) return vfail(t, 25, 0);
        }
    }
    if (path[0]->eku == 0) return vfail(t, 26, 0);
    /* the name */
    if (!namematch(path[0], t->host)) {
        unsigned char ip[4];
        snprintf(msg, sizeof msg, tls_is_ip(t->host, ip) ? "IP address mismatch, certificate is not valid for '%s'."
                                                     : "Hostname mismatch, certificate is not valid for '%s'.", t->host);
        return vfail(t, tls_is_ip(t->host, ip) ? 64 : 62, msg);
    }
    /* keys, signatures and dates, from the anchor down */
    for (i = n; i >= 0; i--) {
        struct x509 *c = path[i];
        if (c->keytype == K_RSA && tls_rsa_bits(c) < 2048) return vfail(t, i ? 67 : 66, 0);
        if (i < n) {
            if (c->sigalg == S_RSA_SHA1) return vfail(t, 68, 0);
            if (!signs(path[i + 1], c)) return vfail(t, 7, 0);
        }
        if (now < c->notbefore) return vfail(t, 9, 0);
        if (now > c->notafter) return vfail(t, 10, 0);
    }
    return 0;
}
