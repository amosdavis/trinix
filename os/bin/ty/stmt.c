/* stmt.c - Tryton statements, functions and the whole program. */
#include "ty.h"

/* ---- statements ---- */


void indent(Buf *o) { for (int i = 0; i < depth; i++) bput(o, "    "); }

void emit(Buf *o, char *a, char *b, char *c)
{
    indent(o);
    bput(o, a);
    if (b) bput(o, b);
    if (c) bput(o, c);
    bput(o, "\n");
}

/* code (of type t) into a new temporary, as a statement; returns the temp */
char *settemp(Buf *o, char *code, Type *t)
{
    char *tm = newtemp(t);
    indent(o);
    bput(o, tm);
    bput(o, " = ");
    bput(o, code);
    bput(o, ";\n");
    return tm;
}

/* one piece of print's output: to stdout, or with file= to a file */
static void pout(Buf *o, char *file, char *code)
{
    if (!file) { emit(o, "ty_puts(", code, ");"); return; }
    indent(o);
    bput(o, "ty_iotwrite(");
    bput(o, file);
    bput(o, ", ");
    bput(o, code);
    bput(o, ");\n");
}

static void print_stmt(Node *n, Buf *o)
{
    Node *sep = 0, *end = 0, *file = 0;
    int cnt = 0, any = 0;
    for (Node *a = n->b; a; a = a->next) {
        if (a->k == N_KW) {
            Node *v = a->a->k == N_NONE ? 0 : a->a;
            if (!strcmp(a->s, "sep")) sep = v;
            else if (!strcmp(a->s, "end")) end = v;
            else if (!strcmp(a->s, "file")) file = v;
            else err(a->line, "print() keyword '%s' is not in Tryton v1", a->s);
        } else cnt++;
        if (impure(a)) any = 1;
    }
    Op *ops = xalloc((cnt + 2) * sizeof(Op));
    int i = 0;
    for (Node *a = n->b; a; a = a->next) if (a->k != N_KW) gop(&ops[i++], a, 0);
    char *sepc = "\" \"", *endc = "\"\\n\"", *filec = 0;
    Op so, eo, fo;
    if (sep) { gop(&so, sep, 0); need(sep, so.t, T_STR, "print() sep"); sepc = bstr(so.b); }
    if (end) { gop(&eo, end, 0); need(end, eo.t, T_STR, "print() end"); endc = bstr(eo.b); }
    if (file) {
        gop(&fo, file, 0);
        if (fo.t->k != TY_TFILE) err(file->line, "print() file must be a text file (open(path, \"w\"), sys.stderr), not %s", tname(fo.t));
        any = 1;
    }
    if (any || cnt > 1) {
        /* Python evaluates every argument before printing anything (an
         * argument may raise, or print) */
        for (i = 0; i < cnt; i++) {
            if (literal(ops[i].n) || (!any && ops[i].n->k == N_NAME)) continue;
            char *t = settemp(o, bstr(ops[i].b), ops[i].t);
            ops[i].b = newbuf();
            bput(ops[i].b, t);
        }
        if (sep && !literal(sep)) sepc = settemp(o, sepc, T_STR);
        if (end && !literal(end)) endc = settemp(o, endc, T_STR);
        if (file) filec = settemp(o, bstr(fo.b), T_TFILE);
    } else if (cnt > 1 && sep && !literal(sep)) sepc = settemp(o, sepc, T_STR);
    for (i = 0; i < cnt; i++) {
        if (i) pout(o, filec, sepc);
        if (ops[i].t->k == TY_STR) pout(o, filec, bstr(ops[i].b));
        else {
            Buf *b = newbuf();
            if (filec) bput(b, "ty_str(");
            boxed(b, &ops[i]);
            bput(b, ", ");
            bput(b, tcode(ops[i].t));
            if (filec) { bput(b, ")"); pout(o, filec, bstr(b)); }
            else emit(o, "ty_print(", bstr(b), ");");
        }
    }
    pout(o, filec, endc);
}

