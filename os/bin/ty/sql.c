/* sql.c - Tryton's sqlite3 module (docs/TRYTON-LIB.md "sqlite3"). The
 * runtime is ports/sqlite/tysql.c, in libsqlite3.a with SQLite itself,
 * which ty links when a program imports sqlite3.
 *
 * Parameters are a tuple or list of int, bool, str and bytes; a row's
 * type comes from the context, as json.loads's does:
 *     rows: list[tuple[int, str]] = cur.fetchall() */
#include "ty.h"

Type t_qcon = { TY_QCON, 0 };
Type t_qcur = { TY_QCUR, 0 };
int uses_sqlite;

char *sqlite3_names[] = { "connect", "Connection", "Cursor", "Error", "DatabaseError", "OperationalError",
    "IntegrityError", "ProgrammingError", "InterfaceError", "DataError", "InternalError", "NotSupportedError", 0 };

static int sqlval(Type *t, int row)
{
    return t->k == TY_INT || t->k == TY_STR || t->k == TY_BYTES || (!row && t->k == TY_BOOL);
}

/* parameters: a tuple or list of values */
static void params(Node *n, Type *t)
{
    if (t->k == TY_TUPLE) {
        for (int i = 0; i < t->n; i++)
            if (!sqlval(t->el[i], 0)) err(n->line, "sqlite3 parameters are int, bool, str and bytes in Tryton v1, not %s", tname(t->el[i]));
        return;
    }
    if (t->k == TY_LIST && sqlval(t->e, 0)) return;
    err(n->line, "sqlite3 parameters are a tuple or list (of int, bool, str, bytes) in Tryton v1, not %s", tname(t));
}

/* a row: tuple[...] of int, str, bytes */
static void rowtype(Node *n, Type *t, char *f)
{
    if (t->k != TY_TUPLE)
        err(n->line, "sqlite3 gives a row as a tuple: write e.g. row: tuple[int, str] = cur.%s()", f);
    for (int i = 0; i < t->n; i++) {
        if (t->el[i]->k == TY_BOOL) err(n->line, "sqlite3 gives a bool column back as an int (CPython): use int%s", "");
        if (!sqlval(t->el[i], 1)) err(n->line, "a sqlite3 column is int, str or bytes in Tryton v1 (NULL and REAL are not), not %s", tname(t->el[i]));
    }
}

static char *code(Type *t)
{
    tc_eqonly = 1;
    char *c = tcode(t);
    tc_eqonly = 0;
    return c;
}

Type *sql_call(char *f, Node *n, Buf *o)
{
    Op ops[1];
    if (strcmp(f, "connect")) err(n->line, "sqlite3.%s is not a function", f);
    int nkw, na = countargs(n->b, &nkw);
    if (nkw) err(n->line, "sqlite3.connect() takes no keyword arguments in Tryton v1%s", "");
    nargs(n, f, na, 1, 1);
    gop(&ops[0], n->b, 0);
    need(n, ops[0].t, T_STR, "sqlite3.connect()");
    callf(o, "ty_qconnect(%0)", ops, 1);
    return T_QCON;
}

/* execute(sql, params=()), executemany(sql, seq), executescript(sql):
 * fn is the runtime's name for a connection's or a cursor's */
static Type *exec(Node *n, Op *ops, Buf *o, int con)
{
    char *m = n->a->s;
    int nkw, na = countargs(n->b, &nkw), i = 1;
    if (nkw) err(n->line, "%s() takes no keyword arguments in Tryton v1", m);
    int many = !strcmp(m, "executemany"), script = !strcmp(m, "executescript");
    nargs(n, m, na, script || many ? 1 + many : 1, script ? 1 : 2);
    for (Node *a = n->b; a; a = a->next) gop(&ops[i++], a, 0);
    need(n, ops[1].t, T_STR, m);
    Buf *f = newbuf();
    bput(f, con ? "ty_qc" : "ty_q");
    if (script) { bput(f, "script(%0, %1)"); callf(o, bstr(f), ops, 2); return T_QCUR; }
    if (many) {
        Type *t = ops[2].t;
        if (t->k != TY_LIST) err(n->line, "executemany() takes a list of parameter tuples in Tryton v1, not %s", tname(t));
        params(n, t->e);
        bput(f, "execmany(%0, %1, %2, ");
        bput(f, code(t));
        bput(f, ")");
        callf(o, bstr(f), ops, 3);
        return T_QCUR;
    }
    if (na == 2) {
        params(n, ops[2].t);
        bput(f, "exec(%0, %1, %2, ");
        bput(f, code(ops[2].t));
        bput(f, ")");
        callf(o, bstr(f), ops, 3);
    } else {
        bput(f, "exec(%0, %1, 0, \"\")");
        callf(o, bstr(f), ops, 2);
    }
    return T_QCUR;
}

