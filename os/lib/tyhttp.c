/* tyhttp.c - urllib.request.urlopen (os/include/tryton.h,
 * docs/TRYTON.md): an HTTP/1.1 GET with "Connection: close". The
 * response's body is read as the program asks for it (read(n),
 * readline(), iteration), from a Content-Length, chunked transfer
 * encoding, or up to the end of the connection. https:// goes through
 * ty_tls_wrap, which the TLS library (ports/tls) sets when the program
 * links it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tryton.h>

void (*ty_tls_wrap)(TySock *s, TyCtx *ctx, char *host);

/* text and buffers: never scanned by the collector */
static void *nalloc(long n) { return ty_gcleaf(n); }

static char *cat3(char *a, char *b, char *c)
{
    char *s = nalloc(strlen(a) + strlen(b) + strlen(c) + 1);
    strcpy(s, a);
    strcat(s, b);
    strcat(s, c);
    return s;
}

/* URLError(reason): reason is an exception, or a str (class "") */
static TyExc *urlerror(TyExc *reason)
{
    char *args = *reason->cls ? ty_repr((long)reason, "x") : reason->args;
    return ty_exnew("URLError", cat3("<urlopen error ", reason->str, ">"), args);
}

static long lower_eq(char *a, char *b, long n)
{
    for (long i = 0; i < n; i++) {
        long x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

/* the value of header name in the head (lines ending in \r\n), or 0 */
static char *header(char *head, char *name)
{
    long n = strlen(name);
    for (char *l = head; l && *l; l = strstr(l, "\r\n") ? strstr(l, "\r\n") + 2 : 0) {
        if (lower_eq(l, name, n) && l[n] == ':') {
            char *v = l + n + 1, *e;
            while (*v == ' ' || *v == '\t') v++;
            e = strstr(v, "\r\n");
            if (!e) e = v + strlen(v);
            while (e > v && (e[-1] == ' ' || e[-1] == '\t')) e--;
            char *r = nalloc(e - v + 1);
            memcpy(r, v, e - v);
            r[e - v] = 0;
            return r;
        }
    }
    return 0;
}

/* a line of the head as a C string, without its \r\n */
static char *headline(TyFile *f)
{
    TyBytes *b = ty_ioreadline(f);
    long n = b->len;
    while (n > 0 && (b->v[n - 1] == '\n' || b->v[n - 1] == '\r')) n--;
    char *s = nalloc(n + 1);
    for (long i = 0; i < n; i++) s[i] = b->v[i] ? (char)b->v[i] : ' ';
    s[n] = 0;
    return s;
}

static void closeresp(TyResp *r)
{
    if (r->f) {
        TySock *s = r->f->s;
        ty_ioclose(r->f);
        ty_sclose(s);
        r->f = 0;
    }
    r->done = 1;
}

static void connect_to(TySock **sp, char *host, long port, long https, long timeout, TyCtx *ctx)
{
    TyTry t;
    ty_push(&t);
    if (!setjmp(t.jb)) {
        *sp = ty_create_connection(ty_lit(2, (long)host, port), timeout);
        if (https) ty_tls_wrap(*sp, ctx, host);
        ty_pop(&t);
    } else {
        if (*sp) ty_sclose(*sp);
        ty_raise(urlerror(ty_cur));
    }
}

static TyResp *get(char *url, long timeout, TyCtx *ctx, int redirects)
{
    long https = !strncmp(url, "https://", 8);
    if (strncmp(url, "http://", 7) && !https) {
        char *sep = strstr(url, "://");
        if (!sep) ty_fail("ValueError", cat3("unknown url type: ", ty_repr((long)url, "s"), ""));
        char *m = nalloc(strlen(url) + 20);
        strcpy(m, "unknown url type: ");
        strncat(m, url, sep - url);
        ty_raise(urlerror(ty_exarg("", (long)m, "s")));
    }
    if (https && !ty_tls_wrap) ty_fatal("NotImplementedError", "urlopen(): https:// needs the TLS library (ports/tls)");
    char *h = url + 7 + https, *e = h;
    while (*e && *e != '/' && *e != ':' && *e != '?') e++;
    char *host = nalloc(e - h + 1);
    memcpy(host, h, e - h);
    host[e - h] = 0;
    long port = https ? 443 : 80;
    if (*e == ':') {
        port = 0;
        for (e++; *e >= '0' && *e <= '9'; e++) port = port * 10 + *e - '0';
    }
    char *hostport = nalloc(e - h + 1);
    memcpy(hostport, h, e - h);
    hostport[e - h] = 0;
    char *path = *e == '/' ? e : *e ? cat3("/", e, "") : "/";
    TySock *s = 0;
    connect_to(&s, host, port, https, timeout, ctx);
    char *req = cat3("GET ", path, " HTTP/1.1\r\nHost: ");
    req = cat3(req, hostport, "\r\nAccept-Encoding: identity\r\nUser-Agent: Tryton-urllib\r\nConnection: close\r\n\r\n");
    TyResp *r = ty_gcalloc(sizeof(TyResp));
    memset(r, 0, sizeof *r);
    r->f = ty_makefile(s, TY_FREAD);
    ty_swriteall(s, (unsigned char *)req, strlen(req));
    char *status = headline(r->f);
    if (strncmp(status, "HTTP/", 5)) {
        closeresp(r);
        ty_fail("RemoteDisconnected", "Remote end closed connection without response");
    }
    char *p = strchr(status, ' ');
    for (p = p ? p + 1 : status; *p >= '0' && *p <= '9'; p++) r->status = r->status * 10 + *p - '0';
    while (*p == ' ') p++;
    r->reason = p;
    r->head = "";
    for (;;) {
        char *l = headline(r->f);
        if (!*l) break;
        r->head = cat3(r->head, l, "\r\n");
    }
    char *te = header(r->head, "Transfer-Encoding"), *cl = header(r->head, "Content-Length");
    r->left = -1;
    if (te && lower_eq(te, "chunked", 8)) r->chunked = 1;
    else if (cl) r->left = atol(cl);
    if (r->status == 204 || r->status == 304 || (r->status >= 100 && r->status < 200)) r->left = 0;
    char *loc = header(r->head, "Location");
    if ((r->status == 301 || r->status == 302 || r->status == 303 || r->status == 307 || r->status == 308) && loc && redirects < 5) {
        closeresp(r);
        if (*loc == '/') loc = cat3(https ? "https://" : "http://", hostport, loc);
        return get(loc, timeout, ctx, redirects + 1);
    }
    if (r->status >= 400) {
        closeresp(r);
        char *code = ty_str(r->status, "i");
        TyExc *x = ty_exnew("HTTPError", cat3(cat3("HTTP Error ", code, ": "), r->reason, ""), "");
        x->repr = cat3(cat3("<HTTPError ", code, ": "), ty_repr((long)r->reason, "s"), ">");
        x->code = r->status;
        ty_raise(x);
    }
    if (!r->left) closeresp(r);
    return r;
}

TyResp *ty_urlopen(char *url, long timeout, TyCtx *ctx) { return get(url, timeout, ctx, 0); }

/* the size line of the next chunk; 0 after the last one (and its
 * trailer) */
static long chunksize(TyResp *r)
{
    if (r->chunked == 2) headline(r->f);        /* the \r\n after the data */
    r->chunked = 2;
    char *l = headline(r->f);
    long n = 0, d;
    for (; *l; l++) {
        if (*l >= '0' && *l <= '9') d = *l - '0';
        else if (*l >= 'a' && *l <= 'f') d = *l - 'a' + 10;
        else if (*l >= 'A' && *l <= 'F') d = *l - 'A' + 10;
        else break;
        n = n * 16 + d;
    }
    if (!n) while (*headline(r->f)) ;          /* trailer lines */
    return n;
}

/* up to n bytes of the body, from the read buffer; 0 at its end */
static long body(TyResp *r, unsigned char **at, long n)
{
    if (r->done || !r->f) return 0;
    if (r->chunked) {
        if (!r->chunk && !(r->chunk = chunksize(r))) { closeresp(r); return 0; }
        if (n > r->chunk) n = r->chunk;
    } else if (r->left >= 0 && n > r->left) n = r->left;
    long k = ty_iofill(r->f);
    if (!k) { closeresp(r); return 0; }       /* the connection ended early */
    if (k > n) k = n;
    *at = r->f->rb + r->f->rpos;
    r->f->rpos += k;
    if (r->chunked) r->chunk -= k;
    else if (r->left > 0 && !(r->left -= k)) r->done = 2;  /* closed after the copy */
    return k;
}

static TyBytes *grow(TyBytes *b, unsigned char *p, long k)
{
    TyBytes *c = ty_bnew(b->len + k);
    memcpy(c->v, b->v, b->len);
    memcpy(c->v + b->len, p, k);
    return c;
}

/* read(n), or all of the rest when n < 0 */
TyBytes *ty_rread(TyResp *r, long n)
{
    unsigned char *p;
    long cap = 4096, len = 0;
    unsigned char *buf = nalloc(cap);
    while (n < 0 || len < n) {
        long k = body(r, &p, n < 0 ? 1L << 30 : n - len);
        if (!k) break;
        if (len + k > cap) {
            while (cap < len + k) cap *= 2;
            unsigned char *b2 = nalloc(cap);
            memcpy(b2, buf, len);
            buf = b2;
        }
        memcpy(buf + len, p, k);
        len += k;
        if (r->done == 2) closeresp(r);
    }
    TyBytes *b = ty_bnew(len);
    memcpy(b->v, buf, len);
    return b;
}

TyBytes *ty_rreadline(TyResp *r)
{
    TyBytes *b = ty_bnew(0);
    unsigned char *p;
    for (;;) {
        long k = r->f ? ty_iofill(r->f) : 0;
        if (k <= 0) k = 1;
        unsigned char *nl = r->f && !r->done ? memchr(r->f->rb + r->f->rpos, '\n', k) : 0;
        long want = nl ? nl - (r->f->rb + r->f->rpos) + 1 : k;
        long got = body(r, &p, want);
        if (!got) break;
        b = grow(b, p, got);
        if (r->done == 2) closeresp(r);
        if (p[got - 1] == '\n') break;
    }
    return b;
}

long ty_rclose(TyResp *r)
{
    if (r) closeresp(r);
    return 0;
}

long ty_rstatus(TyResp *r) { return r->status; }
char *ty_rreason(TyResp *r) { return r->reason; }

/* getheader(name, default); dflt 0: the header must be there */
char *ty_rheader(TyResp *r, char *name, char *dflt)
{
    char *v = header(r->head, name);
    if (v) return v;
    if (!dflt) ty_fatal("TypeError", "getheader(): the header is missing, and Tryton v1 cannot represent None");
    return dflt;
}
