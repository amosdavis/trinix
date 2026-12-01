/* trivm_assign.c - the trivm back end: assignments, ++/-- and calls.
 *
 * Arguments are pushed right to left; a struct argument is copied onto
 * the stack, a two-word one pushed hi first. A struct result goes
 * through a hidden pointer pushed last (docs/TOOLCHAIN.md).
 */
#include "../trc.h"
#include "trivm.h"

static void store_var(struct node *v)
{
    struct sym *s = v->sym;
    if (s->reg) {
        if (is_char(v->ty)) gen_convert(v->ty, ty_int);   /* what STT would keep */
        emit("MOV r%d, r1", s->reg);
        return;
    }
    if (s->kind == S_LOCAL) { emit("%s r1, %ld(fp)", tv_st(v->ty), s->off); return; }
    s->used = 1;
    emit("MOVI r2, %s", s->asmname);
    emit("%s r1, 0(r2)", tv_st(v->ty));
}

/* r1 = r1 mod m in 0..m-1 (unsigned wrap-around) */

static void trunc_char(struct type *dst, struct node *src) { gen_convert(dst, src->ty); }

void gen_assign(struct node *n)
{
    struct node *a = n->a, *b = n->b;
    if (a->ty->kind == TY_STRUCT) {
        gen_expr(b);
        emit("PUSH r1");
        gen_addr(a);
        emit("MOV r2, r1");
        emit("POP r1");
        gen_copy(a->ty->size);
        return;
    }
    if (is_local_scalar(a) || is_global_scalar(a)) {
        gen_expr(b);
        trunc_char(a->ty, b);
        store_var(a);
        return;
    }
    int r;
    long o, inc;
    if (reg_lvalue(a, &r, &o, &inc)) {
        gen_expr(b);
        trunc_char(a->ty, b);
        emit("%s r1, %ld(r%d)", tv_st(a->ty), o, r);
        if (inc) emit("ADDI r%d, r%d, %ld", r, r, inc);
        return;
    }
    struct node *xb, *xi;
    long xd;
    if (a->kind == N_DEREF && indexed(a->a, a->ty, &xb, &xi, &xd) &&
        (regof(xb) || tv_simple(xb)) && (regof(xi) || tv_simple(xi))) {   /* p[i] = b: STWX/STTX */
        int rb = regof(xb), ri = regof(xi);
        gen_expr(b);
        trunc_char(a->ty, b);
        if (!rb) { gen_simple(xb, 3); rb = 3; }
        if (!ri) { gen_simple(xi, 2); ri = 2; }
        emit("%s r1, r%d, r%d, %ld", is_char(a->ty) ? "STTX" : "STWX", rb, ri, xd);
        return;
    }
    if (tv_simple(b)) {
        gen_addr(a);
        gen_simple(b, 2);
        emit("MOV r3, r1");
        emit("MOV r1, r2");
        trunc_char(a->ty, b);
        emit("%s r1, 0(r3)", tv_st(a->ty));
        return;
    }
    gen_expr(b);
    trunc_char(a->ty, b);
    emit("PUSH r1");
    gen_addr(a);
    emit("MOV r3, r1");
    emit("POP r1");
    emit("%s r1, 0(r3)", tv_st(a->ty));
}

void gen_opassign(struct node *n, int want)
{
    struct node *a = n->a, *b = n->b;
    int r = regof(a), op = n->op;
    if (r && !tv_unsigned(a->ty) && !is_char(a->ty) && op >= OP_ADD && op <= OP_MOD) {   /* x op= b in place */
        static char *rname[] = {0, "ADD", "SUB", "MUL", "DIV", "MOD"};
        static char *iname[] = {0, "ADDI", "ADDI", "MULI", "DIVI", "MODI"};
        if (b->kind == N_NUM && fits12(b->val)) {
            if ((op == OP_DIV || op == OP_MOD) && b->val == 0) error("division by zero", 0);
            emit("%s r%d, r%d, %ld", iname[op], r, r, op == OP_SUB ? -b->val : b->val);
        } else if (regof(b)) emit("%s r%d, r%d, r%d", rname[op], r, r, regof(b));
        else {
            gen_expr(b);
            emit("%s r%d, r%d, r1", rname[op], r, r);
        }
        if (want) emit("MOV r1, r%d", r);
        return;
    }
    if (is_local_scalar(a) || is_global_scalar(a)) {
        long um = tv_unsigned(a->ty) ? a->ty->umod : 0;
        if (!right_first(n->op, a, n->b, um)) {
            gen_simple(a, 1);
            umod_ctx = um;
            binop_r1(n->op, n->b);
            umod_ctx = 0;
        }
        gen_convert(a->ty, ty_int);
        store_var(a);
        return;
    }
    long ro, rinc;
    if (!is_flt(a->ty) && reg_lvalue(a, &r, &ro, &rinc) && !rinc) {   /* p->x op= b */
        emit("%s r1, %ld(r%d)", tv_ld(a->ty), ro, r);
        umod_ctx = tv_unsigned(a->ty) ? a->ty->umod : 0;
        binop_r1(n->op, n->b);
        umod_ctx = 0;
        gen_convert(a->ty, ty_int);
        emit("%s r1, %ld(r%d)", tv_st(a->ty), ro, r);
        return;
    }
    gen_addr(a);
    emit("PUSH r1");
    emit("%s r1, 0(r1)", tv_ld(a->ty));
    umod_ctx = tv_unsigned(a->ty) ? a->ty->umod : 0;
    binop_r1(n->op, n->b);
    umod_ctx = 0;
    gen_convert(a->ty, ty_int);
    emit("POP r2");
    emit("%s r1, 0(r2)", tv_st(a->ty));
}

