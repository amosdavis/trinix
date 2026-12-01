/* trivm_expr.c - the trivm back end: expressions.
 *
 * Result of every expression is left in r1. r2..r8 are scratch and may
 * be clobbered by any gen_* call; values that must survive a nested
 * expression are pushed. Struct-typed expressions yield their address.
 * Loads and stores of p[i] use LDWX/STWX; operands that live in
 * registers (regs.c) are used in place.
 */
#include "../trc.h"
#include "trivm.h"

int is_char(struct type *t) { return t->kind == TY_CHAR; }
char *tv_ld(struct type *t) { return is_char(t) ? "LDT" : "LDW"; }
char *tv_st(struct type *t) { return is_char(t) ? "STT" : "STW"; }

int is_aggr(struct type *t)
{
    return t->kind == TY_ARRAY || t->kind == TY_STRUCT || t->kind == TY_FUNC || t->wide;
}

int is_local_scalar(struct node *n)
{
    return n->kind == N_VAR && n->sym->kind == S_LOCAL && !is_aggr(n->ty);
}

int is_global_scalar(struct node *n)
{
    return n->kind == N_VAR && n->sym->kind != S_LOCAL && !is_aggr(n->ty);
}

/* a cast that generates no code (gen_convert would emit nothing): a
 * word to a word of the same kind, a pointer to a pointer */
static int nop_cast(struct type *dst, struct type *src)
{
    if (!dst || !src || is_flt(dst) || is_flt(src) || is_wide(dst) || is_wide(src)) return 0;
    if (dst->kind == TY_VOID || dst->kind == TY_STRUCT || src->kind == TY_STRUCT) return 0;
    if (dst->kind != TY_INT && dst->kind != TY_CHAR) return 1;
    if (int32_conv && dst->kind == TY_INT && !dst->umod && !is_wide(dst) && src->umod == UMOD32) return 0;
    if (dst->umod) return src->umod && src->umod <= dst->umod && (src->kind == TY_INT || src->kind == TY_CHAR);
    return !(is_char(dst) && !is_char(src));
}

/* n without the casts that cost nothing: (long)x is x when x is a word */
struct node *tv_bare(struct node *n)
{
    while (n->kind == N_CAST && n->a && nop_cast(n->ty, n->a->ty)) n = n->a;
    return n;
}

/* expressions that can be loaded into any register without scratch */
int tv_simple(struct node *n)
{
    if (is_wide(n->ty)) return 0;
    n = tv_bare(n);
    if (is_wide(n->ty)) return 0;
    if (n->kind == N_NUM || n->kind == N_STR) return 1;
    if (n->kind == N_VAR) return 1;
    return 0;
}

void gen_simple(struct node *n, int r)
{
    n = tv_bare(n);
    if (n->kind == N_NUM) { tv_li(r, n->val); return; }
    if (n->kind == N_STR) { emit("MOVI r%d, .S%d", r, n->strid); return; }
    struct sym *s = n->sym;
    if (s->kind == S_LOCAL) {
        if (s->reg) { emit("MOV r%d, r%d", r, s->reg); return; }
        if (is_aggr(n->ty)) emit("ADDI r%d, fp, %ld", r, s->off);
        else emit("%s r%d, %ld(fp)", tv_ld(n->ty), r, s->off);
        return;
    }
    s->used = 1;
    emit("MOVI r%d, %s", r, s->asmname);
    if (!is_aggr(n->ty)) emit("%s r%d, 0(r%d)", tv_ld(n->ty), r, r);
}

void gen_addr(struct node *n)
{
    switch (n->kind) {
    case N_VAR:
        if (n->sym->reg) error("internal: address of a register variable", n->sym->name);
        if (n->sym->kind == S_LOCAL) emit("ADDI r1, fp, %ld", n->sym->off);
        else { n->sym->used = 1; emit("MOVI r1, %s", n->sym->asmname); }
        return;
    case N_DEREF:
        gen_expr(n->a);
        return;
    case N_MEMBER:
        gen_addr(n->a);
        if (n->val) emit("ADDI r1, r1, %ld", n->val);
        return;
    case N_STR:
        emit("MOVI r1, .S%d", n->strid);
        return;
    }
    if (n->ty->kind == TY_STRUCT) { gen_expr(n); return; }
    error("cannot take the address of this expression", 0);
}

