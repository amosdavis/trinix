/* peep.c - a peephole pass over a function body, before it is written.
 *
 * trc computes every expression into the accumulator and then moves it
 * where it goes, so the body is full of (trivm's mnemonics)
 *
 *     MUL  r1, r9, r10          ->      MUL  r12, r9, r10
 *     MOV  r12, r1
 *
 * When the value left in the accumulator is never read afterwards, the
 * instruction can write its destination itself and the move goes.
 * "Never read" is checked along every path from the move: through
 * labels, into both sides of a branch, along jumps, until the
 * accumulator is written again. The end of the body reads it (it holds
 * the return value), and anything the target's table does not know
 * counts as a read, so the pass only ever leaves a sequence alone when
 * in doubt.
 *
 * This file is the engine; what each mnemonic does is the target's
 * table (peep.h; trivm_peep.c).
 */
#include "trc.h"
#include "peep.h"

static struct pline *L;
static int nl, *vis, gen;

static void parse(struct pline *p)
{
    char *s = p->s;
    p->narg = 0;
    p->op[0] = 0;
    p->target = -1;
    if (p->len > 0 && s[0] != ' ' && s[p->len - 1] == ':') { p->label = 1; return; }
    int i = 0;
    while (i < p->len && s[i] == ' ') i++;
    int k = 0;
    while (i < p->len && s[i] != ' ' && k < 11) p->op[k++] = s[i++];
    p->op[k] = 0;
    if (i < p->len && s[i] != ' ') { p->op[0] = '?'; p->op[1] = 0; return; }   /* too long: unknown */
    while (i < p->len && s[i] == ' ') i++;
    int n = p->len - i;
    if (n >= (int)sizeof p->buf) { p->op[0] = '?'; p->op[1] = 0; return; }
    memcpy(p->buf, s + i, n);
    p->buf[n] = 0;
    char *q = p->buf;
    while (*q && p->narg < 4) {
        p->arg[p->narg++] = q;
        char *c = strchr(q, ',');
        if (!c) break;
        *c = 0;
        q = c + 1;
        while (*q == ' ') q++;
    }
    if (p->narg > 0) {                      /* trim the last operand */
        char *e = p->arg[p->narg - 1] + strlen(p->arg[p->narg - 1]);
        while (e > p->arg[p->narg - 1] && e[-1] == ' ') *--e = 0;
    }
}

static int find_label(char *name)
{
    int n = (int)strlen(name);
    for (int i = 0; i < nl; i++)
        if (L[i].label && L[i].len == n + 1 && !strncmp(L[i].s, name, n)) return i;
    return -1;
}

/* can the accumulator be read on some path that starts at line i? */
static int acc_live(int i, int depth)
{
    if (depth > 40) return 1;
    for (; i < nl; i++) {
        struct pline *p = &L[i];
        if (p->dead) continue;
        if (p->label) {
            if (vis[i] == gen) return 0;    /* this path was looked at already */
            vis[i] = gen;
            continue;
        }
        int k = pk_kind(p);
        if (k == PK_JUMP) {
            if (p->target < 0) return 1;
            i = p->target - 1;
            continue;
        }
        if (k == PK_BRANCH) {
            if (p->target < 0 || acc_live(p->target, depth + 1)) return 1;
            continue;
        }
        int u = pk_acc_use(p);
        if (u == 1) return 1;
        if (u == 2) return 0;
    }
    return 1;                                /* the end of the body: the return value */
}

/* the pass: returns the new body (or body itself when nothing changed) */
char *peephole(char *body, long *n)
{
    nl = 0;
    for (long i = 0; i < *n; i++) if (body[i] == '\n') nl++;
    if (nl < 2) return body;
    L = calloc(nl, sizeof(struct pline));
    vis = calloc(nl, sizeof(int));
    if (!L || !vis) fatal("out of memory", 0);
    long pos = 0;
    for (int i = 0; i < nl; i++) {
        L[i].s = body + pos;
        while (body[pos] != '\n') pos++;
        L[i].len = (int)(body + pos - L[i].s);
        pos++;
        parse(&L[i]);
    }
    for (int i = 0; i < nl; i++)
        if (pk_kind(&L[i]) != PK_OTHER && L[i].narg > 0)
            L[i].target = find_label(L[i].arg[L[i].narg - 1]);
    int changed = 0;
    for (int i = 0; i + 1 < nl; i++) {
        struct pline *a = &L[i], *m = &L[i + 1];
        if (a->dead || m->dead || a->label || m->label) continue;
        if (!pk_is_move(m) || m->narg != 2 || !pk_is_acc(m->arg[1]) || !pk_plain_reg(m->arg[0]) ||
            pk_is_acc(m->arg[0])) continue;
        if (!pk_writes_first(a) || a->narg < 1 || !pk_is_acc(a->arg[0])) continue;
        gen++;
        if (acc_live(i + 2, 0)) continue;
        char line[200];
        int k = snprintf(line, sizeof line, "        %s %s", a->op, m->arg[0]);
        for (int j = 1; j < a->narg; j++) k += snprintf(line + k, sizeof line - k, ", %s", a->arg[j]);
        if (k >= (int)sizeof line - 1) continue;
        m->dead = 1;
        if (pk_is_move(a) && a->narg == 2 && !strcmp(a->arg[1], m->arg[0])) a->dead = 1;   /* MOV rX, rX */
        else {
            a->repl = strdup(line);
            a->s = a->repl;
            a->len = k;
            parse(a);
        }
        changed = 1;
    }
    if (!changed) { free(L); free(vis); return body; }
    char *out = malloc(*n + 1), *o = out;
    if (!out) fatal("out of memory", 0);
    for (int i = 0; i < nl; i++) {
        if (L[i].dead) continue;
        memcpy(o, L[i].s, L[i].len);
        o += L[i].len;
        *o++ = '\n';
    }
    *o = 0;
    *n = o - out;
    for (int i = 0; i < nl; i++) free(L[i].repl);
    free(L);
    free(vis);
    free(body);
    return out;
}