void gen_stmt(Node *n, Buf *o)
{
    curline = n->line;
    switch (n->k) {
    case N_EXPR: {
        Node *e = n->a;
        if (e->k == N_STR) return;          /* a docstring */
        if (e->k == N_CALL && isbuiltin(e->a, "print")) { print_stmt(e, o); return; }
        Buf *b = newbuf();
        Type *t = ex(e, b, 0);
        if (t->k == TY_NONE || e->k == N_CALL) emit(o, bstr(b), ";", 0);
        else emit(o, "(void)", bstr(b), ";");
        return;
    }
    case N_ASSIGN:
        assign_stmt(n, o);
        return;
    case N_ANN: {
        Type *t = annot(n->ann);
        if (t->k == TY_NONE) err(n->line, "a variable cannot have type None%s", "");
        Var *v = target(n->a->s, t, n->line);
        if (n->b) {
            Op val;
            gop(&val, n->b, t);
            need(n->b, val.t, t, "assignment");
            indent(o);
            bput(o, v->cname);
            bput(o, " = ");
            bput(o, bstr(val.b));
            bput(o, ";\n");
        }
        return;
    }
    case N_AUG:
        aug_stmt(n, o);
        return;
    case N_IF: {
        Buf *c = newbuf();
        cond(n->a, c);
        emit(o, "if (", bstr(c), ") {");
        depth++;
        gen_block(n->b, o);
        depth--;
        if (n->d) {
            emit(o, "} else {", 0, 0);
            depth++;
            gen_stmt(n->d, o);
            depth--;
        } else if (n->c) {
            emit(o, "} else {", 0, 0);
            depth++;
            gen_block(n->c, o);
            depth--;
        }
        emit(o, "}", 0, 0);
        return;
    }
    case N_WHILE: {
        Buf *c = newbuf();
        cond(n->a, c);
        emit(o, "while (", bstr(c), ") {");
        depth++;
        loopdepth++;
        gen_block(n->b, o);
        loopdepth--;
        depth--;
        emit(o, "}", 0, 0);
        return;
    }
    case N_FOR:
        for_stmt(n, o);
        return;
    case N_BREAK:
    case N_CONT:
        if (!loopdepth) err(n->line, "'%s' outside loop", n->k == N_BREAK ? "break" : "continue");
        exc_unwind_loop(o);
        emit(o, n->k == N_BREAK ? "break;" : "continue;", 0, 0);
        return;
    case N_PASS:
        return;
    case N_IMPORT:
        mod_import_stmt(n);
        return;
    case N_DEL:
        del_stmt(n, o);
        return;
    case N_GLOBAL:
        return;                         /* collected by scan() */
    case N_RETURN: {
        if (!curfn) err(n->line, "'return' outside function%s", "");
        if (curfn->ret->k == TY_NONE) {
            if (n->a && n->a->k != N_NONE) err(n->line, "%s() is declared to return None", curfn->name);
            exc_unwind_return(o);
            emit(o, "return;", 0, 0);
            return;
        }
        if (!n->a || n->a->k == N_NONE) err(n->line, "%s() must return a value", curfn->name);
        Op v;
        gop(&v, n->a, curfn->ret);
        need(n->a, v.t, curfn->ret, "return value");
        if (exc_active()) {
            /* the value first, then the handlers and finally bodies */
            char *t = settemp(o, bstr(v.b), v.t);
            exc_unwind_return(o);
            emit(o, "return ", t, ";");
        } else emit(o, "return ", bstr(v.b), ";");
        return;
    }
    case N_RAISE:
        raise_stmt(n, o);
        return;
    case N_TRY:
        try_stmt(n, o);
        return;
    case N_WITH:
        with_stmt(n, o);
        return;
    case N_CLASS:
        if (curfn || depth > 1) err(n->line, "a class statement must be at the top level of the module in Tryton v1%s", "");
        exc_defined(n);
        return;
    case N_ASSERT: {
        Buf *c = newbuf();
        cond(n->a, c);
        Buf *m = newbuf();
        if (n->b) {
            Op mv;
            gop(&mv, n->b, 0);
            if (opaque(mv.t)) err(n->line, "an assert message must be printable in Tryton v1%s", "");
            bput(m, "ty_exarg(\"AssertionError\", ");
            boxed(m, &mv);
            bput(m, ", ");
            bput(m, tcode(mv.t));
            bput(m, ")");
        } else bput(m, "ty_exnew(\"AssertionError\", \"\", \"\")");
        emit(o, "if (!", bstr(c), ")");
        depth++;
        emit(o, "ty_raise(", bstr(m), ");");
        depth--;
        return;
    }
    case N_DEF:
        err(n->line, "a def inside a block or function is not in Tryton v1%s", "");
    }
    err(n->line, "unsupported statement%s", "");
}