/* copy `size` trytes from address r1 to address r2; result r1 = r2 */
void gen_copy(long size)
{
    long i;
    if (size <= 45) {
        for (i = 0; i + 3 <= size; i += 3) {
            emit("LDW r3, %ld(r1)", i);
            emit("STW r3, %ld(r2)", i);
        }
        for (; i < size; i++) {
            emit("LDT r3, %ld(r1)", i);
            emit("STT r3, %ld(r2)", i);
        }
    } else {
        int l = new_label();
        emit("MOVI r3, 0");
        label(l);
        emit("ADD r4, r1, r3");
        emit("LDT r5, 0(r4)");
        emit("ADD r4, r2, r3");
        emit("STT r5, 0(r4)");
        emit("ADDI r3, r3, 1");
        tv_li(4, size);
        emit("CMP r3, r4");
        emit("B lt, .L%d", l);
    }
    emit("MOV r1, r2");
}

void gen_store_local(long off, struct type *t)
{
    if (is_char(t)) emit("STT r1, %ld(fp)", off);
    else emit("STW r1, %ld(fp)", off);
}


/* p[i] with word or tryte elements: the address is base + i*3 (+ d),
 * or base + i (+ d) for trytes, which LDWX/LDTX and STWX/STTX take in
 * one instruction (docs/ISA.md). Returns 1 and the parts. */
int indexed(struct node *addr, struct type *t, struct node **base, struct node **idx, long *d)
{
    if (is_aggr(t)) return 0;
    *d = 0;
    if (addr->kind == N_BIN && addr->op == OP_ADD && addr->b->kind == N_NUM &&
        addr->b->val >= -1093 && addr->b->val <= 1093) {
        *d = addr->b->val;
        addr = addr->a;
    }
    if (addr->kind != N_BIN || addr->op != OP_ADD || addr->a->ty->kind != TY_PTR || is_wide(addr->b->ty)) return 0;
    struct node *i = addr->b;
    if (!is_char(t)) {
        if (i->kind != N_BIN || i->op != OP_MUL || i->b->kind != N_NUM || i->b->val != 3) return 0;
        i = i->a;
    }
    if (is_wide(i->ty) || is_flt(i->ty) || i->kind == N_NUM) return 0;
    *base = addr->a;
    *idx = i;
    return 1;
}

/* r1 = *addr through LDWX/LDTX when the parts allow it */
static int load_indexed(struct node *addr, struct type *t)
{
    struct node *base, *idx;
    long d;
    if (!indexed(addr, t, &base, &idx, &d)) return 0;
    int rb = regof(base), ri = regof(idx);
    char *op = is_char(t) ? "LDTX" : "LDWX";
    if (rb && ri) emit("%s r1, r%d, r%d, %ld", op, rb, ri, d);
    else if (rb) { gen_expr(idx); emit("%s r1, r%d, r1, %ld", op, rb, d); }
    else if (ri) { gen_expr(base); emit("%s r1, r1, r%d, %ld", op, ri, d); }
    else if (tv_simple(base)) { gen_expr(idx); gen_simple(base, 2); emit("%s r1, r2, r1, %ld", op, d); }
    else if (tv_simple(idx)) { gen_expr(base); gen_simple(idx, 2); emit("%s r1, r1, r2, %ld", op, d); }
    else return 0;
    return 1;
}

static void tv_load(struct type *t)
{
    if (is_aggr(t)) return;
    emit("%s r1, 0(r1)", tv_ld(t));
}


/* the register home of a variable (regs.c), or 0 */
int regof(struct node *n)
{
    n = tv_bare(n);
    return n->kind == N_VAR && n->sym->kind == S_LOCAL ? n->sym->reg : 0;
}



/* Is lv (*p, p[k], p->m, *p++) at a constant offset from a pointer
 * that lives in a register? Then it can be loaded or stored with one
 * instruction: *r = the register, *o = the offset, *inc = what p++
 * adds afterwards. */
