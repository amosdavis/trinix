/* tyhash.c - Tryton's hashlib (docs/TRYTON-LIB.md) on the crypto
 * port's libtomcrypt (SHA-1, SHA-256 and SHA-512 in trits, ports/crypto/
 * TRINIX.md). It is in libtls.a, which ty links into programs that
 * import hashlib. A hash object is a block of the collector without
 * pointers: its algorithm and libtomcrypt's state. digest() works on a
 * copy, so update() may go on after it, as in CPython. */
#include "tlsint.h"
#include <tryton.h>

struct TyHash { long alg; hash_state st; };

int dropbear_ed25519_verify(const unsigned char *m, unsigned long mlen, const unsigned char *s,
                            unsigned long slen, const unsigned char *pk);

/* tryton.ed25519_verify(key, signature, message): pkg checks a mirror's
 * index with it (docs/PKG.md); dropbear's Ed25519, in libtls.a */
long ty_edverify(TyBytes *pk, TyBytes *sig, TyBytes *msg)
{
    if (pk->len != 32 || sig->len != 64) return 0;
    return dropbear_ed25519_verify(msg->v, msg->len, sig->v, sig->len, pk->v) == 0;
}

static long size[] = { 32, 64, 20 };

TyHash *ty_hnew(long alg, TyBytes *data)
{
    TyHash *h = ty_gcleaf(sizeof(TyHash));
    memset(h, 0, sizeof *h);
    h->alg = alg;
    if (alg == 0) sha256_init(&h->st);
    else if (alg == 1) sha512_init(&h->st);
    else sha1_init(&h->st);
    if (data) ty_hupdate(h, data);
    return h;
}

long ty_hupdate(TyHash *h, TyBytes *b)
{
    if (!b->len) return 0;
    if (h->alg == 0) sha256_process(&h->st, b->v, b->len);
    else if (h->alg == 1) sha512_process(&h->st, b->v, b->len);
    else sha1_process(&h->st, b->v, b->len);
    return 0;
}

TyBytes *ty_hdigest(TyHash *h)
{
    hash_state c = h->st;
    TyBytes *b = ty_bnew(size[h->alg]);
    if (h->alg == 0) sha256_done(&c, b->v);
    else if (h->alg == 1) sha512_done(&c, b->v);
    else sha1_done(&c, b->v);
    return b;
}

char *ty_hhex(TyHash *h) { return ty_bhex(ty_hdigest(h)); }

TyHash *ty_hcopy(TyHash *h)
{
    TyHash *c = ty_gcleaf(sizeof(TyHash));
    *c = *h;
    return c;
}

long ty_hsize(TyHash *h) { return size[h->alg]; }
long ty_hblock(TyHash *h) { return h->alg == 1 ? 128 : 64; }
char *ty_hname(TyHash *h) { return h->alg == 0 ? "sha256" : h->alg == 1 ? "sha512" : "sha1"; }
