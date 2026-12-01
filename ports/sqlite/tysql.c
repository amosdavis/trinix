/* tysql.c - Tryton's sqlite3 module (docs/TRYTON-LIB.md "sqlite3") on
 * the SQLite port. It is in libsqlite3.a with the library itself, which
 * ty links into programs that import sqlite3.
 *
 * As CPython's sqlite3 with its default (legacy) transaction control:
 * an INSERT, UPDATE, DELETE or REPLACE outside a transaction opens one
 * with BEGIN, commit() and rollback() end it, close() does not commit,
 * executescript() commits first, and `with con:` commits or rolls back.
 * The errors are CPython's classes with SQLite's messages.
 *
 * Values: SQLite speaks UTF-8 bytes and a str is code points, so the
 * SQL, bound text, column text and messages go through the runtime's
 * encode() and decode(). A row comes back as the type the program
 * asks for (its type code, as json.loads): int for INTEGER, str for
 * TEXT, bytes for BLOB; NULL (None) and REAL (float) have no Tryton
 * type in v1, and they stop the program, as a mismatch does.
 *
 * Memory: a connection and a cursor are blocks of the collector with a
 * finalizer (the statement, the database handle). Bound values are
 * copied by SQLite (SQLITE_TRANSIENT): its heap is not a root. */
#include "sqlite3.h"
#include <string.h>
#include <tryton.h>

struct TyQCon { sqlite3 *db; long closed; };
struct TyQCur {
    TyQCon *con;
    sqlite3_stmt *st;
    long row;                   /* st has a row ready (stepped) */
    long rowcount, lastrowid, haslast, closed;
};

#define WORD_MAX 3812798742493L

/* ---- errors ---- */

static char *cls_of(int rc)
{
    switch (rc & 255) {
    case SQLITE_INTERNAL: case SQLITE_NOTFOUND: return "InternalError";
    case SQLITE_ERROR: case SQLITE_PERM: case SQLITE_ABORT: case SQLITE_BUSY: case SQLITE_LOCKED:
    case SQLITE_READONLY: case SQLITE_INTERRUPT: case SQLITE_IOERR: case SQLITE_FULL:
    case SQLITE_CANTOPEN: case SQLITE_PROTOCOL: case SQLITE_EMPTY: case SQLITE_SCHEMA:
        return "OperationalError";
    case SQLITE_CORRUPT: return "DatabaseError";
    case SQLITE_TOOBIG: return "DataError";
    case SQLITE_CONSTRAINT: case SQLITE_MISMATCH: return "IntegrityError";
    case SQLITE_MISUSE: case SQLITE_RANGE: return "InterfaceError";
    }
    return "DatabaseError";
}

/* UTF-8 from SQLite as a str */
static char *from_utf8(const char *s, long n)
{
    if (n < 0) n = strlen(s);
    TyBytes *b = ty_bnew(n);
    for (long i = 0; i < n; i++) b->v[i] = (unsigned char)(s[i] & 255);
    return ty_bdecode(b, "utf-8");
}

static void raise_cls(char *cls, char *msg)
{
    ty_raise(ty_exnew(cls, msg, ty_repr((long)msg, "s")));
}

static void raise_db(sqlite3 *db, int rc)
{
    if ((rc & 255) == SQLITE_NOMEM) ty_raise(ty_exnew("MemoryError", "", ""));
    raise_cls(cls_of(rc), from_utf8(sqlite3_errmsg(db), -1));
}

static void open_con(TyQCon *c)
{
    if (c->closed) raise_cls("ProgrammingError", "Cannot operate on a closed database.");
}

static void open_cur(TyQCur *k)
{
    if (k->closed) raise_cls("ProgrammingError", "Cannot operate on a closed cursor.");
    open_con(k->con);
}

/* ---- connections ---- */

static void con_fin(void *p)
{
    TyQCon *c = p;
    if (!c->closed && c->db) sqlite3_close_v2(c->db);
    c->closed = 1;
}

