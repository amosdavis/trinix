/* dict.c - dict[K, V] and set[T] in Tryton (docs/TRYTON.md). Both
 * are a TyDict * (os/lib/tydict.c): entries in insertion order, as
 * CPython's dicts keep them. d.keys(), d.values() and d.items() are
 * views: the TyDict itself, typed TY_VIEW, so they see later changes
 * as CPython's views do. A set's order is CPython's hash order, which
 * Tryton cannot reproduce: printing or iterating a set is a
 * compile-time error (sorted(s) is the way). */
#include "ty.h"

static int hashable(Type *t)
{
    if (t->k == TY_INT || t->k == TY_BOOL || t->k == TY_STR || t->k == TY_BYTES) return 1;
    if (t->k == TY_TUPLE) {
        for (int i = 0; i < t->n; i++) if (!hashable(t->el[i])) return 0;
        return 1;
    }
    return 0;
}

static char *pyname(Type *t)
{
    if (t->k == TY_LIST) return "list";
    if (t->k == TY_DICT) return "dict";
    if (t->k == TY_SET) return "set";
    if (t->k == TY_TUPLE) return "tuple";
    return tname(t);
}

static void needhash(Type *t, char *what)
{
    if (hashable(t)) return;
    char *m = xalloc(strlen(what) + 120);
    sprintf(m, "unhashable type: '%%s' (%s must be int, bool, str, bytes or a tuple of them in Tryton v1)", what);
    err(curline, m, pyname(t));
}

Type *mkdict(Type *k, Type *v)
{
    nomodel(k);
    nomodel(v);
    needhash(k, "a dict key");
    if (v->k == TY_NONE) err(curline, "a dict cannot hold None in Tryton v1%s", "");
    Type *t = xalloc(sizeof(Type));
    t->k = TY_DICT;
    t->key = k;
    t->e = v;
    return t;
}

Type *mkset(Type *e)
{
    nomodel(e);
    needhash(e, "a set element");
    Type *t = xalloc(sizeof(Type));
    t->k = TY_SET;
    t->e = e;
    return t;
}

static Type *mkview(Type *d, int kind)
{
    Type *t = xalloc(sizeof(Type));
    t->k = TY_VIEW;
    t->e = d;
    t->n = kind;
    return t;
}

int isdict(Type *t) { return t->k == TY_DICT || t->k == TY_SET || t->k == TY_VIEW; }

int ordered(Type *t)
{
    if (t->k == TY_INT || t->k == TY_BOOL || t->k == TY_STR || t->k == TY_BYTES) return 1;
    if (t->k == TY_LIST) return ordered(t->e);
    if (t->k == TY_TUPLE) {
        for (int i = 0; i < t->n; i++) if (!ordered(t->el[i])) return 0;
        return 1;
    }
    return 0;
}

static Type *pair(Type *a, Type *b)
{
    Type **el = xalloc(2 * sizeof(Type *));
    el[0] = a;
    el[1] = b;
    return mktuple(el, 2);
}

Type *velem(Type *t)
{
    if (t->k == TY_DICT || t->k == TY_SET) return t->k == TY_DICT ? t->key : t->e;
    if (t->n == 0) return t->e->key;
    if (t->n == 1) return t->e->e;
    return pair(t->e->key, t->e->e);
}

/* the table's own type code: objects compare by identity in it */
static char *dtc(Type *t)
{
    tc_eqonly = 1;
    char *c = tcode(t);
    tc_eqonly = 0;
    return c;
}

/* a key of type t for a table with keys k. Not a bool for an int:
 * CPython would keep True as the key and print it so */
static void needkey(Node *n, Type *t, Type *k, char *what) { need(n, t, k, what); }

static Type *display(Node *n, Buf *o, Type *want, int isset)
{
    int cnt = 0, per = isset ? 1 : 2;
    for (Node *p = n->a; p; p = p->next) cnt++;
    Type *kt = 0, *vt = 0;
    if (want && want->k == (isset ? TY_SET : TY_DICT)) { kt = isset ? want->e : want->key; vt = isset ? 0 : want->e; }
    Op *ops = xalloc((cnt * per + 1) * sizeof(Op));
    int i = 0;
    for (Node *p = n->a; p; p = p->next) {
        Node *k = isset ? p : p->a;
        gop(&ops[i], k, kt);
        if (!kt) kt = ops[i].t;
        else needkey(k, ops[i].t, kt, isset ? "set element" : "dict key");
        i++;
        if (isset) continue;
        gop(&ops[i], p->b, vt);
        if (!vt) vt = ops[i].t;
        else need(p->b, ops[i].t, vt, "dict value");
        i++;
    }
    Type *t = isset ? mkset(kt) : mkdict(kt, vt);
    Buf *pre = newbuf();
    hoist(ops, i, pre);
    bput(o, "(");
    bput(o, bstr(pre));
    bput(o, "ty_dlit(");
    bput(o, dtc(t));
    bput(o, ", ");
    bputn(o, cnt);
    for (int j = 0; j < i; j++) { bput(o, ", "); boxed(o, &ops[j]); }
    bput(o, "))");
    return t;
}

