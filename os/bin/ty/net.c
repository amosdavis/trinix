/* net.c - Tryton's modules sys, os (urandom), gc (collect), socket, select and
 * urllib.error (docs/TRYTON.md); urlopen and the files of makefile() are
 * in io.c, ssl in ssl.c. The calls become functions of the runtime
 * (os/lib/tynet.c, os/lib/tyexc.c). A socket is a TySock *; addresses
 * are tuple[str, int]. */
#include "ty.h"

static Type *addr_t(void)
{
    Type **el = xalloc(2 * sizeof(Type *));
    el[0] = T_STR;
    el[1] = T_INT;
    return mktuple(el, 2);
}

Type t_usock = { TY_SOCK, 0, 0, 1, 0 };                  /* socket(AF_UNIX, ...): addresses are str */
#define T_USOCK (&t_usock)

/* is n the literal socket.AF_UNIX (or AF_UNIX imported)? A unix
 * socket's type comes from it, as open()'s from its mode literal */
static int af_unix(Node *n)
{
    if (!n) return 0;
    if (n->k == N_ATTR && !strcmp(n->s, "AF_UNIX") && n->a->k == N_NAME && !strcmp(n->a->s, "socket")) return 1;
    return n->k == N_NAME && !strcmp(n->s, "AF_UNIX") && mod_isname("AF_UNIX");
}

static Type *pair(Type *a, Type *b)
{
    Type **el = xalloc(2 * sizeof(Type *));
    el[0] = a;
    el[1] = b;
    return mktuple(el, 2);
}

/* the arguments of call n into ops (from ops[first]); want: the types
 * that [] and tuples take */
static int args(Node *n, Op *ops, int first, int lo, int hi, char *name, Type **want)
{
    int nkw, na = countargs(n->b, &nkw), i = first;
    if (nkw) err(n->line, "keyword arguments are not in Tryton v1%s", "");
    nargs(n, name, na, lo, hi);
    for (Node *a = n->b; a; a = a->next, i++) gop(&ops[i], a, want ? want[i - first] : 0);
    return na;
}

/* the arguments of call n bound to the parameters pn[] (a 0-ended
 * list; lo of them are required) by position or keyword. ops[i] is the
 * i-th argument in the source, so hoist() evaluates them left to right
 * as Python does; slot[p] is parameter p's operand, -1 when it is not
 * given, -2 when it is None. want[p]: the type [] takes there, or 0.
 * Returns the number of parameters given. */
int kwargs(Node *n, char *f, char **pn, int lo, Op *ops, int *slot, Type **want)
{
    int np = 0, i = 0, pos = 0, given = 0;
    while (pn[np]) slot[np++] = -1;
    for (Node *a = n->b; a; a = a->next) {
        int p = pos;
        Node *v = a;
        if (a->k == N_KW) {
            for (p = 0; p < np && strcmp(pn[p], a->s); p++) ;
            if (p == np) {
                char *m = xalloc(strlen(f) + strlen(a->s) + 60);
                sprintf(m, "%s() got an unexpected keyword argument '%s' (Tryton v1)", f, a->s);
                err(a->line, "%s", m);
            }
            v = a->a;
        } else if (pos++ >= np) nargs(n, f, pos, lo, np);
        if (slot[p] != -1) err(a->line, "argument '%s' given twice", pn[p]);
        if (v->k == N_NONE) { slot[p] = -2; given++; continue; }
        gop(&ops[i], v, want ? want[p] : 0);
        slot[p] = i++;
        given++;
    }
    for (int p = 0; p < lo; p++)
        if (slot[p] == -1) err(n->line, "%s() is missing an argument", f);
    return given;
}

/* tmpl with %N (parameter N, 0..9) made %<its operand>; %o is %0 (a
 * method's object) */
char *pfmt(char *tmpl, int *slot)
{
    Buf *b = newbuf();
    for (char *p = tmpl; *p; p++) {
        bputc(b, *p);
        if (*p == '%') {
            p++;
            if (*p == 'b' || *p == 't') bputc(b, *p++);
            bputc(b, *p == 'o' ? '0' : '0' + slot[*p - '0']);
        }
    }
    return bstr(b);
}

static void needaddr(Node *n, Type *t, char *what)
{
    if (!teq(t, addr_t())) err(n->line, "%s() needs an address (host, port): tuple[str, int]", what);
}