TyQCon *ty_qconnect(char *path)
{
    TyQCon *c = ty_gcfin(sizeof(TyQCon), con_fin);
    /* the name as trinix's file names are: code points, one per tryte */
    int rc = sqlite3_open_v2(path, &c->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, 0);
    if (rc != SQLITE_OK) {
        char *m = c->db ? from_utf8(sqlite3_errmsg(c->db), -1) : "unable to open database file";
        if (c->db) sqlite3_close_v2(c->db);
        c->closed = 1;
        raise_cls("OperationalError", m);
    }
    return c;
}

/* one statement that returns nothing: BEGIN, COMMIT, ROLLBACK */
static void run(TyQCon *c, char *sql)
{
    sqlite3_stmt *st = 0;
    int rc = sqlite3_prepare_v2(c->db, sql, -1, &st, 0);
    if (rc == SQLITE_OK) rc = sqlite3_step(st);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        int e = sqlite3_extended_errcode(c->db);
        sqlite3_finalize(st);
        raise_db(c->db, e);
    }
    sqlite3_finalize(st);
}

long ty_qcommit(TyQCon *c)
{
    open_con(c);
    if (!sqlite3_get_autocommit(c->db)) run(c, "COMMIT");
    return 0;
}

long ty_qrollback(TyQCon *c)
{
    open_con(c);
    if (!sqlite3_get_autocommit(c->db)) run(c, "ROLLBACK");
    return 0;
}

long ty_qclose(TyQCon *c)
{
    if (!c->closed) {
        sqlite3_close_v2(c->db);
        c->closed = 1;
    }
    return 0;
}

long ty_qtotal(TyQCon *c) { open_con(c); return sqlite3_total_changes(c->db); }
long ty_qintx(TyQCon *c) { open_con(c); return !sqlite3_get_autocommit(c->db); }

/* with con: commit when the body ends, roll back when it raises */
long ty_qexit(TyQCon *c, long ok)
{
    if (ok) ty_qcommit(c);
    else if (!c->closed && !sqlite3_get_autocommit(c->db)) run(c, "ROLLBACK");
    return 0;
}

/* ---- cursors ---- */

static void cur_fin(void *p)
{
    TyQCur *k = p;
    if (k->st) sqlite3_finalize(k->st);
    k->st = 0;
}

TyQCur *ty_qcursor(TyQCon *c)
{
    open_con(c);
    TyQCur *k = ty_gcfin(sizeof(TyQCur), cur_fin);
    k->con = c;
    k->rowcount = -1;
    return k;
}

long ty_qcurclose(TyQCur *k)
{
    cur_fin(k);
    k->row = 0;
    k->closed = 1;
    return 0;
}

/* after white space and comments, as SQLite skips them */
static const char *skip(const char *s)
{
    for (;;) {
        while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r' || *s == '\f') s++;
        if (s[0] == '-' && s[1] == '-') { while (*s && *s != '\n') s++; continue; }
        if (s[0] == '/' && s[1] == '*') {
            s += 2;
            while (*s && !(s[0] == '*' && s[1] == '/')) s++;
            if (*s) s += 2;
            continue;
        }
        return s;
    }
}

static int word(const char *s, char *w)
{
    long n = strlen(w), i;
    for (i = 0; i < n; i++) {
        long c = s[i] & 255;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c != w[i]) return 0;
    }
    return !((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || s[n] == '_');
}

/* CPython's is_dml: the first keyword is INSERT, UPDATE, DELETE or REPLACE */
static int is_dml(const char *s)
{
    s = skip(s);
    return word(s, "INSERT") || word(s, "UPDATE") || word(s, "DELETE") || word(s, "REPLACE");
}

static char *utf8(char *s)
{
    TyBytes *b = ty_sencode(s, "utf-8");
    char *u = ty_gcleaf(b->len + 1);
    for (long i = 0; i < b->len; i++) u[i] = (char)b->v[i];
    u[b->len] = 0;
    return u;
}