Type *dictlit(Node *n, Buf *o, Type *want)
{
    if (!n->a) {
        if (want && want->k == TY_SET) err(n->line, "{} is an empty dict in Python; an empty set is set()%s", "");
        if (!want || want->k != TY_DICT) err(n->line, "an empty dict needs a type: write e.g. d: dict[str, int] = {}%s", "");
        bput(o, "ty_dnew(");
        bput(o, dtc(want));
        bput(o, ")");
        return want;
    }
    return display(n, o, want, 0);
}

Type *setlit(Node *n, Buf *o, Type *want) { return display(n, o, want, 1); }

/* d[k] */
Type *dict_index(Node *n, Op *ops, Buf *o)
{
    Type *t = ops[0].t;
    if (t->k != TY_DICT) err(n->line, "'%s' object is not subscriptable", tname(t));
    gop(&ops[1], n->b, t->key);
    needkey(n, ops[1].t, t->key, "dict key");
    unbox_open(o, t->e);
    callf(o, "ty_dget(%0, %b1)", ops, 2);
    bput(o, ")");
    return t->e;
}

/* d[k] = v; ops[0] is d */
void dict_set(Node *tg, Op *ops, Op *v, Buf *o)
{
    Type *t = ops[0].t;
    gop(&ops[1], tg->b, t->key);
    needkey(tg, ops[1].t, t->key, "dict key");
    need(tg, v->t, t->e, "dict value");
    if (impure(tg->a) || impure(tg->b)) {
        for (int i = 0; i < 2; i++) {
            char *tm = settemp(o, bstr(ops[i].b), ops[i].t);
            ops[i].b = newbuf();
            bput(ops[i].b, tm);
            ops[i].n = 0;
        }
    }
    ops[2] = *v;
    ops[2].n = 0;
    Buf *b = newbuf();
    callf(b, t->n == 1 ? "ty_setenv(%1, %2)" : "ty_dset(%0, %b1, %b2)", ops, 3);
    emit(o, bstr(b), ";", 0);
}

/* d[k] op= v: d and k once, then d[k], then v, as Python does */
void dict_aug(Node *n, char *op, Op *d, Buf *o)
{
    Node *tg = n->a;
    Type *t = d->t;
    Op k, v;
    if (t->n == 1) err(n->line, "os.environ[k] %s v is not in Tryton v1 (write os.environ[k] = ...)", n->s);
    gop(&k, tg->b, t->key);
    needkey(tg, k.t, t->key, "dict key");
    char *l = settemp(o, bstr(d->b), t);
    char *kt = settemp(o, bstr(k.b), k.t);
    k.b = newbuf();
    bput(k.b, kt);
    k.n = 0;
    Buf *kb = newbuf();
    boxed(kb, &k);
    Buf *gb = newbuf();
    unbox_open(gb, t->e);
    bput(gb, "ty_dget(");
    bput(gb, l);
    bput(gb, ", ");
    bput(gb, bstr(kb));
    bput(gb, "))");
    aug_value(n, op, settemp(o, bstr(gb), t->e), t->e, &v, o);
    need(n, v.t, t->e, "dict value");
    Buf *b = newbuf();
    bput(b, "ty_dset(");
    bput(b, l);
    bput(b, ", ");
    bput(b, bstr(kb));
    bput(b, ", ");
    boxed(b, &v);
    bput(b, ")");
    emit(o, bstr(b), ";", 0);
}

/* x in d, x in s, x in d.keys() / values() / items() */
void dict_in(Node *n, int neg, Op *x, Op *y, Buf *o)
{
    Type *b = y->t, *a = x->t;
    int kind = b->k == TY_VIEW ? b->n : 0;
    Type *d = b->k == TY_VIEW ? b->e : b;
    Type *k = d->k == TY_SET ? d->e : d->key;
    bput(o, neg ? "(!" : "(");
    if (kind == 1) {
        need(n, a, d->e, "'in' a dict's values");
        bput(o, "ty_dvhas(");
    } else if (kind == 2) {
        need(n, a, pair(d->key, d->e), "'in' a dict's items");
        bput(o, "ty_dihas(");
    } else {
        needkey(n, a, k, "'in'");
        bput(o, "ty_dhas(");
    }
    bput(o, bstr(y->b));
    bput(o, ", ");
    if (kind == 2) bput(o, bstr(x->b));
    else boxed(o, x);
    bput(o, "))");
}

