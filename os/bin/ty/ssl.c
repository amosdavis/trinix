/* ssl.c - Tryton's ssl module (docs/TRYTON-NET.md): contexts and
 * wrap_socket over the TLS library (ports/tls/tytls.c, linked when a
 * program imports ssl or urllib.request). An SSLSocket is a socket whose
 * bytes go through TLS. */
#include "ty.h"

int uses_tls;

static char *cdc_names[] = { "purpose", "cafile", "capath", "cadata", 0 };
static char *ws_names[] = { "sock", "server_side", "do_handshake_on_connect", "suppress_ragged_eofs", "server_hostname", 0 };
static char *lvl_names[] = { "cafile", "capath", "cadata", 0 };

static void only(Node *n, int *slot, int from, int to, char *what)
{
    for (int i = from; i < to; i++)
        if (slot[i] >= 0) err(n->line, "%s: Tryton v1 does not have this argument", what);
}

Type *ssl_call(char *f, Node *n, Buf *o)
{
    Op ops[5];
    int slot[5];
    if (!strcmp(f, "create_default_context")) {
        kwargs(n, f, cdc_names, 0, ops, slot, 0);
        only(n, slot, 0, 1, "create_default_context(purpose)");
        only(n, slot, 2, 4, "create_default_context(capath, cadata)");
        if (slot[1] >= 0) {
            need(n, ops[slot[1]].t, T_STR, "create_default_context() cafile");
            callf(o, pfmt("ty_ssl_context(%1, 0)", slot), ops, 1);
        } else bput(o, "ty_ssl_context(0, 1)");
        return T_CTX;
    }
    if (!strcmp(f, "SSLContext")) {
        int nkw, na = countargs(n->b, &nkw);
        if (nkw || na != 1) err(n->line, "SSLContext() takes ssl.PROTOCOL_TLS_CLIENT in Tryton v1%s", "");
        gop(&ops[0], n->b, 0);
        needint(n, ops[0].t, "SSLContext()");
        callf(o, "ty_ssl_context(ty_ssl_protocol(%0), 0)", ops, 1);
        return T_CTX;
    }
    err(n->line, "ssl.%s is not a function", f);
    return 0;
}

/* ctx.wrap_socket(sock, server_hostname=...), ctx.load_verify_locations(cafile) */
Type *ssl_method(Node *n, Op *ops, Buf *o)
{
    char *m = n->a->s;
    int slot[6];
    if (!strcmp(m, "wrap_socket")) {
        kwargs(n, m, ws_names, 1, ops + 1, slot, 0);
        for (int i = 0; ws_names[i]; i++) if (slot[i] >= 0) slot[i]++;
        only(n, slot, 1, 4, "wrap_socket(server_side, do_handshake_on_connect, suppress_ragged_eofs)");
        need(n, ops[slot[0]].t, T_SOCK, "wrap_socket()");
        if (slot[4] >= 0) {
            need(n, ops[slot[4]].t, T_STR, "wrap_socket() server_hostname");
            callf(o, pfmt("ty_ssl_wrap(%o, %0, %4)", slot), ops, 3);
        } else callf(o, pfmt("ty_ssl_wrap(%o, %0, 0)", slot), ops, 2);
        return T_SOCK;
    }
    if (!strcmp(m, "load_verify_locations")) {
        kwargs(n, m, lvl_names, 1, ops + 1, slot, 0);
        for (int i = 0; lvl_names[i]; i++) if (slot[i] >= 0) slot[i]++;
        only(n, slot, 1, 3, "load_verify_locations(capath, cadata)");
        need(n, ops[slot[0]].t, T_STR, "load_verify_locations() cafile");
        callf(o, pfmt("ty_ssl_load(%o, %0)", slot), ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "load_default_certs")) {
        if (n->b) err(n->line, "load_default_certs() takes no arguments in Tryton v1%s", "");
        callf(o, "ty_ssl_load(%0, 0)", ops, 1);
        return T_NONE;
    }
    err(n->line, "SSLContext has wrap_socket(), load_verify_locations() and load_default_certs() in Tryton v1, not %s()", m);
    return 0;
}