/* the parameters: a tuple or list of int, bool, str and bytes (tc) */
static void bind(TyQCur *k, TyList *p, char *tc)
{
    sqlite3_stmt *st = k->st;
    long want = sqlite3_bind_parameter_count(st), got = p ? p->len : 0;
    if (want != got) {
        char *m = ty_scatn(5, "Incorrect number of bindings supplied. The current statement uses ",
                           ty_str(want, "i"), ", and there are ", ty_str(got, "i"), " supplied.");
        raise_cls("ProgrammingError", m);
    }
    int tuple = tc && *tc == '(';
    char *e = tc ? tc + 1 : 0;
    for (long i = 0; i < got; i++) {
        long v = p->v[i];
        int rc;
        if (*e == 'i' || *e == 'b') rc = sqlite3_bind_int64(st, (int)i + 1, v);
        else if (*e == 's') {
            TyBytes *b = ty_sencode((char *)v, "utf-8");
            rc = sqlite3_bind_text(st, (int)i + 1, (char *)b->v, (int)b->len, SQLITE_TRANSIENT);
        } else rc = sqlite3_bind_blob(st, (int)i + 1, ((TyBytes *)v)->v, (int)((TyBytes *)v)->len, SQLITE_TRANSIENT);
        if (rc != SQLITE_OK) raise_db(k->con->db, rc);
        if (tuple) e = ty_tcnext(e);
    }
}

/* one step: a row (1), done (0), or the error raised */
static long step(TyQCur *k)
{
    int rc = sqlite3_step(k->st);
    if (rc == SQLITE_ROW) return 1;
    if (rc == SQLITE_DONE) return 0;
    int e = sqlite3_extended_errcode(k->con->db);
    sqlite3_reset(k->st);
    raise_db(k->con->db, e);
    return 0;
}

static void prepare(TyQCur *k, char *sql)
{
    TyQCon *c = k->con;
    const char *tail = 0;
    char *u = utf8(sql);
    cur_fin(k);
    k->row = 0;
    int rc = sqlite3_prepare_v2(c->db, u, -1, &k->st, &tail);
    if (rc != SQLITE_OK) raise_db(c->db, sqlite3_extended_errcode(c->db));
    if (tail && *skip(tail)) {
        cur_fin(k);
        raise_cls("ProgrammingError", "You can only execute one statement at a time.");
    }
    if (!k->st) return;                                     /* only a comment */
    if (is_dml(u) && sqlite3_get_autocommit(c->db)) run(c, "BEGIN ");
}

TyQCur *ty_qexec(TyQCur *k, char *sql, TyList *p, char *tc)
{
    open_cur(k);
    prepare(k, sql);
    k->rowcount = -1;
    if (k->st) {
        int dml = is_dml(sql);
        bind(k, p, tc);
        k->row = step(k);
        if (dml) k->rowcount = sqlite3_changes(k->con->db);
    }
    k->lastrowid = sqlite3_last_insert_rowid(k->con->db);
    k->haslast = 1;
    return k;
}

/* executemany(sql, seq): each element of seq (a list of parameter
 * tuples, tc its type code) in turn */
TyQCur *ty_qexecmany(TyQCur *k, char *sql, TyList *seq, char *tc)
{
    open_cur(k);
    prepare(k, sql);
    int dml = is_dml(sql);
    k->rowcount = dml ? 0 : -1;
    for (long i = 0; k->st && i < seq->len; i++) {
        if (i) { sqlite3_reset(k->st); sqlite3_clear_bindings(k->st); }
        bind(k, (TyList *)seq->v[i], tc + 1);
        if (step(k)) raise_cls("ProgrammingError", "executemany() can only execute DML statements.");
        if (dml) k->rowcount += sqlite3_changes(k->con->db);
    }
    k->row = 0;
    return k;
}

/* executescript(sql): commit what is pending, then each statement */
TyQCur *ty_qscript(TyQCur *k, char *sql)
{
    open_cur(k);
    TyQCon *c = k->con;
    cur_fin(k);
    k->row = 0;
    if (!sqlite3_get_autocommit(c->db)) run(c, "COMMIT");
    const char *s = utf8(sql);
    while (*skip(s)) {
        sqlite3_stmt *st = 0;
        const char *tail = 0;
        int rc = sqlite3_prepare_v2(c->db, s, -1, &st, &tail);
        if (rc == SQLITE_OK && st) {
            while ((rc = sqlite3_step(st)) == SQLITE_ROW) {}
            if (rc == SQLITE_DONE) rc = SQLITE_OK;
        }
        if (rc != SQLITE_OK) {
            int e = sqlite3_extended_errcode(c->db);
            sqlite3_finalize(st);
            raise_db(c->db, e);
        }
        sqlite3_finalize(st);
        s = tail;
    }
    return k;
}