void gen_block(Node *s, Buf *o)
{
    for (; s; s = s->next) gen_stmt(s, o);
}

/* names a function assigns (its locals) and declares global */
static void addname(char ***l, int *n, char *s)
{
    if (inlist(*l, *n, s)) return;
    char **nl = xalloc((*n + 1) * sizeof(char *));
    for (int i = 0; i < *n; i++) nl[i] = (*l)[i];
    nl[*n] = s;
    *l = nl;
    (*n)++;
}

static void scan_target(Node *t)
{
    if (t->k == N_NAME) addname(&lnames, &nlnames, t->s);
    if (t->k == N_TUPLE) for (Node *e = t->a; e; e = e->next) scan_target(e);
}

static void scan(Node *s)
{
    for (; s; s = s->next) {
        if (s->k == N_FOR) scan_target(s->a);
        if (s->k == N_TRY) {
            scan(s->a);
            for (Node *h = s->b; h; h = h->next) {
                if (h->s) addname(&lnames, &nlnames, h->s);
                scan(h->b);
            }
            scan(s->c);
            scan(s->d);
        }
        if (s->k == N_WITH) {
            if (s->b) addname(&lnames, &nlnames, s->b->s);
            scan(s->c);
        }
        if (s->k == N_ASSIGN) {
            for (Node *t = s->a; t; t = t->next) scan_target(t);
        }
        if ((s->k == N_ANN || s->k == N_AUG || s->k == N_FOR) && s->a->k == N_NAME) addname(&lnames, &nlnames, s->a->s);
        if (s->k == N_GLOBAL)
            for (Node *e = s->a; e; e = e->next) addname(&gnames, &ngnames, e->s);
        if (s->k == N_IF) { scan(s->b); scan(s->c); scan(s->d); }   /* d: an elif, a lone N_IF */
        if (s->k == N_WHILE) scan(s->b);
        if (s->k == N_FOR) scan(s->c);
    }
}

/* does every path through the statements end in a return? */
static int returns(Node *s)
{
    if (!s) return 0;
    while (s->next) s = s->next;
    if (s->k == N_RETURN || s->k == N_RAISE) return 1;
    if (s->k == N_WITH) return returns(s->c);
    if (s->k == N_TRY) {
        if (returns(s->d)) return 1;
        if (!returns(s->a) && !returns(s->c)) return 0;
        for (Node *h = s->b; h; h = h->next) if (!returns(h->b)) return 0;
        return 1;
    }
    if (s->k == N_IF) return returns(s->b) && (s->d ? returns(s->d) : returns(s->c));
    return 0;
}

