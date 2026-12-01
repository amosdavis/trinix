/* tylist.c - Tryton's lists (os/include/tryton.h, docs/TRYTON.md):
 * Python's meaning for indexing, slices, sort and the list methods. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <tryton.h>

/* a list and its items are scanned (items may be pointers); slots
 * past len are kept zero, so they hold nothing alive */
static void *lalloc(long n) { return ty_gcalloc(n); }

/* ---- list ---- */
static void lgrow(TyList *l, long n)
{
    if (n <= l->cap) return;
    long c = l->cap ? l->cap * 2 : 4;
    while (c < n) c *= 2;
    long *v = lalloc(c * sizeof(long));
    if (l->len) memcpy(v, l->v, l->len * sizeof(long));
    l->v = v;
    l->cap = c;
}

TyList *ty_lnew(long n)
{
    TyList *l = lalloc(sizeof(TyList));
    l->len = l->cap = 0;
    l->v = 0;
    lgrow(l, n);
    return l;
}

TyList *ty_lit(long n, ...)
{
    va_list ap;
    TyList *l = ty_lnew(n);
    va_start(ap, n);
    for (long i = 0; i < n; i++) l->v[i] = va_arg(ap, long);
    va_end(ap);
    l->len = n;
    return l;
}

long ty_llen(TyList *l) { return l->len; }

long ty_lget(TyList *l, long i) { return l->v[ty_index_of(i, l->len, "list index out of range")]; }

long ty_lset(TyList *l, long i, long v)
{
    l->v[ty_index_of(i, l->len, "list assignment index out of range")] = v;
    return v;
}

long ty_lappend(TyList *l, long v)
{
    lgrow(l, l->len + 1);
    l->v[l->len++] = v;
    return 0;
}

long ty_lpop(TyList *l, long i, long has)
{
    if (!l->len) ty_fail("IndexError", "pop from empty list");
    if (!has) i = l->len - 1;
    i = ty_index_of(i, l->len, "pop index out of range");
    long v = l->v[i];
    for (long k = i; k + 1 < l->len; k++) l->v[k] = l->v[k + 1];
    l->v[--l->len] = 0;
    return v;
}

long ty_ldel(TyList *l, long i)
{
    i = ty_index_of(i, l->len, "list assignment index out of range");
    ty_lpop(l, i, 1);
    return 0;
}

long ty_linsert(TyList *l, long i, long v)
{
    if (i < 0) { i += l->len; if (i < 0) i = 0; }
    if (i > l->len) i = l->len;
    lgrow(l, l->len + 1);
    for (long k = l->len; k > i; k--) l->v[k] = l->v[k - 1];
    l->v[i] = v;
    l->len++;
    return 0;
}

long ty_lfind(TyList *l, long v, char *tc)
{
    for (long i = 0; i < l->len; i++)
        if (!ty_cmp(l->v[i], v, tc)) return i;
    return -1;
}

long ty_lindex(TyList *l, long v, char *tc)
{
    long i = ty_lfind(l, v, tc);
    if (i < 0) ty_fail("ValueError", "list.index(x): x not in list");
    return i;
}

long ty_lreverse(TyList *l)
{
    for (long i = 0, j = l->len - 1; i < j; i++, j--) {
        long t = l->v[i];
        l->v[i] = l->v[j];
        l->v[j] = t;
    }
    return 0;
}

/* stable merge sort */
static void msort(long *v, long *tmp, long n, char *tc)
{
    if (n < 2) return;
    long h = n / 2, i = 0, j = h, k = 0;
    msort(v, tmp, h, tc);
    msort(v + h, tmp, n - h, tc);
    while (i < h && j < n) tmp[k++] = ty_cmp(v[j], v[i], tc) < 0 ? v[j++] : v[i++];
    while (i < h) tmp[k++] = v[i++];
    while (j < n) tmp[k++] = v[j++];
    memcpy(v, tmp, n * sizeof(long));
}

long ty_lsort(TyList *l, char *tc)
{
    if (l->len > 1) msort(l->v, ty_gcleaf(l->len * sizeof(long)), l->len, tc);   /* sorting allocates nothing */
    return 0;
}

TyList *ty_lsorted(TyList *l, char *tc)
{
    TyList *r = ty_lslice(l, 0, 0, 1, 0);
    ty_lsort(r, tc);
    return r;
}

TyList *ty_lcat(TyList *a, TyList *b)
{
    TyList *l = ty_lnew(a->len + b->len);
    if (a->len) memcpy(l->v, a->v, a->len * sizeof(long));
    if (b->len) memcpy(l->v + a->len, b->v, b->len * sizeof(long));
    l->len = a->len + b->len;
    return l;
}

long ty_limul(TyList *l, long n)
{
    TyList *r = ty_lrep(l, n);
    l->v = r->v;
    l->len = r->len;
    l->cap = r->cap;
    return 0;
}

long ty_lextend(TyList *l, TyList *m)
{
    long n = m->len;          /* m may be l itself */
    lgrow(l, l->len + n);
    for (long i = 0; i < n; i++) l->v[l->len + i] = m->v[i];
    l->len += n;
    return 0;
}

TyList *ty_lrep(TyList *a, long n)
{
    if (n < 0) n = 0;
    TyList *l = ty_lnew(a->len * n);
    for (long i = 0; i < n; i++)
        for (long k = 0; k < a->len; k++) l->v[l->len++] = a->v[k];
    return l;
}

TyList *ty_lslice(TyList *a, long lo, long hi, long step, long has)
{
    long k = ty_slice_ix(a->len, &lo, hi, &step, has);
    TyList *l = ty_lnew(k);
    for (long i = 0; i < k; i++) l->v[i] = a->v[lo + i * step];
    l->len = k;
    return l;
}

long ty_lext(TyList *l, long max, char *tc)
{
    if (!l->len) ty_fail("ValueError", max ? "max() iterable argument is empty" : "min() iterable argument is empty");
    long v = l->v[0];
    for (long i = 1; i < l->len; i++) v = ty_minmax(v, l->v[i], tc, max);
    return v;
}

long ty_lsum(TyList *l)
{
    long s = 0;
    for (long i = 0; i < l->len; i++) s += l->v[i];
    return s;
}
