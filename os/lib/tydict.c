/* tydict.c - Tryton's dict and set (os/include/tryton.h,
 * docs/TRYTON.md). A dict is a hash table that keeps its entries in
 * insertion order, as CPython's compact dict does: an entry array
 * (live flag, hash, key, value) that only grows at the end, and an index
 * of open-addressed slots pointing into it. A deleted entry stays as a
 * dead one until the array is compacted; setting an existing key keeps
 * its place. A set is the same table without values (its order is not
 * CPython's, so ty never lets a program see it). Keys hash and compare
 * by the type code the table keeps (d->tc: "D" key value, or "S"
 * key). */
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <tryton.h>

#define E TY_DENT

static char *ktc(TyDict *d) { return d->tc + 1; }
static char *vtc(TyDict *d) { return ty_tcnext(d->tc + 1); }

/* any hash will do: the order of entries does not depend on it */
long ty_hash(long v, char *tc)
{
    long h = 0;
    if (*tc == 's') {
        for (char *s = (char *)v; *s; s++) h = h * 31 + *s;
    } else if (*tc == 'y') {
        TyBytes *b = (TyBytes *)v;
        for (long i = 0; i < b->len; i++) h = h * 31 + b->v[i];
    } else if (*tc == '(') {
        TyList *l = (TyList *)v;
        tc++;
        for (long i = 0; i < l->len; i++, tc = ty_tcnext(tc)) h = h * 1000003 + ty_hash(l->v[i], tc);
    } else h = v;
    return h;
}

static long slot(long h, long n)
{
    long i = h % n;
    return i < 0 ? i + n : i;
}

/* the entry of key k, or -1; *at is its index slot, or the slot to use */
static long find(TyDict *d, long k, long h, long *at)
{
    long i = slot(h, d->nidx), free = -1;
    char *tc = ktc(d);
    for (;;) {
        long e = d->idx[i];
        if (!e) { *at = free >= 0 ? free : i; return -1; }
        if (e < 0) { if (free < 0) free = i; }
        else {
            long *p = d->ent + (e - 1) * E;
            if (p[1] == h && (p[2] == k || !ty_cmp(p[2], k, tc))) { *at = i; return e - 1; }
        }
        if (++i == d->nidx) i = 0;
    }
}

/* the index rebuilt for n slots; dead entries dropped */
static void rehash(TyDict *d, long n)
{
    long j = 0;
    for (long i = 0; i < d->used; i++) {
        long *p = d->ent + i * E;
        if (!p[0]) continue;
        if (i != j) memcpy(d->ent + j * E, p, E * sizeof(long));
        j++;
    }
    for (long i = j * E; i < d->used * E; i++) d->ent[i] = 0;
    d->used = j;
    d->nidx = n;
    d->idx = ty_gcleaf(n * sizeof(long));
    memset(d->idx, 0, n * sizeof(long));
    for (long i = 0; i < j; i++) {
        long s = slot(d->ent[i * E + 1], n);
        while (d->idx[s]) if (++s == n) s = 0;
        d->idx[s] = i + 1;
    }
}

TyDict *ty_dnew(char *tc)
{
    TyDict *d = ty_gcalloc(sizeof(TyDict));
    d->tc = tc;
    d->cap = 4;
    d->ent = ty_gcalloc(d->cap * E * sizeof(long));
    rehash(d, 8);
    return d;
}

static TyDict *dict(TyDict *d)
{
    if (!d) ty_fatal("UnboundLocalError", "a dict or set variable is used before it is assigned");
    return d;
}

long ty_dlen(TyDict *d) { return dict(d)->len; }