static void gen_fn(Fn *f, Buf *out)
{
    Node *d = f->def;
    Buf *body = newbuf();
    curfn = f;
    locals = 0;
    lnames = gnames = 0;
    nlnames = ngnames = 0;
    decls = newbuf();
    loopdepth = 0;
    depth = 1;
    exc_reset();
    int i = 0;
    for (Node *p = d->a; p; p = p->next, i++) {
        Var *v = xalloc(sizeof(Var));
        v->name = p->s;
        v->cname = mangle("v_", p->s);
        v->t = f->pt[i];
        v->next = locals;
        locals = v;
    }
    scan(d->b);
    gen_block(d->b, body);
    bput(out, ctype(f->ret));
    bput(out, "f_");
    bput(out, f->name);
    bput(out, "(");
    i = 0;
    for (Node *p = d->a; p; p = p->next, i++) {
        if (i) bput(out, ", ");
        bput(out, ctype(f->pt[i]));
        bput(out, "v_");
        bput(out, p->s);
    }
    if (!f->np) bput(out, "void");
    bput(out, ")\n{\n");
    bput(out, bstr(decls));
    bput(out, bstr(body));
    if (f->ret->k != TY_NONE && !returns(d->b)) {
        bput(out, "    ty_fatal(\"TypeError\", \"");
        bput(out, f->name);
        bput(out, "() ended without a return (it would return None)\");\n    return ");
        bput(out, czero(f->ret));
        bput(out, ";\n");
    }
    bput(out, "}\n\n");
}

void gen_program(Node *prog, Buf *out)
{
    Fn *last = 0;
    Buf *init = newbuf();
    mod_imports(prog);
    exc_classes(prog, init);
    /* 1. signatures */
    for (Node *s = prog; s; s = s->next) {
        if (s->k != N_DEF) continue;
        curline = s->line;
        if (findfn(s->s)) err(s->line, "function '%s' is defined twice", s->s);
        if (mod_isname(s->s)) err(s->line, "function '%s' has the name of an imported one", s->s);
        Fn *f = xalloc(sizeof(Fn));
        f->name = s->s;
        f->def = s;
        f->ret = annot(s->ann);
        for (Node *p = s->a; p; p = p->next) f->np++;
        f->pt = xalloc((f->np + 1) * sizeof(Type *));
        int i = 0;
        for (Node *p = s->a; p; p = p->next) {
            curline = p->line;
            f->pt[i] = annot(p->ann);
            if (f->pt[i]->k == TY_NONE) err(p->line, "parameter '%s' cannot have type None", p->s);
            if (mod_isname(p->s)) err(p->line, "parameter '%s' has the name of an imported function or module", p->s);
            for (Node *q = s->a; q != p; q = q->next) if (!strcmp(q->s, p->s)) err(p->line, "duplicate parameter '%s'", p->s);
            i++;
        }
        if (last) last->next = f; else fns = f;
        last = f;
    }
    /* 2. module code: the globals get their types here */
    Buf *mainb = newbuf(), *maind;
    curfn = 0;
    decls = newbuf();
    depth = 1;
    exc_reset();
    exc_strict = 1;
    for (Node *s = prog; s; s = s->next) if (s->k != N_DEF) gen_stmt(s, mainb);
    exc_strict = 0;
    maind = decls;
    /* 3. functions */
    Buf *fnb = newbuf();
    for (Fn *f = fns; f; f = f->next) gen_fn(f, fnb);
    /* output */
    bput(out, "/* generated by ty from ");
    bput(out, srcname);
    bput(out, " */\n#include <tryton.h>\n\n");
    for (Var *v = globals; v; v = v->next) {
        bput(out, ctype(v->t));
        bput(out, v->cname);
        bput(out, " = ");
        bput(out, czero(v->t));
        bput(out, ";\n");
    }
    for (Fn *f = fns; f; f = f->next) {
        bput(out, ctype(f->ret));
        bput(out, "f_");
        bput(out, f->name);
        bput(out, "(");
        int i = 0;
        for (Node *p = f->def->a; p; p = p->next, i++) {
            if (i) bput(out, ", ");
            bput(out, ctype(f->pt[i]));
            bput(out, "v_");
            bput(out, p->s);
        }
        if (!f->np) bput(out, "void");
        bput(out, ");\n");
    }
    bput(out, "\n");
    bput(out, bstr(fnb));
    bput(out, "int main(int argc, char **argv)\n{\n");
    bput(out, bstr(maind));
    bput(out, "    ty_init(argc, argv);\n");
    if (uses_tls) bput(out, "    ty_ssl_init();\n");
    bput(out, bstr(init));
    bput(out, bstr(mainb));
    bput(out, "    return 0;\n}\n");
}