/* a timeout: whole seconds or None (slot -2) */
static void needtimeout(Node *n, Op *ops, int *slot, int p, char *what)
{
    if (slot[p] >= 0) needint(n, ops[slot[p]].t, what);
}

static char *cc_names[] = { "address", "timeout", 0 };

Type *net_call(char *mod, char *f, Node *n, Buf *o)
{
    Op ops[4];
    int slot[4];
    if (!strcmp(mod, "sys") && !strcmp(f, "exit")) {
        int na = args(n, ops, 0, 0, 1, "exit", 0);
        if (!na) bput(o, "ty_exit(ty_exitcode(0))");
        else if (intlike(ops[0].t)) callf(o, "ty_exit(ty_exitcode(%0))", ops, 1);
        else if (ops[0].t->k == TY_STR) callf(o, "ty_exit(ty_exitmsg(%0))", ops, 1);
        else err(n->line, "sys.exit() takes an int or a str in Tryton v1%s", "");
        return T_NONE;
    }
    if (!strcmp(mod, "gc") && !strcmp(f, "collect")) {
        args(n, ops, 0, 0, 0, f, 0);      /* None: CPython's count is not Tryton's */
        bput(o, "ty_gccollect()");
        return T_NONE;
    }
    if (!strcmp(mod, "os") && !strcmp(f, "urandom")) {
        args(n, ops, 0, 1, 1, f, 0);
        needint(n, ops[0].t, "urandom()");
        callf(o, "ty_urandom(%0)", ops, 1);
        return T_BYTES;
    }
    if (!strcmp(mod, "socket") && !strcmp(f, "socket")) {
        int na = args(n, ops, 0, 0, 2, "socket", 0);
        for (int i = 0; i < na; i++) needint(n, ops[i].t, "socket()");
        if (na == 0) bput(o, "ty_socket(TY_AF_INET, TY_SOCK_STREAM)");
        else if (na == 1) callf(o, "ty_socket(%0, TY_SOCK_STREAM)", ops, 1);
        else callf(o, "ty_socket(%0, %1)", ops, 2);
        return na && af_unix(n->b) ? T_USOCK : T_SOCK;
    }
    if (!strcmp(mod, "socket") && !strcmp(f, "socketpair")) {     /* socketpair(AF_UNIX, type) */
        int na = args(n, ops, 0, 0, 2, f, 0);
        for (int i = 0; i < na; i++) needint(n, ops[i].t, f);
        if (na && !af_unix(n->b)) err(n->line, "socketpair(): Tryton v1 has it for socket.AF_UNIX (the default)%s", "");
        if (na == 2) callf(o, "ty_socketpair(%1)", ops, 2);
        else bput(o, "ty_socketpair(TY_SOCK_STREAM)");
        return pair(T_USOCK, T_USOCK);
    }
    if (!strcmp(mod, "socket") && !strcmp(f, "create_connection")) {
        kwargs(n, f, cc_names, 1, ops, slot, 0);
        if (slot[0] < 0) err(n->line, "create_connection() needs an address%s", "");
        needaddr(n, ops[slot[0]].t, f);
        needtimeout(n, ops, slot, 1, "create_connection() timeout (whole seconds or None in Tryton v1)");
        callf(o, pfmt(slot[1] >= 0 ? "ty_create_connection(%0, %1)" : "ty_create_connection(%0, -1)", slot), ops, slot[1] >= 0 ? 2 : 1);
        return T_SOCK;
    }
    if (!strcmp(mod, "socket") && !strcmp(f, "gethostbyname")) {
        args(n, ops, 0, 1, 1, f, 0);
        need(n, ops[0].t, T_STR, "gethostbyname()");
        callf(o, "ty_gethostbyname(%0)", ops, 1);
        return T_STR;
    }
    if (!strcmp(mod, "select")) {
        Type *ls = mklist(T_SOCK), *w[4];
        w[0] = w[1] = w[2] = ls;
        w[3] = T_INT;
        int na = n->b && n->b->next && n->b->next->next && n->b->next->next->next &&
                 n->b->next->next->next->k == N_NONE ? 3 : 4;
        if (na == 3) n->b->next->next->next = 0;                 /* timeout None: wait */
        na = args(n, ops, 0, 3, 4, f, w);
        for (int i = 0; i < 3; i++)
            if (ops[i].t->k != TY_LIST || ops[i].t->e->k != TY_SOCK) need(n, ops[i].t, ls, "select()");
        if (na == 4) { needint(n, ops[3].t, "select() timeout (whole seconds in Tryton v1)"); callf(o, "ty_select(%0, %1, %2, %3)", ops, 4); }
        else callf(o, "ty_select(%0, %1, %2, -1)", ops, 3);
        Type **el = xalloc(3 * sizeof(Type *));
        for (int i = 0; i < 3; i++) el[i] = ops[i].t;
        return mktuple(el, 3);
    }
    if (!strcmp(mod, "urllib.request")) return io_urlopen(n, o);
    if (!strcmp(mod, "ssl")) return ssl_call(f, n, o);
    err(n->line, "%s is not a function", f);
    return 0;
}