/* room for one more entry */
static void room(TyDict *d)
{
    if (d->used < d->cap) {
        if ((d->used + 1) * 3 > d->nidx * 2) rehash(d, d->nidx * 2);
        return;
    }
    if (d->len * 2 < d->used) { rehash(d, d->nidx); return; }   /* mostly dead: compact */
    long *e = ty_gcalloc(d->cap * 2 * E * sizeof(long));
    memcpy(e, d->ent, d->used * E * sizeof(long));
    d->ent = e;
    d->cap *= 2;
    rehash(d, d->nidx > d->cap * 2 ? d->nidx : d->cap * 2);
}

long ty_dset(TyDict *d, long k, long v)
{
    long at, h = ty_hash(k, ktc(dict(d)));
    long e = find(d, k, h, &at);
    if (e >= 0) { d->ent[e * E + 3] = v; return 0; }
    room(d);
    find(d, k, h, &at);
    long *p = d->ent + d->used * E;
    p[0] = 1; p[1] = h; p[2] = k; p[3] = v;
    d->idx[at] = ++d->used;
    d->len++;
    return 0;
}

TyDict *ty_dlit(char *tc, long n, ...)
{
    va_list ap;
    TyDict *d = ty_dnew(tc);
    va_start(ap, n);
    for (long i = 0; i < n; i++) {
        long k = va_arg(ap, long);
        long v = *tc == 'D' ? va_arg(ap, long) : 0;
        ty_dset(d, k, v);
    }
    va_end(ap);
    return d;
}

static long lookup(TyDict *d, long k)
{
    long at;
    return find(dict(d), k, ty_hash(k, ktc(d)), &at);
}

long ty_dhas(TyDict *d, long k) { return lookup(d, k) >= 0; }

static void keyerror(TyDict *d, long k) { ty_raise(ty_exarg("KeyError", k, ktc(d))); }

long ty_dget(TyDict *d, long k)
{
    long e = lookup(d, k);
    if (e < 0) keyerror(d, k);
    return d->ent[e * E + 3];
}

long ty_dgetd(TyDict *d, long k, long dflt)
{
    long e = lookup(d, k);
    return e < 0 ? dflt : d->ent[e * E + 3];
}

long ty_dsetdefault(TyDict *d, long k, long v)
{
    long e = lookup(d, k);
    if (e >= 0) return d->ent[e * E + 3];
    ty_dset(d, k, v);
    return v;
}

/* the entry removed: its value; -1 when the key is not there */
static long del(TyDict *d, long k, long *v)
{
    long at, e = find(dict(d), k, ty_hash(k, ktc(d)), &at);
    if (e < 0) return -1;
    long *p = d->ent + e * E;
    *v = p[3];
    p[0] = p[2] = p[3] = 0;
    d->idx[at] = -1;
    d->len--;
    return 0;
}

long ty_ddel(TyDict *d, long k)
{
    long v;
    if (del(d, k, &v) < 0) keyerror(d, k);
    return 0;
}

long ty_dpop(TyDict *d, long k, long dflt, long has)
{
    long v;
    if (del(d, k, &v) < 0) {
        if (!has) keyerror(d, k);
        return dflt;
    }
    return v;
}

long ty_sdiscard(TyDict *d, long k) { long v; del(d, k, &v); return 0; }

TyList *ty_dpopitem(TyDict *d)
{
    long i = dict(d)->used;
    while (i > 0 && !d->ent[(i - 1) * E]) i--;
    if (!i) ty_fail("KeyError", "popitem(): dictionary is empty");
    long *p = d->ent + (i - 1) * E;
    TyList *t = ty_lit(2, p[2], p[3]);
    ty_ddel(d, p[2]);                  /* the last live entry: LIFO, as CPython */
    return t;
}

long ty_dupdate(TyDict *d, TyDict *e)
{
    long n = dict(e)->used;
    for (long i = 0; i < n; i++)
        if (e->ent[i * E]) ty_dset(d, e->ent[i * E + 2], e->ent[i * E + 3]);
    return 0;
}

long ty_dclear(TyDict *d)
{
    TyDict *n = ty_dnew(dict(d)->tc);
    *d = *n;
    return 0;
}