int reg_lvalue(struct node *lv, int *r, long *o, long *inc)
{
    *inc = 0;
    if (lv->kind == N_MEMBER) {
        if (!reg_lvalue(lv->a, r, o, inc) || *inc) return 0;
        *o += lv->val;
        return fits12(*o);
    }
    if (lv->kind != N_DEREF) return 0;
    struct node *x = lv->a;
    *o = 0;
    if ((*r = regof(x))) return 1;
    if (x->kind == N_BIN && (x->op == OP_ADD || x->op == OP_SUB) && x->b->kind == N_NUM &&
        fits12(x->b->val) && (*r = regof(x->a))) {
        *o = x->op == OP_ADD ? x->b->val : -x->b->val;
        return 1;
    }
    if (x->kind == N_POSTINC && !tv_unsigned(x->ty) && (*r = regof(x->a))) {
        *inc = x->val;
        return 1;
    }
    return 0;
}

/* does evaluating n leave memory alone (no calls, no stores but to
 * register variables)? Then a load may move to the other side of it. */
static int mem_pure(struct node *n)
{
    if (!n) return 1;
    if (n->kind == N_CALL) return 0;
    if ((n->kind == N_ASSIGN || n->kind == N_OPASSIGN || n->kind == N_PREINC || n->kind == N_POSTINC) &&
        !regof(n->a)) return 0;
    return mem_pure(n->a) && mem_pure(n->b) && mem_pure(n->c);
}

/* a op b with a simple and b not: compute b first, so a can be loaded
 * straight into r2 instead of being pushed around b. Returns 0 when the
 * operator needs the usual left-to-right sequence. */
int right_first(int op, struct node *a, struct node *b, long um)
{
    int ar = 0;
    long ao = 0, ainc = 0;
    if (tv_simple(b) || is_wide(b->ty) || is_flt(b->ty) || regof(a)) return 0;
    if (!tv_simple(a)) {                 /* *p, p->m: one load, if b cannot change it */
        a = tv_bare(a);
        if (is_flt(a->ty) || is_wide(a->ty) || is_aggr(a->ty) || !reg_lvalue(a, &ar, &ao, &ainc) || ainc ||
            !mem_pure(b))
            return 0;
    }
    if (!((op >= OP_ADD && op <= OP_MOD) || is_cmp(op) || op >= 100)) return 0;
    if (um == UMOD32 && op == OP_MUL) return 0;
    static char *rname[] = {0, "ADD", "SUB", "MUL", "DIV", "MOD"};
    gen_expr(b);
    if (ar) emit("%s r2, %ld(r%d)", tv_ld(a->ty), ao, ar);
    else gen_simple(a, 2);
    if (is_cmp(op)) emit("CMP r2, r1");
    else if (op >= 100) emit("%s r1, r2, r1", tname(op));
    else emit("%s r1, r2, r1", rname[op]);
    return 1;
}

/* __text(x, pos, len) and __tins(x, v, pos, len): n->val = pos + 27*len */
static void gen_field(struct node *n)
{
    int rx = regof(n->a);
    if (n->op == 104) {
        if (!rx) { gen_expr(n->a); rx = 1; }
        emit("TEXT r1, r%d, %ld", rx, n->val);
        return;
    }
    int rv = regof(n->b);
    if (!rv) {
        gen_expr(n->b);
        emit("MOV r2, r1");
        rv = 2;
    }
    if (rx) emit("MOV r1, r%d", rx);
    else if (tv_simple(n->a)) gen_simple(n->a, 1);
    else if (rv == 2) {
        emit("PUSH r2");
        gen_expr(n->a);
        emit("POP r2");
    } else gen_expr(n->a);
    emit("TINS r1, r%d, %ld", rv, n->val);
}