static void noargs(Node *n, char *m, int na) { nargs(n, m, na, 0, 0); }

/* a set, or a list made one, as the argument of a set method */
static void setarg(Node *n, Op *op, Type *t)
{
    if (teq(op->t, t)) return;
    if (op->t->k == TY_LIST && teq(op->t->e, t->e)) {
        Buf *b = newbuf();
        bput(b, "ty_sfromlist(");
        bput(b, dtc(t));
        bput(b, ", ");
        bput(b, bstr(op->b));
        bput(b, ")");
        op->b = b;
        op->t = t;
        return;
    }
    need(n, op->t, t, "set argument");
}

static Type *set_method(Node *n, char *m, Op *ops, int na, Buf *o)
{
    Type *t = ops[0].t;
    Node *a1 = n->b;
    if (!strcmp(m, "add") || !strcmp(m, "discard") || !strcmp(m, "remove")) {
        nargs(n, m, na, 1, 1);
        gop(&ops[1], a1, t->e);
        needkey(n, ops[1].t, t->e, m);
        callf(o, m[0] == 'a' ? "ty_dset(%0, %b1, 0)" : m[0] == 'd' ? "ty_sdiscard(%0, %b1)" : "ty_sremove(%0, %b1)", ops, 2);
        return T_NONE;
    }
    if (!strcmp(m, "clear")) { noargs(n, m, na); callf(o, "ty_dclear(%0)", ops, 1); return T_NONE; }
    if (!strcmp(m, "copy")) { noargs(n, m, na); callf(o, "ty_dcopy(%0)", ops, 1); return t; }
    if (!strcmp(m, "pop")) err(n->line, "set.pop() takes an element in CPython's hash order: not in Tryton v1%s", "");
    char *op = !strcmp(m, "update") || !strcmp(m, "union") ? "'|'" : !strcmp(m, "intersection") ? "'&'" :
               !strcmp(m, "difference") ? "'-'" : !strcmp(m, "symmetric_difference") ? "'^'" : 0;
    if (op || !strcmp(m, "issubset") || !strcmp(m, "issuperset")) {
        nargs(n, m, na, 1, 1);
        gop(&ops[1], a1, t);
        setarg(n, &ops[1], t);
        Buf *f = newbuf();
        if (!op) bput(f, m[2] == 's' && m[3] == 'u' && m[4] == 'b' ? "ty_ssubset(%0, %1)" : "ty_ssubset(%1, %0)");
        else {
            bput(f, "ty_sop(%0, %1, ");
            bput(f, op);
            bput(f, m[0] == 'u' && m[1] == 'p' ? ", 1)" : ", 0)");
        }
        callf(o, bstr(f), ops, 2);
        return !op ? T_BOOL : m[0] == 'u' && m[1] == 'p' ? T_NONE : t;
    }
    err(n->line, "set has no method '%s' in Tryton v1", m);
    return 0;
}

