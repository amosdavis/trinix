/* osmod.c - Tryton's os, os.path and shutil (docs/TRYTON-LIB.md): each
 * function is a row of a table, its parameters (by position or
 * keyword), their types, the result and the runtime call
 * (os/lib/tyos.c). */
#include "ty.h"

Type t_stat = { TY_STAT, 0 };

typedef struct OsFn {
    char *mod, *name;
    char *pn[4];        /* parameter names */
    int lo;             /* how many are required */
    char *pt;           /* their types: s str, i int, b bool */
    char *dflt[4];      /* C for a parameter not given */
    int ret;            /* s str, i int, b bool, n None, L list[str], T tuple[str, str], S stat_result,
                           U tuple[int, int, int] */
    char *c;            /* the call: %N is parameter N */
} OsFn;

static OsFn fns_[] = {
    { "os", "listdir", { "path", 0 }, 0, "s", { "\".\"" }, 'L', "ty_listdir(%0)" },
    { "os", "mkdir", { "path", "mode", 0 }, 1, "si", { 0, "511" }, 'n', "ty_mkdir(%0, %1)" },
    { "os", "makedirs", { "name", "mode", "exist_ok", 0 }, 1, "sib", { 0, "511", "0" }, 'n', "ty_makedirs(%0, %1, %2)" },
    { "os", "remove", { "path", 0 }, 1, "s", { 0 }, 'n', "ty_remove(%0)" },
    { "os", "unlink", { "path", 0 }, 1, "s", { 0 }, 'n', "ty_remove(%0)" },
    { "os", "rmdir", { "path", 0 }, 1, "s", { 0 }, 'n', "ty_rmdir(%0)" },
    { "os", "rename", { "src", "dst", 0 }, 2, "ss", { 0 }, 'n', "ty_rename(%0, %1)" },
    { "os", "replace", { "src", "dst", 0 }, 2, "ss", { 0 }, 'n', "ty_rename(%0, %1)" },
    { "os", "symlink", { "src", "dst", 0 }, 2, "ss", { 0 }, 'n', "ty_symlink(%0, %1)" },
    { "os", "readlink", { "path", 0 }, 1, "s", { 0 }, 's', "ty_readlink(%0)" },
    { "os", "stat", { "path", 0 }, 1, "s", { 0 }, 'S', "ty_stat(%0, 1)" },
    { "os", "lstat", { "path", 0 }, 1, "s", { 0 }, 'S', "ty_stat(%0, 0)" },
    { "os", "chmod", { "path", "mode", 0 }, 2, "si", { 0 }, 'n', "ty_chmod(%0, %1)" },
    { "os", "getcwd", { 0 }, 0, "", { 0 }, 's', "ty_getcwd()" },
    { "os", "chdir", { "path", 0 }, 1, "s", { 0 }, 'n', "ty_chdir(%0)" },
    { "os", "getpid", { 0 }, 0, "", { 0 }, 'i', "ty_getpid()" },
    { "os", "getenv", { "key", "default", 0 }, 2, "ss", { 0 }, 's', "ty_getenv(%0, %1)" },
    { "os.path", "exists", { "path", 0 }, 1, "s", { 0 }, 'b', "ty_pathis(%0, 0)" },
    { "os.path", "isdir", { "s", 0 }, 1, "s", { 0 }, 'b', "ty_pathis(%0, 1)" },
    { "os.path", "isfile", { "path", 0 }, 1, "s", { 0 }, 'b', "ty_pathis(%0, 2)" },
    { "os.path", "islink", { "path", 0 }, 1, "s", { 0 }, 'b', "ty_pathis(%0, 3)" },
    { "os.path", "basename", { "p", 0 }, 1, "s", { 0 }, 's', "ty_basename(%0)" },
    { "os.path", "dirname", { "p", 0 }, 1, "s", { 0 }, 's', "ty_dirname(%0)" },
    { "os.path", "split", { "p", 0 }, 1, "s", { 0 }, 'T', "ty_psplit(%0)" },
    { "os.path", "splitext", { "p", 0 }, 1, "s", { 0 }, 'T', "ty_splitext(%0)" },
    { "os.path", "getsize", { "filename", 0 }, 1, "s", { 0 }, 'i', "ty_getsize(%0)" },
    { "shutil", "rmtree", { "path", 0 }, 1, "s", { 0 }, 'n', "ty_rmtree(%0)" },
    { "shutil", "disk_usage", { "path", 0 }, 1, "s", { 0 }, 'U', "ty_diskusage(%0)" },
    { "shutil", "copyfile", { "src", "dst", 0 }, 2, "ss", { 0 }, 's', "ty_copyfile(%0, %1)" },
    { 0 }
};

char *os_names[] = { "urandom", "listdir", "mkdir", "makedirs", "remove", "unlink", "rmdir", "rename", "replace",
    "symlink", "readlink", "stat", "lstat", "chmod", "getcwd", "chdir", "getpid", "getenv", "environ", "sep",
    "stat_result", "path", 0 };
char *ospath_names[] = { "exists", "isdir", "isfile", "islink", "join", "basename", "dirname", "split", "splitext",
    "getsize", 0 };
char *shutil_names[] = { "rmtree", "copyfile", "disk_usage", 0 };