/* sys.argv, socket.AF_INET, ... */
Type *net_value(char *mod, char *name, Node *n, Buf *o)
{
    if (!strcmp(mod, "sys") && !strcmp(name, "argv")) { bput(o, "ty_argv"); return mklist(T_STR); }
    if (!strcmp(mod, "sys") && !strcmp(name, "stdout")) { bput(o, "ty_stdfile(1)"); return T_TFILE; }
    if (!strcmp(mod, "sys") && !strcmp(name, "stderr")) { bput(o, "ty_stdfile(2)"); return T_TFILE; }
    if (!strcmp(mod, "socket") && (!strncmp(name, "AF_", 3) || !strncmp(name, "SOCK_", 5) ||
                                   !strncmp(name, "SOL_", 4) || !strncmp(name, "SO_", 3) || !strncmp(name, "SHUT_", 5))) {
        bput(o, "TY_");
        bput(o, name);
        return T_INT;
    }
    if (!strcmp(mod, "ssl") && !strcmp(name, "PROTOCOL_TLS_CLIENT")) { bput(o, "TY_PROTOCOL_TLS_CLIENT"); return T_INT; }
    (void)n;
    return 0;
}

/* r.status, r.reason; e.code of an HTTPError, e.errno of an OSError */
Type *net_attr(Node *n, Op *ops, Buf *o)
{
    char *a = n->s;
    if (ops[0].t->k == TY_RESP) {
        if (!strcmp(a, "status")) { callf(o, "ty_rstatus(%0)", ops, 1); return T_INT; }
        if (!strcmp(a, "reason")) { callf(o, "ty_rreason(%0)", ops, 1); return T_STR; }
        err(n->line, "a response has status and reason in Tryton v1, not '%s'", a);
    }
    if (!strcmp(a, "verify_code")) { callf(o, "ty_ssl_vcode(%0)", ops, 1); return T_INT; }
    if (!strcmp(a, "strerror") || !strcmp(a, "filename")) {
        callf(o, a[0] == 's' ? "ty_exattr(%0, 0)" : "ty_exattr(%0, 1)", ops, 1);
        return T_STR;
    }
    if (!strcmp(a, "verify_message")) { callf(o, "ty_ssl_vmsg(%0)", ops, 1); return T_STR; }
    if (!strcmp(a, "returncode")) { callf(o, "ty_excode(%0, 2)", ops, 1); return T_INT; }
    if (!strcmp(a, "code") || !strcmp(a, "errno")) {
        callf(o, !strcmp(a, "code") ? "ty_excode(%0, 1)" : "ty_excode(%0, 0)", ops, 1);
        return T_INT;
    }
    err(n->line, "an exception has no attribute '%s' in Tryton v1 (str(e), repr(e), e.errno, e.strerror, e.filename, e.code)", a);
    return 0;
}

