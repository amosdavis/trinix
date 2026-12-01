/* cppif.c - the value of an #if or #elif line, for cpp.c.
 *
 * After macro expansion (cpp.c), the usual C operators, ?: included, in
 * intmax_t and uintmax_t: 64 bits, exact on every host (cval.c). A value
 * is unsigned when it has a U suffix, does not fit intmax_t, or meets an
 * unsigned operand. Each cx_* leaves the value in *r and returns 1 when
 * it is unsigned.
 */
#include "trc.h"

static struct tok *ct;

static int cx_cond(struct cval *r);

static int cx_isop(char *s) { return ct && ct->kind == T_PUNCT && !strcmp(ct->s, s); }
static void cx_bool(struct cval *r, int b) { cv_set(r, b ? 1 : 0); }
static void cx_copy(struct cval *r, struct cval *a) { r->lo = a->lo; r->hi = a->hi; }

static int cx_prim(struct cval *r)
{
    int u;
    cv_set(r, 0);
    if (!ct) return 0;
    if (cx_isop("(")) {
        ct = ct->next;
        u = cx_cond(r);
        if (cx_isop(")")) ct = ct->next;
        return u;
    }
    if (cx_isop("!")) { ct = ct->next; cx_prim(r); cx_bool(r, cv_iszero(r)); return 0; }
    if (cx_isop("-")) { ct = ct->next; u = cx_prim(r); cv_neg(r, r); return u; }
    if (cx_isop("+")) { ct = ct->next; return cx_prim(r); }
    if (cx_isop("~")) { ct = ct->next; u = cx_prim(r); cv_not(r, r); return u; }
    if (ct->kind == T_NUM) {
        if (ct->slen / 2 % 2) { r->lo = ct->w_lo; r->hi = ct->w_hi; }   /* beyond a word: the limbs */
        else cv_set(r, ct->val);
        u = ct->slen % 2 || (ct->slen / 2 % 2 && cv_isneg(r));
        ct = ct->next;
        return u;
    }
    ct = ct->next;                      /* a name no macro replaced: 0 */
    return 0;
}

static int cx_mul(struct cval *r)
{
    struct cval b, q, m;
    int u = cx_prim(r), ub, op;
    for (;;) {
        op = cx_isop("*") ? 1 : cx_isop("/") ? 2 : cx_isop("%") ? 3 : 0;
        if (!op) return u;
        ct = ct->next;
        ub = cx_prim(&b);
        u = u || ub;
        if (op == 1) cv_mul(r, r, &b);
        else if (!cv_div(&q, &m, r, &b, u)) cv_set(r, 0);       /* x / 0 is 0 here */
        else cx_copy(r, op == 2 ? &q : &m);
    }
}

static int cx_add(struct cval *r)
{
    struct cval b;
    int u = cx_mul(r), ub;
    for (;;) {
        if (cx_isop("+")) { ct = ct->next; ub = cx_mul(&b); u = u || ub; cv_add(r, r, &b); }
        else if (cx_isop("-")) { ct = ct->next; ub = cx_mul(&b); u = u || ub; cv_sub(r, r, &b); }
        else return u;
    }
}

/* the type of a shift is its left operand's; a count outside 0..63 gives
 * what the count 64 would */
static int cx_shift(struct cval *r)
{
    struct cval b;
    int u = cx_add(r), left;
    for (;;) {
        if (cx_isop("<<")) left = 1;
        else if (cx_isop(">>")) left = 0;
        else return u;
        ct = ct->next;
        cx_add(&b);
        long n = cv_long(&b);
        if (n < 0 || n > 63) {
            if (left || u || !cv_isneg(r)) cv_set(r, 0); else cv_set(r, -1);
        } else if (left) cv_shl(r, r, n);
        else cv_shr(r, r, n, u);
    }
}

static int cx_rel(struct cval *r)
{
    struct cval b;
    int u = cx_shift(r), ub, c;
    for (;;) {
        int op = cx_isop("<") ? 1 : cx_isop(">") ? 2 : cx_isop("<=") ? 3 : cx_isop(">=") ? 4 : 0;
        if (!op) return u;
        ct = ct->next;
        ub = cx_shift(&b);
        c = cv_cmp(r, &b, u || ub);
        cx_bool(r, op == 1 ? c < 0 : op == 2 ? c > 0 : op == 3 ? c <= 0 : c >= 0);
        u = 0;
    }
}

static int cx_eq(struct cval *r)
{
    struct cval b;
    int u = cx_rel(r);
    for (;;) {
        int ne;
        if (cx_isop("==")) ne = 0;
        else if (cx_isop("!=")) ne = 1;
        else return u;
        ct = ct->next;
        cx_rel(&b);
        cx_bool(r, (cv_cmp(r, &b, 1) != 0) == ne);
        u = 0;
    }
}

static int cx_band(struct cval *r)
{
    struct cval b;
    int u = cx_eq(r), ub;
    while (cx_isop("&")) { ct = ct->next; ub = cx_eq(&b); u = u || ub; cv_and(r, r, &b); }
    return u;
}

static int cx_bxor(struct cval *r)
{
    struct cval b;
    int u = cx_band(r), ub;
    while (cx_isop("^")) { ct = ct->next; ub = cx_band(&b); u = u || ub; cv_xor(r, r, &b); }
    return u;
}

static int cx_bor(struct cval *r)
{
    struct cval b;
    int u = cx_bxor(r), ub;
    while (cx_isop("|")) { ct = ct->next; ub = cx_bxor(&b); u = u || ub; cv_or(r, r, &b); }
    return u;
}

static int cx_and(struct cval *r)
{
    struct cval b;
    int u = cx_bor(r);
    while (cx_isop("&&")) { ct = ct->next; cx_bor(&b); cx_bool(r, !cv_iszero(r) && !cv_iszero(&b)); u = 0; }
    return u;
}

static int cx_or(struct cval *r)
{
    struct cval b;
    int u = cx_and(r);
    while (cx_isop("||")) { ct = ct->next; cx_and(&b); cx_bool(r, !cv_iszero(r) || !cv_iszero(&b)); u = 0; }
    return u;
}

static int cx_cond(struct cval *r)
{
    struct cval a, b;
    int u = cx_or(r), ua, ub;
    if (!cx_isop("?")) return u;
    ct = ct->next;
    ua = cx_cond(&a);
    if (cx_isop(":")) ct = ct->next;
    ub = cx_cond(&b);
    cx_copy(r, cv_iszero(r) ? &b : &a);
    return ua || ub;
}

/* the macro-expanded tokens of the line: is it true? */
int pp_if_eval(struct tok *line)
{
    struct cval r;
    ct = line;
    cx_cond(&r);
    return !cv_iszero(&r);
}