/* methods of a dict or set; ops[0] is the object */
Type *dict_method(Node *n, Op *ops, Buf *o)
{
    char *m = n->a->s;
    int nkw, na = countargs(n->b, &nkw);
    Type *t = ops[0].t;
    Node *a1 = n->b, *a2 = a1 ? a1->next : 0;
    if (nkw) err(n->line, "keyword arguments are not in Tryton v1%s", "");
    if (t->k == TY_VIEW) err(n->line, "%s has no methods in Tryton v1", tname(t));
    if (t->k == TY_SET) return set_method(n, m, ops, na, o);
    Type *k = t->key, *v = t->e;
    if (t->n == 1 && strcmp(m, "get") && strcmp(m, "keys") && strcmp(m, "values") && strcmp(m, "items") && strcmp(m, "copy"))
        err(n->line, "os.environ.%s() is not in Tryton v1 (os.environ[k] = v and del os.environ[k] are)", m);
    if (!strcmp(m, "get") || !strcmp(m, "setdefault") || !strcmp(m, "pop")) {
        nargs(n, m, na, 1, 2);
        if (na == 1 && m[0] != 'p')
            err(n->line, "d.%s(k) may give None, which Tryton v1 cannot hold: give a default, d.get(k, x)", m);
        gop(&ops[1], a1, k);
        needkey(n, ops[1].t, k, m);
        if (na == 2) { gop(&ops[2], a2, v); need(n, ops[2].t, v, m); }
        unbox_open(o, v);
        if (m[0] == 'g') callf(o, "ty_dgetd(%0, %b1, %b2)", ops, 3);
        else if (m[0] == 's') callf(o, "ty_dsetdefault(%0, %b1, %b2)", ops, 3);
        else if (na == 1) callf(o, "ty_dpop(%0, %b1, 0, 0)", ops, 2);
        else callf(o, "ty_dpop(%0, %b1, %b2, 1)", ops, 3);
        bput(o, ")");
        return v;
    }
    if (!strcmp(m, "keys") || !strcmp(m, "values") || !strcmp(m, "items")) {
        noargs(n, m, na);
        callf(o, "%0", ops, 1);
        return mkview(t, m[0] == 'k' ? 0 : m[0] == 'v' ? 1 : 2);
    }
    if (!strcmp(m, "popitem")) { noargs(n, m, na); callf(o, "ty_dpopitem(%0)", ops, 1); return pair(k, v); }
    if (!strcmp(m, "clear")) { noargs(n, m, na); callf(o, "ty_dclear(%0)", ops, 1); return T_NONE; }
    if (!strcmp(m, "copy")) { noargs(n, m, na); callf(o, "ty_dcopy(%0)", ops, 1); return t->n == 1 ? mkdict(k, v) : t; }
    if (!strcmp(m, "update")) {
        nargs(n, m, na, 1, 1);
        gop(&ops[1], a1, t);
        need(n, ops[1].t, t, "update()");
        callf(o, "ty_dupdate(%0, %1)", ops, 2);
        return T_NONE;
    }
    err(n->line, "dict has no method '%s' in Tryton v1", m);
    return 0;
}

/* len, list, sorted, sum, dict, set of a dict, set or view (ops: the
 * arguments, evaluated) */
Type *dict_builtin(Node *n, char *f, Op *ops, int na, Buf *o, Type *want)
{
    Type *t = na ? ops[0].t : 0;
    if (!strcmp(f, "dict") || !strcmp(f, "set")) {
        int isset = f[0] == 's';
        nargs(n, f, na, 0, 1);
        if (!na) {
            if (!want || want->k != (isset ? TY_SET : TY_DICT))
                err(n->line, isset ? "an empty set needs a type: write e.g. s: set[str] = set()%s" :
                                     "an empty dict needs a type: write e.g. d: dict[str, int] = {}%s", "");
            bput(o, "ty_dnew(");
            bput(o, dtc(want));
            bput(o, ")");
            return want;
        }
        if (!isset) {
            if (t->k != TY_DICT) err(n->line, "dict() of a %s is not in Tryton v1", tname(t));
            callf(o, "ty_dcopy(%0)", ops, 1);
            return t;
        }
        if (t->k == TY_SET) { callf(o, "ty_dcopy(%0)", ops, 1); return t; }
        Type *s;
        Buf *fmt = newbuf();
        bput(fmt, "ty_sfromlist(");
        if (t->k == TY_LIST) { s = mkset(t->e); bput(fmt, dtc(s)); bput(fmt, ", %0)"); }
        else if (t->k == TY_STR) { s = mkset(T_STR); bput(fmt, dtc(s)); bput(fmt, ", ty_slist(%0))"); }
        else if (t->k == TY_DICT || (t->k == TY_VIEW && t->n != 1)) {
            s = mkset(velem(t));
            bput(fmt, dtc(s));
            bput(fmt, t->k == TY_VIEW && t->n == 2 ? ", ty_dlist(%0, 2))" : ", ty_dlist(%0, 0))");
        } else { err(n->line, "set() of a %s is not in Tryton v1", tname(t)); return 0; }
        callf(o, bstr(fmt), ops, 1);
        return s;
    }
    nargs(n, f, na, 1, 1);
    int what = t->k == TY_VIEW ? t->n : 0;
    Type *e = velem(t);
    if (!strcmp(f, "len")) { callf(o, "ty_dlen(%0)", ops, 1); return T_INT; }
    if (!strcmp(f, "list") || !strcmp(f, "sorted") || !strcmp(f, "sum")) {
        if (t->k == TY_SET && f[1] != 'o')
            err(n->line, "%s() of a set gives CPython's hash order: not in Tryton v1 (sorted(s) is)", f);
        Buf *fmt = newbuf();
        if (f[1] == 'o') {
            if (!ordered(e)) err(n->line, "sorted(): %s elements cannot be ordered", tname(e));
            bput(fmt, "ty_lsorted(");
        }
        if (f[1] == 'u') {
            if (!intlike(e)) err(n->line, "sum() needs ints%s", "");
            bput(fmt, "ty_lsum(");
        }
        bput(fmt, "ty_dlist(%0, ");
        bputn(fmt, what);
        bput(fmt, ")");
        if (f[1] == 'o') { bput(fmt, ", "); bput(fmt, tcode(e)); bput(fmt, ")"); }
        if (f[1] == 'u') bput(fmt, ")");
        callf(o, bstr(fmt), ops, 1);
        return f[1] == 'u' ? T_INT : mklist(e);
    }
    err(n->line, "%s() of a dict or set is not in Tryton v1", f);
    return 0;
}