/* ++/--: post = the value is the old one; want = the value is used */
void gen_incdec(struct node *n, int post, int want)
{
    struct node *a = n->a;
    if (is_flt(a->ty)) {                         /* float: x += 1.0 */
        gen_addr(a);
        emit("MOV r3, r1");
        emit("LDW r1, 0(r3)");
        if (post) emit("PUSH r1");
        emit("MOVI r2, %ld", n->val > 0 ? 1L : -1L);
        emit("FCVTIF r2, r2");
        emit("FADD r1, r1, r2");
        emit("STW r1, 0(r3)");
        if (post) emit("POP r1");
        return;
    }
    int wrap = tv_unsigned(a->ty);
    int r = regof(a);
    if (r && !wrap && !is_char(a->ty)) {
        if (post && want) emit("MOV r1, r%d", r);
        emit("ADDI r%d, r%d, %ld", r, r, n->val);
        if (!post && want) emit("MOV r1, r%d", r);
        return;
    }
    long ro, rinc;
    if (!wrap && reg_lvalue(a, &r, &ro, &rinc)) {           /* p->n++, *p += ... */
        emit("%s r1, %ld(r%d)", tv_ld(a->ty), ro, r);
        emit("ADDI r1, r1, %ld", n->val);
        emit("%s r1, %ld(r%d)", tv_st(a->ty), ro, r);
        if (rinc) emit("ADDI r%d, r%d, %ld", r, r, rinc);
        if (post && want) emit("ADDI r1, r1, %ld", -n->val);
        return;
    }
    if (is_local_scalar(a) || is_global_scalar(a)) {
        gen_simple(a, 1);
        if (wrap && post) emit("PUSH r1");
        emit("ADDI r1, r1, %ld", n->val);
        if (wrap) gen_convert(a->ty, ty_int);
        store_var(a);
    } else {
        gen_addr(a);
        emit("MOV r3, r1");
        emit("%s r1, 0(r3)", tv_ld(a->ty));
        if (wrap && post) emit("PUSH r1");
        emit("ADDI r1, r1, %ld", n->val);
        if (wrap) { emit("PUSH r3"); gen_convert(a->ty, ty_int); emit("POP r3"); }
        emit("%s r1, 0(r3)", tv_st(a->ty));
    }
    if (wrap && post) { emit("POP r1"); return; }
    if (post && want) emit("ADDI r1, r1, %ld", -n->val);
}

void gen_call(struct node *n)
{
    struct node *args[64];
    int k = 0, words = 0;
    for (struct node *a = n->args; a; a = a->next) {
        if (k >= 64) fatal("too many arguments", 0);
        args[k++] = a;
    }
    for (int i = k - 1; i >= 0; i--) {
        if (args[i]->ty->kind == TY_STRUCT) {      /* by value: copy onto the stack */
            long w = (args[i]->ty->size + 2) / 3;
            gen_addr(args[i]);
            emit("ADDI sp, sp, %ld", -3 * w);
            for (long k = 0; k < w; k++) {
                emit("LDW r2, %ld(r1)", 3 * k);
                emit("STW r2, %ld(sp)", 3 * k);
            }
            words += (int)w;
            continue;
        }
        gen_expr(args[i]);
        if (is_wide(args[i]->ty)) {               /* two words, lo lowest */
            emit("LDW r2, 3(r1)");
            emit("PUSH r2");
            emit("LDW r2, 0(r1)");
            emit("PUSH r2");
            words += 2;
        } else {
            emit("PUSH r1");
            words++;
        }
    }
    long sret = 0;
    if (n->ty->kind == TY_STRUCT) {               /* hidden pointer to the result */
        sret = new_temp(n->ty->size);
        emit("ADDI r1, fp, %ld", sret);
        emit("PUSH r1");
        words++;
    }
    struct node *f = n->a;
    if (f->kind == N_VAR && f->sym->kind == S_FUNC) {
        f->sym->used = 1;
        emit("CALL %s", f->sym->asmname);
    } else {
        gen_expr(f);
        emit("JALR lr, r1, 0");
    }
    if (words) emit("ADDI sp, sp, %d", words * 3);
    if (sret) emit("ADDI r1, fp, %ld", sret);
}


void gen_call_value(struct node *n) { gen_call(n); }
