/* proc.c - Tryton's subprocess module (docs/TRYTON-LIB.md):
 * subprocess.run and its CompletedProcess. Whether stdout and stderr
 * are captured and whether they are str or bytes decide the result's
 * type, so capture_output, text, stdout= and stderr= must be literals
 * (True/False, subprocess.PIPE, DEVNULL, STDOUT); a stream that is not
 * captured is None in CPython, and reading it is a compile-time error.
 * The runtime is os/lib/typroc.c. */
#include "ty.h"

char *subprocess_names[] = { "run", "PIPE", "DEVNULL", "STDOUT", "CompletedProcess", "CalledProcessError",
    "SubprocessError", 0 };

static Type *proctype(int bits)
{
    Type *t = xalloc(sizeof(Type));
    t->k = TY_PROC;
    t->n = bits;        /* 1 stdout captured, 2 stderr captured, 4 text */
    return t;
}

/* True / False, or -1 when n is not a bool literal */
static int lit(Node *n) { return n->k == N_BOOL ? (int)n->n : n->k == N_INT && (n->n == 0 || n->n == 1) ? (int)n->n : -1; }

/* subprocess.PIPE (1), DEVNULL (2), STDOUT (3), or None (0) */
static int stream(Node *n, int line, char *which)
{
    char *s = n->k == N_ATTR || n->k == N_NAME ? n->s : 0;
    if (n->k == N_NONE) return 0;
    if (s && !strcmp(s, "PIPE")) return 1;
    if (s && !strcmp(s, "DEVNULL")) return 2;
    if (s && !strcmp(s, "STDOUT") && which[3] == 'e') return 3;
    err(line, "subprocess.run(): %s must be subprocess.PIPE, DEVNULL (or STDOUT for stderr) or None in Tryton v1", which);
    return 0;
}

static char *run_names[] = { "args", "capture_output", "text", "check", "cwd", "input", "stdout", "stderr", 0 };

/* the Node given for parameter p, or 0 */
static Node *argnode(Node *n, int p)
{
    int pos = 0;
    for (Node *a = n->b; a; a = a->next) {
        if (a->k == N_KW) { if (!strcmp(a->s, run_names[p])) return a->a; }
        else if (pos++ == p) return a;
    }
    return 0;
}

Type *proc_run(Node *n, Buf *o)
{
    Op ops[8];
    int slot[9];
    int cap = 0, text = 0, om = 0, em = 0;
    Node *a;
    if ((a = argnode(n, 1)) && (cap = lit(a)) < 0) err(n->line, "subprocess.run(): capture_output must be True or False in Tryton v1%s", "");
    if ((a = argnode(n, 2)) && (text = lit(a)) < 0) err(n->line, "subprocess.run(): text must be True or False in Tryton v1%s", "");
    if ((a = argnode(n, 6))) om = stream(a, n->line, "stdout");
    if ((a = argnode(n, 7))) em = stream(a, n->line, "stderr");
    if (cap && (om || em)) err(n->line, "stdout and stderr arguments may not be used with capture_output.%s", "");
    int pos = 0;
    for (a = n->b; a; a = a->next) if (a->k != N_KW) pos++;
    if (pos > 1) err(n->line, "subprocess.run() takes args positionally, the rest by keyword (CPython gives further positionals to Popen)%s", "");
    if (cap) om = em = 1;
    kwargs(n, "run", run_names, 1, ops, slot, 0);
    if (slot[0] < 0) err(n->line, "subprocess.run() needs the arguments%s", "");
    need(n, ops[slot[0]].t, mklist(T_STR), "subprocess.run() args (a list[str] in Tryton v1)");
    if (slot[4] >= 0) need(n, ops[slot[4]].t, T_STR, "subprocess.run() cwd");
    if (slot[5] >= 0) need(n, ops[slot[5]].t, text ? T_STR : T_BYTES, "subprocess.run() input");
    if (slot[3] >= 0) needint(n, ops[slot[3]].t, "subprocess.run() check");
    long flags = om + 4 * em + 16 * text + (slot[5] >= 0 ? 32 : 0);
    Buf *f = newbuf();
    bput(f, "ty_run(%0, ");
    bputn(f, flags);
    if (slot[3] >= 0) bput(f, " + 64 * ((%3) != 0)");
    bput(f, slot[4] >= 0 ? ", %4" : ", 0");
    bput(f, slot[5] >= 0 ? ", %b5)" : ", 0)");
    /* the literal flags are operands too: hoist() may store them, which is harmless */
    int cnt = 0;
    for (int p = 0; run_names[p]; p++) if (slot[p] >= 0) cnt++;
    callf(o, pfmt(bstr(f), slot), ops, cnt);
    return proctype((om == 1) + 2 * (em == 1) + 4 * text);
}

/* r.returncode, r.args, r.stdout, r.stderr */
Type *proc_attr(Node *n, Op *ops, Buf *o)
{
    Type *t = ops[0].t;
    char *a = n->s;
    if (!strcmp(a, "returncode")) { callf(o, "(%0)->rc", ops, 1); return T_INT; }
    if (!strcmp(a, "args")) { callf(o, "(%0)->args", ops, 1); return mklist(T_STR); }
    if (!strcmp(a, "stdout") || !strcmp(a, "stderr")) {
        int out = a[3] == 'o';
        if (!(t->n & (out ? 1 : 2)))
            err(n->line, "r.%s is None here (not captured), which Tryton v1 cannot hold: use capture_output=True or subprocess.PIPE", a);
        Type *r = t->n & 4 ? T_STR : T_BYTES;
        unbox_open(o, r);
        callf(o, out ? "(%0)->out" : "(%0)->err", ops, 1);
        bput(o, ")");
        return r;
    }
    err(n->line, "a CompletedProcess has returncode, args, stdout and stderr in Tryton v1, not '%s'", a);
    return 0;
}

Type *proc_method(Node *n, Op *ops, Buf *o)
{
    if (strcmp(n->a->s, "check_returncode") || n->b)
        err(n->line, "a CompletedProcess has the method check_returncode() in Tryton v1%s", "");
    callf(o, "ty_proccheck(%0)", ops, 1);
    return T_NONE;
}