static void gen_bin(struct node *n)
{
    if (n->op == 104 || n->op == 105) { gen_field(n); return; }
    if (n->op == 106) {                               /* __tsum(x): TSUM */
        int rx = regof(n->a);
        if (!rx) { gen_expr(n->a); rx = 1; }
        emit("TSUM r1, r%d", rx);
        return;
    }
    if (is_flt(n->a->ty)) {
        int op = n->op;
        if (is_cmp(op)) {
            int l = new_label();
            gen_fp_cmp(n, &op);
            emit("MOVI r1, 1");
            emit("B %s, .L%d", cond_name(op, 0), l);
            emit("MOVI r1, 0");
            label(l);
            return;
        }
        static char *fop[] = {0, "FADD", "FSUB", "FMUL", "FDIV"};
        gen_expr(n->a);
        emit("PUSH r1");
        gen_expr(n->b);
        emit("POP r2");
        emit("%s r1, r2, r1", fop[op]);
        return;
    }
    if (is_cmp(n->op) && is_wide(n->a->ty)) {
        int l = new_label();
        gen_wide_cmp(n);
        emit("MOVI r1, 1");
        emit("B %s, .L%d", cond_name(n->op, 0), l);
        emit("MOVI r1, 0");
        label(l);
        return;
    }
    long um = tv_unsigned(n->ty) ? n->ty->umod : 0;
    if (regof(n->a)) {
        umod_ctx = um;
        binop(n->op, regof(n->a), n->b);
        umod_ctx = 0;
    } else if (!right_first(n->op, n->a, n->b, um)) {
        gen_expr(n->a);
        umod_ctx = um;
        binop_r1(n->op, n->b);
        umod_ctx = 0;
    }
    if (tv_unsigned(n->ty) && (n->op == OP_ADD || n->op == OP_SUB || n->op == OP_MUL || n->op == OP_SHL)) {
        wrap_r1(n->ty->umod);
        return;
    }
    if (is_cmp(n->op)) {
        int l = new_label();
        emit("MOVI r1, 1");
        emit("B %s, .L%d", cond_name(n->op, 0), l);
        emit("MOVI r1, 0");
        label(l);
    }
}

void gen_cond(struct node *n, int target, int jump_if)
{
    int skip;
    switch (n->kind) {
    case N_NUM:
        if ((n->val != 0) == jump_if) emit_jump(target);
        return;
    case N_NOT:
        gen_cond(n->a, target, !jump_if);
        return;
    case N_LAND:
        if (!jump_if) { gen_cond(n->a, target, 0); gen_cond(n->b, target, 0); return; }
        skip = new_label();
        gen_cond(n->a, skip, 0);
        gen_cond(n->b, target, 1);
        label(skip);
        return;
    case N_LOR:
        if (jump_if) { gen_cond(n->a, target, 1); gen_cond(n->b, target, 1); return; }
        skip = new_label();
        gen_cond(n->a, skip, 1);
        gen_cond(n->b, target, 0);
        label(skip);
        return;
    case N_BIN:
        if (is_cmp(n->op) && is_flt(n->a->ty)) {
            int op = n->op;
            gen_fp_cmp(n, &op);
            emit("B %s, .L%d", cond_name(op, !jump_if), target);
            return;
        }
        if (is_cmp(n->op) && is_wide(n->a->ty)) {
            gen_wide_cmp(n);
            emit("B %s, .L%d", cond_name(n->op, !jump_if), target);
            return;
        }
        if (is_cmp(n->op)) {
            if (regof(n->a)) binop(n->op, regof(n->a), n->b);
            else if (!right_first(n->op, n->a, n->b, 0)) {
                gen_expr(n->a);
                binop_r1(n->op, n->b);
            }
            emit("B %s, .L%d", cond_name(n->op, !jump_if), target);
            return;
        }
        break;
    }
    if (is_flt(n->ty)) {
        gen_fp_test(n);
        emit("B %s, .L%d", jump_if ? "ne" : "eq", target);
        return;
    }
    if (regof(n)) {
        emit("CMPI r%d, 0", regof(n));
        emit("B %s, .L%d", jump_if ? "ne" : "eq", target);
        return;
    }
    if (is_wide(n->ty)) gen_wide_test(n); else gen_expr(n);
    emit("CMPI r1, 0");
    emit("B %s, .L%d", jump_if ? "ne" : "eq", target);
}