TyQCur *ty_qcexec(TyQCon *c, char *sql, TyList *p, char *tc) { return ty_qexec(ty_qcursor(c), sql, p, tc); }
TyQCur *ty_qcexecmany(TyQCon *c, char *sql, TyList *seq, char *tc) { return ty_qexecmany(ty_qcursor(c), sql, seq, tc); }
TyQCur *ty_qcscript(TyQCon *c, char *sql) { return ty_qscript(ty_qcursor(c), sql); }

long ty_qrowcount(TyQCur *k) { return k->rowcount; }

long ty_qlastrowid(TyQCur *k)
{
    if (!k->haslast) ty_fatal("TypeError", "sqlite3: lastrowid is None before an execute(), and Tryton v1 has no None");
    return k->lastrowid;
}

/* ---- rows ---- */

static int col;                     /* the column being read, for stop() */

static void stop(char *what, char *tc)
{
    char *want = *tc == 'i' ? "int" : *tc == 's' ? "str" : *tc == 'y' ? "bytes" : "tuple";
    ty_fatal("TypeError", ty_scatn(6, "sqlite3: column ", ty_str(col + 1, "i"), " of the row is ", what,
                                   ", where the program's type has ", want));
}

static long column(sqlite3_stmt *st, int i, char *tc)
{
    int t = sqlite3_column_type(st, i);
    col = i;
    if (t == SQLITE_NULL) stop("NULL (None, which Tryton v1 does not have)", tc);
    if (t == SQLITE_FLOAT) stop("a REAL (float, which Tryton v1 does not have)", tc);
    if (*tc == 'i') {
        if (t != SQLITE_INTEGER) stop(t == SQLITE_TEXT ? "TEXT (str)" : "a BLOB (bytes)", tc);
        sqlite3_int64 v = sqlite3_column_int64(st, i);
        if (v > WORD_MAX || v < -WORD_MAX) ty_fatal("OverflowError", "sqlite3: an INTEGER beyond a Tryton int (3^27)");
        return (long)v;
    }
    if (*tc == 's') {
        if (t != SQLITE_TEXT) stop(t == SQLITE_INTEGER ? "an INTEGER (int)" : "a BLOB (bytes)", tc);
        const unsigned char *s = sqlite3_column_text(st, i);
        return (long)from_utf8((const char *)s, sqlite3_column_bytes(st, i));
    }
    if (t != SQLITE_BLOB) stop(t == SQLITE_INTEGER ? "an INTEGER (int)" : "TEXT (str)", tc);
    long n = sqlite3_column_bytes(st, i);
    const unsigned char *p = sqlite3_column_blob(st, i);
    TyBytes *b = ty_bnew(n);
    for (long j = 0; j < n; j++) b->v[j] = p[j] & 255;
    return (long)b;
}

/* the current row as tc, a tuple's code "(...)"; then the next step */
static TyList *row(TyQCur *k, char *tc)
{
    sqlite3_stmt *st = k->st;
    long n = sqlite3_column_count(st), want = 0;
    for (char *e = tc + 1; *e != ')'; e = ty_tcnext(e)) want++;
    if (n != want)
        ty_fatal("TypeError", ty_scatn(5, "sqlite3: the row has ", ty_str(n, "i"), " columns, where the program's tuple has ",
                                       ty_str(want, "i"), ""));
    TyList *r = ty_lnew(n);
    char *e = tc + 1;
    for (long i = 0; i < n; i++, e = ty_tcnext(e)) ty_lappend(r, column(st, (int)i, e));
    k->row = step(k);
    return r;
}

TyList *ty_qfetchone(TyQCur *k, char *tc)
{
    open_cur(k);
    if (!k->row) ty_fatal("TypeError", "sqlite3: fetchone() found no row (None, which Tryton v1 does not have): use fetchall()");
    return row(k, tc);
}

/* fetchall() (n < 0) and fetchmany(n): a list of rows, tc "L(...)" */
TyList *ty_qfetch(TyQCur *k, long n, char *tc)
{
    open_cur(k);
    TyList *l = ty_lnew(0);
    while (k->row && (n < 0 || l->len < n)) ty_lappend(l, (long)row(k, tc + 1));
    return l;
}