/* socket methods (files and responses: io.c); ops[0] is the object */
Type *net_method(Node *n, Op *ops, Buf *o)
{
    char *m = n->a->s;
    if (ops[0].t->k != TY_SOCK) return io_method(n, ops, o);
    if (!strcmp(m, "makefile")) return io_makefile(n, ops, o);
    if (!strcmp(m, "version")) { args(n, ops, 1, 0, 0, m, 0); callf(o, "ty_sinfo(%0, 0)", ops, 1); return T_STR; }
    if (!strcmp(m, "cipher")) {
        Type **el = xalloc(3 * sizeof(Type *));
        el[0] = el[1] = T_STR;
        el[2] = T_INT;
        args(n, ops, 1, 0, 0, m, 0);
        callf(o, "ty_scipher(%0)", ops, 1);
        return mktuple(el, 3);
    }
    int un = ops[0].t->n;                       /* AF_UNIX: the address is a path, a str */
    if (un && (!strcmp(m, "connect") || !strcmp(m, "bind"))) {
        args(n, ops, 1, 1, 1, m, 0);
        need(n, ops[1].t, T_STR, "a unix socket's address (a path)");
        callf(o, m[0] == 'c' ? "ty_sconnectu(%0, %1)" : "ty_sbindu(%0, %1)", ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "connect") || !strcmp(m, "bind")) {
        args(n, ops, 1, 1, 1, m, 0);
        needaddr(n, ops[1].t, m);
        callf(o, m[0] == 'c' ? "ty_sconnect(%0, %1)" : "ty_sbind(%0, %1)", ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "listen")) {
        int na = args(n, ops, 1, 0, 1, m, 0);
        if (na) { needint(n, ops[1].t, m); callf(o, "ty_slisten(%0, %1)", ops, 2); }
        else callf(o, "ty_slisten(%0, 8)", ops, 1);
        return T_NONE;
    }
    if (!strcmp(m, "accept")) {
        args(n, ops, 1, 0, 0, m, 0);
        callf(o, un ? "ty_sacceptu(%0)" : "ty_saccept(%0)", ops, 1);
        return un ? pair(T_USOCK, T_STR) : pair(T_SOCK, addr_t());
    }
    if (!strcmp(m, "send") || !strcmp(m, "sendall")) {
        args(n, ops, 1, 1, 1, m, 0);
        need(n, ops[1].t, T_BYTES, m);
        callf(o, m[4] ? "ty_ssendall(%0, %1)" : "ty_ssend(%0, %1)", ops, 2);
        return m[4] ? T_NONE : T_INT;
    }
    if (!strcmp(m, "sendto")) {
        args(n, ops, 1, 2, 2, m, 0);
        need(n, ops[1].t, T_BYTES, m);
        if (un) need(n, ops[2].t, T_STR, "a unix socket's address (a path)");
        else needaddr(n, ops[2].t, m);
        callf(o, un ? "ty_ssendtou(%0, %1, %2)" : "ty_ssendto(%0, %1, %2)", ops, 3);
        return T_INT;
    }
    if (!strcmp(m, "recv") || !strcmp(m, "recvfrom")) {
        args(n, ops, 1, 1, 1, m, 0);
        needint(n, ops[1].t, m);
        callf(o, m[4] ? (un ? "ty_srecvfromu(%0, %1)" : "ty_srecvfrom(%0, %1)") : "ty_srecv(%0, %1)", ops, 2);
        return m[4] ? pair(T_BYTES, un ? T_STR : addr_t()) : T_BYTES;
    }
    if (!strcmp(m, "settimeout")) {
        if (n->b && n->b->k == N_NONE && !n->b->next) { callf(o, "ty_ssettimeout(%0, -1)", ops, 1); return T_NONE; }
        args(n, ops, 1, 1, 1, m, 0);
        needint(n, ops[1].t, "settimeout() (whole seconds or None in Tryton v1)");
        callf(o, "ty_ssettimeout(%0, %1)", ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "setsockopt")) {
        args(n, ops, 1, 3, 3, m, 0);
        for (int i = 1; i <= 3; i++) needint(n, ops[i].t, m);
        callf(o, "ty_ssetsockopt(%0, %1, %2, %3)", ops, 4);
        return T_NONE;
    }
    if (!strcmp(m, "getsockname") || !strcmp(m, "getpeername")) {
        args(n, ops, 1, 0, 0, m, 0);
        if (un) { callf(o, m[3] == 's' ? "ty_snameu(%0, 0)" : "ty_snameu(%0, 1)", ops, 1); return T_STR; }
        callf(o, m[3] == 's' ? "ty_sname(%0, 0)" : "ty_sname(%0, 1)", ops, 1);
        return addr_t();
    }
    if (!strcmp(m, "shutdown")) {
        args(n, ops, 1, 1, 1, m, 0);
        needint(n, ops[1].t, m);
        callf(o, "ty_sshutdown(%0, %1)", ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "fileno")) { args(n, ops, 1, 0, 0, m, 0); callf(o, "ty_sfileno(%0)", ops, 1); return T_INT; }
    if (!strcmp(m, "close")) { args(n, ops, 1, 0, 0, m, 0); callf(o, "ty_sclose(%0)", ops, 1); return T_NONE; }
    err(n->line, "socket has no method '%s' in Tryton v1", m);
    return 0;
}