static void noargs(Node *n, char *m)
{
    int nkw, na = countargs(n->b, &nkw);
    if (nkw || na) err(n->line, "%s() takes no arguments in Tryton v1", m);
}

Type *sql_method(Node *n, Op *ops, Buf *o)
{
    char *m = n->a->s;
    Type *want = call_want;
    int con = ops[0].t->k == TY_QCON;
    if (!strncmp(m, "execute", 7) && (!m[7] || !strcmp(m + 7, "many") || !strcmp(m + 7, "script")))
        return exec(n, ops, o, con);
    if (!strcmp(m, "close")) { noargs(n, m); callf(o, con ? "ty_qclose(%0)" : "ty_qcurclose(%0)", ops, 1); return T_NONE; }
    if (con) {
        if (!strcmp(m, "cursor")) { noargs(n, m); callf(o, "ty_qcursor(%0)", ops, 1); return T_QCUR; }
        if (!strcmp(m, "commit")) { noargs(n, m); callf(o, "ty_qcommit(%0)", ops, 1); return T_NONE; }
        if (!strcmp(m, "rollback")) { noargs(n, m); callf(o, "ty_qrollback(%0)", ops, 1); return T_NONE; }
        err(n->line, "a sqlite3.Connection has cursor(), execute(), executemany(), executescript(), commit(), rollback() and close() in Tryton v1, not %s()", m);
    }
    if (!strcmp(m, "fetchone") || !strcmp(m, "fetchall") || !strcmp(m, "fetchmany")) {
        int nkw, na = countargs(n->b, &nkw);
        if (!want) err(n->line, m[5] == 'o' ? "%s() needs the type of its result: write e.g. row: tuple[int, str] = cur.fetchone()"
                                             : "%s() needs the type of its result: write e.g. rows: list[tuple[int, str]] = cur.fetchall()", m);
        if (m[5] == 'o') {
            noargs(n, m);
            rowtype(n, want, m);
            unbox_open(o, want);
            Buf *f = newbuf();
            bput(f, "ty_qfetchone(%0, ");
            bput(f, code(want));
            bput(f, ")");
            callf(o, bstr(f), ops, 1);
            bput(o, ")");
            return want;
        }
        if (want->k != TY_LIST) err(n->line, "%s() gives a list of rows: write e.g. rows: list[tuple[int, str]] = cur.fetchall()", m);
        rowtype(n, want->e, m);
        if (nkw) err(n->line, "%s() takes no keyword arguments in Tryton v1", m);
        Buf *f = newbuf();
        if (m[5] == 'a') { noargs(n, m); bput(f, "ty_qfetch(%0, -1, "); }
        else {
            nargs(n, m, na, 0, 1);
            if (na) { gop(&ops[1], n->b, 0); needint(n, ops[1].t, "fetchmany()"); bput(f, "ty_qfetch(%0, %1, "); }
            else bput(f, "ty_qfetch(%0, 1, ");          /* arraysize */
        }
        bput(f, code(want));
        bput(f, ")");
        callf(o, bstr(f), ops, 1 + (m[5] == 'm' && na));
        return want;
    }
    err(n->line, "a sqlite3.Cursor has execute(), executemany(), executescript(), fetchone(), fetchall(), fetchmany() and close() in Tryton v1, not %s()", m);
    return 0;
}

Type *sql_attr(Node *n, Op *ops, Buf *o)
{
    if (ops[0].t->k == TY_QCON) {
        if (!strcmp(n->s, "total_changes")) { callf(o, "ty_qtotal(%0)", ops, 1); return T_INT; }
        if (!strcmp(n->s, "in_transaction")) { callf(o, "ty_qintx(%0)", ops, 1); return T_BOOL; }
        err(n->line, "a sqlite3.Connection has total_changes and in_transaction in Tryton v1, not '%s'", n->s);
    }
    if (!strcmp(n->s, "rowcount")) { callf(o, "ty_qrowcount(%0)", ops, 1); return T_INT; }
    if (!strcmp(n->s, "lastrowid")) { callf(o, "ty_qlastrowid(%0)", ops, 1); return T_INT; }
    err(n->line, "a sqlite3.Cursor has rowcount and lastrowid in Tryton v1, not '%s'", n->s);
    return 0;
}