static Type *strpair(void)
{
    Type **el = xalloc(2 * sizeof(Type *));
    el[0] = el[1] = T_STR;
    return mktuple(el, 2);
}

Type *envtype(void)
{
    Type *t = mkdict(T_STR, T_STR);
    t->n = 1;                   /* os.environ: changes go to the environment */
    return t;
}

Type *os_call(char *mod, char *f, Node *n, Buf *o)
{
    if (!strcmp(mod, "os.path") && !strcmp(f, "join")) {
        int nkw, na = countargs(n->b, &nkw);
        Op ops[8];
        if (nkw || na < 1 || na > 8) err(n->line, "os.path.join() takes 1 to 8 str arguments in Tryton v1%s", "");
        int i = 0;
        for (Node *a = n->b; a; a = a->next, i++) { gop(&ops[i], a, 0); need(n, ops[i].t, T_STR, "os.path.join()"); }
        Buf *fmt = newbuf();
        bput(fmt, "ty_pjoin(");
        bputn(fmt, na);
        for (i = 0; i < na; i++) { bput(fmt, ", %"); bputc(fmt, '0' + i); }
        bput(fmt, ")");
        callf(o, bstr(fmt), ops, na);
        return T_STR;
    }
    OsFn *fn = fns_;
    int cnt0;
    while (fn->mod && (strcmp(fn->mod, mod) || strcmp(fn->name, f))) fn++;
    if (!fn->mod) err(n->line, "%s is not a function in Tryton v1", f);
    if (!strcmp(f, "getenv") && countargs(n->b, &cnt0) == 1)
        err(n->line, "os.getenv(key) may give None, which Tryton v1 cannot hold: give a default, os.getenv(key, x)%s", "");
    Op ops[4];
    int slot[5];
    kwargs(n, f, fn->pn, fn->lo, ops, slot, 0);
    Buf *fmt = newbuf();
    int cnt = 0;
    for (int p = 0; fn->pn[p]; p++) {
        if (slot[p] == -2) err(n->line, "%s(): None is not in Tryton v1", f);
        if (slot[p] < 0) continue;
        cnt++;
        Type *t = ops[slot[p]].t;
        if (fn->pt[p] == 's') need(n, t, T_STR, f);
        else needint(n, t, f);
    }
    for (char *c = fn->c; *c; c++) {
        if (*c != '%') { bputc(fmt, *c); continue; }
        int p = *++c - '0';
        if (slot[p] >= 0) { bputc(fmt, '%'); bputc(fmt, '0' + slot[p]); }
        else bput(fmt, fn->dflt[p]);
    }
    callf(o, bstr(fmt), ops, cnt);
    switch (fn->ret) {
    case 's': return T_STR;
    case 'i': return T_INT;
    case 'b': return T_BOOL;
    case 'L': return mklist(T_STR);
    case 'T': return strpair();
    case 'S': return T_STAT;
    case 'U': {
        Type **el = xalloc(3 * sizeof(Type *));
        el[0] = el[1] = el[2] = T_INT;
        return mktuple(el, 3);
    }
    }
    return T_NONE;
}

/* os.environ, os.sep */
Type *os_value(char *mod, char *name, Buf *o)
{
    if (!strcmp(mod, "os") && !strcmp(name, "environ")) { bput(o, "ty_environ()"); return envtype(); }
    if (!strcmp(mod, "os") && !strcmp(name, "sep")) { bput(o, "\"/\""); return T_STR; }
    if (!strcmp(mod, "subprocess") && !strcmp(name, "PIPE")) { bput(o, "(-1L)"); return T_INT; }
    if (!strcmp(mod, "subprocess") && !strcmp(name, "STDOUT")) { bput(o, "(-2L)"); return T_INT; }
    if (!strcmp(mod, "subprocess") && !strcmp(name, "DEVNULL")) { bput(o, "(-3L)"); return T_INT; }
    return 0;
}

/* st.st_size and the others; st_mtime is a float in CPython, so only
 * int(st.st_mtime) (builtin.c) */
Type *os_attr(Node *n, Op *ops, Buf *o)
{
    static char *names[] = { "st_mode", "mode", "st_size", "size", "st_uid", "uid", "st_gid", "gid",
        "st_nlink", "nlink", "st_ino", "ino", 0 };
    for (int i = 0; names[i]; i += 2)
        if (!strcmp(n->s, names[i])) {
            Buf *f = newbuf();
            bput(f, "(%0)->");
            bput(f, names[i + 1]);
            callf(o, bstr(f), ops, 1);
            return T_INT;
        }
    if (!strcmp(n->s, "st_mtime")) err(n->line, "st_mtime is a float in Python: write int(st.st_mtime) in Tryton v1%s", "");
    err(n->line, "a stat_result has st_mode, st_size, st_uid, st_gid, st_nlink, st_ino and int(st_mtime) in Tryton v1, not %s", n->s);
    return 0;
}

/* int(st.st_mtime): whole seconds, as CPython's int() of the float */
int os_mtime(Node *n, Buf *o)
{
    Node *a = n->b;
    if (!a || a->next || a->k != N_ATTR || strcmp(a->s, "st_mtime")) return 0;
    Op ops[1];
    gop(&ops[0], a->a, 0);
    if (ops[0].t->k != TY_STAT) return 0;
    callf(o, "(%0)->mtime", ops, 1);
    return 1;
}
