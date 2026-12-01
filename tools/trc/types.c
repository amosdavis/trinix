/* types.c - types, scopes and symbol tables for trc.
 *
 * Sizes are in the target's units (trytes on trivm: char = 1,
 * int/long/pointer = 3); the sizes and the layout rules come from the
 * target (target.c).
 */
#include "trc.h"

struct type *ty_void, *ty_char, *ty_int, *ty_uchar, *ty_uint, *ty_ushort, *ty_ullong, *ty_llong, *ty_byte;
struct type *ty_float, *ty_double;
int scope_depth;
struct sym *globals_list;
static struct sym *globals_tail;

static struct sym *locals;          /* innermost first */
static struct sym *scope_marks[128];
static struct tagsym *tags;

#define GHASH 2048
static struct sym *gtab[GHASH];

void *xalloc(long n)
{
    void *p = malloc(n);
    if (!p) { fprintf(stderr, "trc: out of memory\n"); exit(1); }
    memset(p, 0, n);
    return p;
}

/* expression nodes come from an arena freed after each function */
static char *arena;
static long arena_used, arena_cap;
static char *old_arenas[256];
static int nold;

void *nalloc(long n)
{
    n = (n + 23) / 24 * 24;          /* word-aligned on trivm (3) and host (8) */
    if (!arena || arena_used + n > arena_cap) {
        if (arena) {
            if (nold >= 256) fatal("expression arena exhausted", 0);
            old_arenas[nold++] = arena;
        }
        arena_cap = n > 60000 ? n : 60000;
        arena = malloc(arena_cap);
        if (!arena) { fprintf(stderr, "trc: out of memory\n"); exit(1); }
        arena_used = 0;
    }
    void *p = arena + arena_used;
    arena_used += n;
    memset(p, 0, n);
    return p;
}

void nfree_all(void)
{
    while (nold > 0) free(old_arenas[--nold]);
    arena_used = 0;
}

char *xstrdup(char *s)
{
    char *p = xalloc(strlen(s) + 1);
    strcpy(p, s);
    return p;
}

struct type *new_type(int kind, long size)
{
    struct type *t = xalloc(sizeof(struct type));
    t->kind = kind;
    t->size = size;
    t->complete = 1;
    return t;
}

struct type *ptr_to(struct type *t)
{
    struct type *p = new_type(TY_PTR, T->ptr_size);
    p->base = t;
    return p;
}

struct type *array_of(struct type *t, long len)
{
    struct type *a = new_type(TY_ARRAY, tgt_array_size(t, len));
    a->base = t;
    a->len = len;
    a->complete = len >= 0;
    return a;
}

struct type *func_type(struct type *ret)
{
    struct type *f = new_type(TY_FUNC, T->ptr_size);
    f->base = ret;
    return f;
}

int is_int(struct type *t) { return t->kind == TY_INT || t->kind == TY_CHAR || t->kind == TY_ENUM; }
int is_ptr(struct type *t) { return t->kind == TY_PTR || t->kind == TY_ARRAY; }
int is_flt(struct type *t) { return t && t->kind == TY_FLOAT; }
int is_dbl(struct type *t) { return t && t->kind == TY_FLOAT && t->size == ty_double->size; }
int is_arith(struct type *t) { return is_int(t) || is_flt(t); }
int is_scalar(struct type *t) { return is_arith(t) || t->kind == TY_PTR; }
int is_word(struct type *t) { return t->kind != TY_CHAR; }

struct type *decay(struct type *t)
{
    if (t->kind == TY_ARRAY) return ptr_to(t->base);
    if (t->kind == TY_FUNC) return ptr_to(t);
    return t;
}

long elem_size(struct type *t)
{
    if (!t->base) return 1;
    if (t->base->kind == TY_VOID || t->base->kind == TY_FUNC) return 1;
    if (!t->base->complete && t->base->kind == TY_STRUCT) error("pointer to incomplete struct", t->base->tag);
    return t->base->size;
}

void layout_struct(struct type *t) { tgt_layout(t); }

struct member *find_member(struct type *t, char *name)
{
    for (struct member *m = t->members; m; m = m->next)
        if (m->name == name) return m;
    return 0;
}

/* ---- scopes ---- */

void scope_push(void)
{
    if (scope_depth >= 127) fatal("blocks nested too deep", 0);
    scope_marks[scope_depth++] = locals;
}

void scope_pop(void)
{
    scope_depth--;
    locals = scope_marks[scope_depth];
    while (tags && tags->depth > scope_depth) tags = tags->next;
}

static int ghash(char *s)
{
    long h = 0;
    while (*s) {
        long c = *s;
        if (c < 0) c = -c;
        h = (h * 31 + c) % 1000003;
        s++;
    }
    return (int)(h % GHASH);
}

struct sym *find_global(char *name)
{
    for (struct sym *s = gtab[ghash(name)]; s; s = s->next)
        if (s->name == name) return s;
    return 0;
}

struct sym *add_global(char *name, int kind, struct type *ty)
{
    struct sym *s = xalloc(sizeof(struct sym));
    int h = ghash(name);
    s->name = name;
    s->kind = kind;
    s->ty = ty;
    s->asmname = name;
    s->next = gtab[h];
    gtab[h] = s;
    if (globals_tail) globals_tail->gnext = s; else globals_list = s;
    globals_tail = s;
    return s;
}

struct sym *find_sym(char *name)
{
    for (struct sym *s = locals; s; s = s->next)
        if (s->name == name) return s;
    return find_global(name);
}

struct sym *add_sym(char *name, int kind, struct type *ty)
{
    if (scope_depth == 0) return add_global(name, kind, ty);
    struct sym *s = xalloc(sizeof(struct sym));
    s->name = name;
    s->kind = kind;
    s->ty = ty;
    s->next = locals;
    locals = s;
    return s;
}

struct tagsym *find_tag(char *name, int cur_only)
{
    for (struct tagsym *t = tags; t; t = t->next) {
        if (cur_only && t->depth != scope_depth) return 0;
        if (t->name == name) return t;
    }
    return 0;
}

void add_tag(char *name, struct type *ty)
{
    struct tagsym *t = xalloc(sizeof(struct tagsym));
    t->name = name;
    t->ty = ty;
    t->depth = scope_depth;
    t->next = tags;
    tags = t;
}

/* two-word types (trivm: long long and double; docs/TOOLCHAIN.md) */
int is_wide(struct type *t) { return t && t->wide; }

/* two-word types whose bits mean the same thing */
int wide_compat(struct type *a, struct type *b)
{
    return is_wide(a) && is_wide(b) && is_dbl(a) == is_dbl(b);
}

/* the exact value of an integer constant: its limbs when it is beyond
 * a 27-trit word (big), else its value */
void num_cval(struct node *n, struct cval *c)
{
    if (n->big) { c->lo = n->w_lo; c->hi = n->w_hi; return; }
    cv_set(c, n->val);
}
