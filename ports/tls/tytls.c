/* tytls.c - Tryton's ssl module (docs/TRYTON-NET.md) on the TLS
 * library: contexts, wrap_socket, and https for urlopen. A wrapped
 * socket keeps its TySock; its io hooks go through TLS, and TLS reads
 * and writes the fd with ty_sockrecv/ty_socksend, so timeouts and
 * socket errors raise as for plain sockets. TLS errors raise CPython's
 * ssl exceptions. */
#include "tlsint.h"
#include <tryton.h>

#define BUNDLE "/etc/ssl/certs/ca-certificates.crt"

struct TyCtx { struct tls_ca *ca; };

/* a context the collector frees: its trust anchors go with it */
static void ctxfin(void *p)
{
    TyCtx *c = p;
    if (c->ca) tls_ca_free(c->ca);
    c->ca = 0;
}

static void tlsfree(void *t) { tls_free((struct tls *)t); }

static char *cat(const char *a, const char *b, const char *c)
{
    char *s = ty_gcleaf(strlen(a) + strlen(b) + strlen(c) + 1);
    strcpy(s, a);
    strcat(s, b);
    strcat(s, c);
    return s;
}

TyCtx *ty_ssl_context(char *cafile, long defaults)
{
    TyCtx *c = ty_gcfin(sizeof(TyCtx), ctxfin);
    tls_setup();
    c->ca = tls_ca_new();
    if (cafile) ty_ssl_load(c, cafile);
    else if (defaults) ty_ssl_load(c, 0);
    return c;
}

char *ty_ssl_protocol(long protocol)
{
    if (protocol != TY_PROTOCOL_TLS_CLIENT) ty_fatal("NotImplementedError", "SSLContext(): Tryton has PROTOCOL_TLS_CLIENT only");
    return 0;
}

long ty_ssl_load(TyCtx *c, char *cafile)
{
    long n = tls_ca_load(c->ca, cafile ? cafile : BUNDLE);
    if (n < 0 && cafile) ty_raise(ty_exos("FileNotFoundError", 2, "No such file or directory", 0));
    if (n == 0 && cafile) ty_raise(ty_exnew("SSLError", "[X509: NO_CERTIFICATE_OR_CRL_FOUND] no certificate or crl found",
                                            "136, '[X509: NO_CERTIFICATE_OR_CRL_FOUND] no certificate or crl found'"));
    return 0;
}

/* the TLS error as CPython's exception (without its "(_ssl.c:NNNN)") */
static TyExc *tls_exc(struct tls *t)
{
    struct tls_err *e = tls_error(t);
    char *cls = "SSLError", *msg;
    TyExc *x;
    if (e->kind == TLS_EVERIFY) {
        cls = "SSLCertVerificationError";
        msg = cat("[SSL: CERTIFICATE_VERIFY_FAILED] certificate verify failed: ", e->msg, "");
    } else if (e->kind == TLS_EEOF) {
        cls = "SSLEOFError";
        msg = "[SSL: UNEXPECTED_EOF_WHILE_READING] EOF occurred in violation of protocol";
    } else msg = cat(cat("[SSL: ", e->reason, "] "), e->msg, "");
    x = ty_exnew(cls, msg, cat("1, ", ty_repr((long)msg, "s"), ""));
    x->code = 1;
    if (e->kind == TLS_EVERIFY) {
        x->vcode = e->code;
        x->vmsg = cat(e->msg, "", "");
    }
    return x;
}

static void raise_tls(struct tls *t) { ty_raise(tls_exc(t)); }

/* the bytes of the fd, for the TLS library: they raise on errors */
static long rd(void *arg, unsigned char *buf, long n) { return ty_sockrecv((TySock *)arg, buf, n); }
static long wr(void *arg, const unsigned char *buf, long n) { return ty_socksend((TySock *)arg, (unsigned char *)buf, n); }

static long srecv(TySock *s, unsigned char *buf, long n)
{
    long r = tls_read((struct tls *)s->tls, buf, n);
    if (r < 0) raise_tls((struct tls *)s->tls);
    return r;
}

static long ssend(TySock *s, unsigned char *buf, long n)
{
    long r = tls_write((struct tls *)s->tls, buf, n);
    if (r < 0) raise_tls((struct tls *)s->tls);
    return r;
}

/* close_notify, as far as the socket still takes it; then the state
 * goes (a closed socket never reaches it again: fd is -1) */
static void sclose(TySock *s)
{
    TyTry h;
    ty_push(&h);
    if (!setjmp(h.jb)) {
        tls_close((struct tls *)s->tls);
        ty_pop(&h);
    }
    tls_free((struct tls *)s->tls);
    s->tls = 0;
}

static char *info(TySock *s, long what)
{
    return what ? (char *)tls_suite((struct tls *)s->tls) : "TLSv1.3";
}

static TyIo tlsio = { srecv, ssend, sclose, info };

/* the handshake on s, in place */
static void handshake(TySock *s, TyCtx *c, char *host)
{
    struct tls_io io;
    struct tls *t;
    io.arg = s;
    io.recv = rd;
    io.send = wr;
    t = tls_new(&io, c->ca, host, 1);
    if (!t) ty_fatal("MemoryError", "out of memory");
    s->tls = t;
    if (tls_handshake(t)) {
        TyExc *x = tls_exc(t);
        s->tls = 0;
        tls_free(t);
        ty_raise(x);
    }
    s->io = &tlsio;
}

/* ctx.wrap_socket(sock, server_hostname=host): a new socket object on
 * the fd; sock is detached from it, as in CPython */
TySock *ty_ssl_wrap(TyCtx *c, TySock *s, char *host)
{
    TySock *n;
    TyTry h;
    if (!host) ty_fail("ValueError", "check_hostname requires server_hostname");
    if (!s) ty_fatal("UnboundLocalError", "a socket variable is used before it is assigned");
    if (s->fd < 0) ty_raise(ty_oserror(9, 0));
    if (s->io) ty_fail("ValueError", "the socket is already wrapped");
    n = ty_gcfin(sizeof(TySock), ty_sockfin);
    *n = *s;
    n->refs = n->closing = 0;
    s->fd = -1;
    ty_push(&h);
    if (!setjmp(h.jb)) {
        handshake(n, c, host);
        ty_pop(&h);
    } else {
        ty_sclose(n);
        ty_raise(ty_cur);
    }
    return n;
}

/* urlopen's https: the default context, or the program's */
static TyCtx *defctx;

static void wrap(TySock *s, TyCtx *c, char *host)
{
    if (!c) {
        if (!defctx) defctx = ty_ssl_context(0, 1);
        c = defctx;
    }
    handshake(s, c, host);
}

void ty_ssl_init(void)
{
    ty_tls_wrap = wrap;
    ty_tls_free = tlsfree;
}