TyDict *ty_dcopy(TyDict *d)
{
    TyDict *n = ty_dnew(dict(d)->tc);
    ty_dupdate(n, d);
    return n;
}

/* for k in d: the next live entry at or after i, or -1 at the end. n0
 * is the length when the loop began, left the entries still to come:
 * CPython's RuntimeErrors when the dict changes under the loop */
long ty_dnext(TyDict *d, long i, long n0, long left)
{
    if (d->len != n0) ty_fail("RuntimeError", *d->tc == 'D' ? "dictionary changed size during iteration" : "Set changed size during iteration");
    while (i < d->used && !d->ent[i * E]) i++;
    if (i >= d->used) return -1;
    if (left <= 0) ty_fail("RuntimeError", "dictionary keys changed during iteration");
    return i;
}

/* list(d), list(d.values()), list(d.items()): what 0, 1, 2 */
TyList *ty_dlist(TyDict *d, long what)
{
    TyList *l = ty_lnew(dict(d)->len);
    for (long i = 0; i < d->used; i++) {
        long *p = d->ent + i * E;
        if (p[0]) l->v[l->len++] = what == 0 ? p[2] : what == 1 ? p[3] : (long)ty_lit(2, p[2], p[3]);
    }
    return l;
}

long ty_dvhas(TyDict *d, long v)
{
    char *tc = vtc(dict(d));
    for (long i = 0; i < d->used; i++)
        if (d->ent[i * E] && !ty_cmp(d->ent[i * E + 3], v, tc)) return 1;
    return 0;
}

long ty_dihas(TyDict *d, TyList *kv)
{
    long e = lookup(d, kv->v[0]);
    return e >= 0 && !ty_cmp(d->ent[e * E + 3], kv->v[1], vtc(d));
}

/* a == b: the same keys, and for a dict the same values */
long ty_deq(TyDict *a, TyDict *b)
{
    if (dict(a)->len != dict(b)->len) return 0;
    for (long i = 0; i < a->used; i++) {
        long *p = a->ent + i * E;
        if (!p[0]) continue;
        long e = lookup(b, p[2]);
        if (e < 0) return 0;
        if (*a->tc == 'D' && ty_cmp(p[3], b->ent[e * E + 3], vtc(a))) return 0;
    }
    return 1;
}

/* ---- sets ---- */
TyDict *ty_sfromlist(char *tc, TyList *l)
{
    TyDict *d = ty_dnew(tc);
    for (long i = 0; i < l->len; i++) ty_dset(d, l->v[i], 0);
    return d;
}

long ty_sremove(TyDict *d, long k)
{
    long v;
    if (del(d, k, &v) < 0) keyerror(d, k);
    return 0;
}

/* a | b, a & b, a - b, a ^ b (op '|', '&', '-', '^'); in place (|= ...)
 * when inplace */
TyDict *ty_sop(TyDict *a, TyDict *b, long op, long inplace)
{
    TyDict *r = ty_dnew(dict(a)->tc);
    dict(b);
    for (long i = 0; i < a->used; i++) {
        long *p = a->ent + i * E;
        if (!p[0]) continue;
        long in = ty_dhas(b, p[2]);
        if (op == '|' || (op == '&' && in) || ((op == '-' || op == '^') && !in)) ty_dset(r, p[2], 0);
    }
    if (op == '|' || op == '^')
        for (long i = 0; i < b->used; i++) {
            long *p = b->ent + i * E;
            if (p[0] && (op == '|' || !ty_dhas(a, p[2]))) ty_dset(r, p[2], 0);
        }
    if (inplace) { *a = *r; return a; }
    return r;
}

long ty_ssubset(TyDict *a, TyDict *b)
{
    for (long i = 0; i < dict(a)->used; i++)
        if (a->ent[i * E] && !ty_dhas(b, a->ent[i * E + 2])) return 0;
    return 1;
}