void gen_expr(struct node *n)
{
    if (is_wide(n->ty)) { gen_wide(n); return; }
    int l1, l2, rr;
    long ro, rinc;
    switch (n->kind) {
    case N_NUM: case N_STR: case N_VAR:
        gen_simple(n, 1);
        return;
    case N_DEREF:
        if (!is_aggr(n->ty) && reg_lvalue(n, &rr, &ro, &rinc)) {
            emit("%s r1, %ld(r%d)", tv_ld(n->ty), ro, rr);
            if (rinc) emit("ADDI r%d, r%d, %ld", rr, rr, rinc);
            return;
        }
        if (load_indexed(n->a, n->ty)) return;
        if (n->a->kind == N_BIN && n->a->op == OP_ADD && n->a->b->kind == N_NUM &&
            fits12(n->a->b->val) && !is_aggr(n->ty)) {
            gen_expr(n->a->a);
            emit("%s r1, %ld(r1)", tv_ld(n->ty), n->a->b->val);
            return;
        }
        gen_expr(n->a);
        tv_load(n->ty);
        return;
    case N_MEMBER:
        if (!is_aggr(n->ty) && reg_lvalue(n, &rr, &ro, &rinc)) {
            emit("%s r1, %ld(r%d)", tv_ld(n->ty), ro, rr);
            return;
        }
        if (!is_aggr(n->ty) && fits12(n->val)) {
            gen_addr(n->a);
            emit("%s r1, %ld(r1)", tv_ld(n->ty), n->val);
            return;
        }
        gen_addr(n);
        tv_load(n->ty);
        return;
    case N_ADDR:
        if (n->a->kind == N_VAR && n->a->ty->kind == TY_FUNC) { gen_simple(n->a, 1); return; }
        gen_addr(n->a);
        return;
    case N_CAST:
        gen_expr(n->a);
        gen_convert(n->ty, n->a->ty);
        return;
    case N_FNUM:
        tv_li(1, n->w_lo);
        return;
    case N_NEG:
        gen_expr(n->a);
        if (is_flt(n->ty)) { emit("FNEG r1, r1"); return; }
        emit("SUB r1, r0, r1");
        if (tv_unsigned(n->ty)) wrap_r1(n->ty->umod);
        return;
    case N_TNOT:
        gen_expr(n->a);
        emit("SUB r1, r0, r1");
        emit("ADDI r1, r1, -1");
        if (tv_unsigned(n->ty)) wrap_r1(n->ty->umod);
        return;
    case N_NOT: case N_LAND: case N_LOR:
        l1 = new_label();
        l2 = new_label();
        gen_cond(n, l1, 0);
        emit("MOVI r1, 1");
        emit_jump(l2);
        label(l1);
        emit("MOVI r1, 0");
        label(l2);
        return;
    case N_BIN:
        gen_bin(n);
        return;
    case N_COND:
        l1 = new_label();
        l2 = new_label();
        gen_cond(n->a, l1, 0);
        gen_expr(n->b);
        emit_jump(l2);
        label(l1);
        gen_expr(n->c);
        label(l2);
        return;
    case N_ASSIGN: gen_assign(n); return;
    case N_OPASSIGN: gen_opassign(n, 1); return;
    case N_PREINC: gen_incdec(n, 0, 1); return;
    case N_POSTINC: gen_incdec(n, 1, 1); return;
    case N_CALL: gen_call(n); return;
    case N_COMMA:
        gen_void(n->a);
        gen_expr(n->b);
        return;
    }
    error("internal: unknown node", 0);
}

/* an expression whose value is not used */
void gen_void(struct node *n)
{
    switch (n->kind) {
    case N_PREINC: case N_POSTINC:
        if (is_wide(n->ty)) break;
        gen_incdec(n, 0, 0);
        return;
    case N_COMMA:
        gen_void(n->a);
        gen_void(n->b);
        return;
    case N_CAST:
        if (n->ty->kind == TY_VOID) { gen_void(n->a); return; }
        break;
    case N_OPASSIGN:
        if (is_wide(n->ty)) break;
        gen_opassign(n, 0);
        return;
    }
    gen_expr(n);
}