/* for x in d / d.keys() / d.values() / d.items(): the entries in order */
void dict_for(Node *n, Op *it, Buf *o)
{
    Type *t = it->t;
    Node *tg = n->a;
    if (t->k == TY_SET) err(n->line, "iterating over a set gives CPython's hash order: iterate over sorted(s) in Tryton v1%s", "");
    int kind = t->k == TY_VIEW ? t->n : 0;
    Type *d = t->k == TY_VIEW ? t->e : t;
    char *c = settemp(o, bstr(it->b), t);
    char *n0 = newtemp(T_INT), *left = newtemp(T_INT), *k = newtemp(T_INT);
    indent(o);
    bput(o, n0); bput(o, " = ty_dlen("); bput(o, c); bput(o, ");\n");
    indent(o);
    bput(o, "for ("); bput(o, k); bput(o, " = 0, "); bput(o, left); bput(o, " = "); bput(o, n0);
    bput(o, "; ("); bput(o, k); bput(o, " = ty_dnext("); bput(o, c); bput(o, ", "); bput(o, k); bput(o, ", ");
    bput(o, n0); bput(o, ", "); bput(o, left); bput(o, ")) >= 0; "); bput(o, k); bput(o, "++, "); bput(o, left);
    bput(o, "--) {\n");
    depth++;
    Op key, val;
    key.n = val.n = 0;
    key.t = d->key;
    val.t = d->e;
    key.b = newbuf();
    val.b = newbuf();
    unbox_open(key.b, key.t);
    bput(key.b, c); bput(key.b, "->ent["); bput(key.b, k); bput(key.b, " * TY_DENT + 2])");
    unbox_open(val.b, val.t);
    bput(val.b, c); bput(val.b, "->ent["); bput(val.b, k); bput(val.b, " * TY_DENT + 3])");
    if (kind == 2 && tg->k == N_TUPLE && tg->a->next && !tg->a->next->next) {
        assign_to(tg->a, &key, o);              /* for k, v in d.items(): no tuple made */
        assign_to(tg->a->next, &val, o);
    } else {
        Op e;
        e.n = 0;
        if (kind == 0) e = key;
        else if (kind == 1) e = val;
        else {
            e.t = pair(d->key, d->e);
            e.b = newbuf();
            bput(e.b, "ty_lit(2, ");
            boxed(e.b, &key);
            bput(e.b, ", ");
            boxed(e.b, &val);
            bput(e.b, ")");
        }
        assign_to(tg, &e, o);
    }
    loopdepth++;
    gen_block(n->c, o);
    loopdepth--;
    depth--;
    emit(o, "}", 0, 0);
}

/* del d[k], del xs[i] */
void del_stmt(Node *n, Buf *o)
{
    Node *one = n->a->k == N_TUPLE ? n->a->a : n->a;
    for (Node *tg = one; tg; tg = n->a->k == N_TUPLE ? tg->next : 0) {
        Op ops[2];
        Buf *b = newbuf();
        if (tg->k == N_NAME) err(tg->line, "del of a variable is not in Tryton v1%s", "");
        if (tg->k != N_INDEX) err(tg->line, "del of this target is not in Tryton v1 (del d[k], del xs[i])%s", "");
        gop(&ops[0], tg->a, 0);
        Type *t = ops[0].t;
        if (t->k == TY_DICT) {
            gop(&ops[1], tg->b, t->key);
            needkey(tg, ops[1].t, t->key, "del");
            callf(b, t->n == 1 ? "ty_unsetenv(%1)" : "ty_ddel(%0, %b1)", ops, 2);
        } else if (t->k == TY_LIST) {
            gop(&ops[1], tg->b, 0);
            needint(tg, ops[1].t, "a list index");
            callf(b, "ty_ldel(%0, %1)", ops, 2);
        } else err(tg->line, "'%s' object doesn't support item deletion", pyname(t));
        emit(o, bstr(b), ";", 0);
    }
}
