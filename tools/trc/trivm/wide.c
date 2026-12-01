/* trivm_wide.c - the trivm back end: two-word values (long long,
 * int64_t, uint64_t and double).
 *
 * A 64-bit value lives in memory as two words (lo, hi: 32 bits each,
 * see os/lib/rt64.c). Expressions of these types leave the ADDRESS of
 * their value in r1, like structs; intermediate results get a fresh
 * 6-tryte temporary in the frame. Arithmetic calls the runtime helpers
 * with (dst, a, b) pointers. Calls pass a 64-bit argument as two words
 * (lo at the lower address) and return it in r1 (lo) and r2 (hi).
 */
#include "../trc.h"
#include "trivm.h"

long new_temp(long size)
{
    frame_size += (size + 2) / 3 * 3;
    return -frame_size;
}

static void li2(int r, long v)
{
    if (v <= 64570080L && v >= -64570080L) emit("MOVI r%d, %ld", r, v);
    else emit("LI r%d, %ld", r, v);
}

static void call_helper(char *name, int nargs)
{
    emit("CALL %s", name);
    emit("ADDI sp, sp, %d", nargs * 3);
    emit(".extern %s", name);
}

/* r1 = address of the result temp after helper(dst, a[, b]) */
static void binary(char *name, struct node *a, struct node *b, int b_is_count)
{
    long t = new_temp(6);
    gen_wide(a);
    emit("PUSH r1");
    if (b_is_count) gen_expr(is_wide(b->ty) ? mk_cast(b, ty_int) : b);   /* a 64-bit count: its value */
    else gen_wide(b);
    emit("POP r2");
    emit("PUSH r1");                     /* b (or the count) */
    emit("PUSH r2");                     /* a */
    emit("ADDI r1, fp, %ld", t);
    emit("PUSH r1");                     /* dst */
    call_helper(name, 3);
    emit("ADDI r1, fp, %ld", t);
}

static char *op_helper(int op, int uns)
{
    switch (op) {
    case OP_ADD: return "__add64";
    case OP_SUB: return "__sub64";
    case OP_MUL: return "__mul64";
    case OP_DIV: return uns ? "__udiv64" : "__div64";
    case OP_MOD: return uns ? "__umod64" : "__mod64";
    case OP_AND: return "__and64";
    case OP_OR: return "__or64";
    case OP_XOR: return "__xor64";
    case OP_SHL: return "__shl64";
    case OP_SHR: return uns ? "__ushr64" : "__shr64";
    }
    error("operator not supported on 64-bit values", 0);
    return "__add64";
}

/* copy the 64-bit value at r1 into a new temp; r1 = temp */
static void to_temp(void)
{
    long t = new_temp(6);
    emit("LDW r2, 0(r1)");
    emit("STW r2, %ld(fp)", t);
    emit("LDW r2, 3(r1)");
    emit("STW r2, %ld(fp)", t + 3);
    emit("ADDI r1, fp, %ld", t);
}

/* ---- double: r1 = address of the value, like the 64-bit integers;
 * arithmetic loads both operands into register pairs ---- */

static void dtemp(int r)                 /* r:r+1 -> new temp; r1 = temp */
{
    long t = new_temp(6);
    emit("STW r%d, %ld(fp)", r, t);
    emit("STW r%d, %ld(fp)", r + 1, t + 3);
    emit("ADDI r1, fp, %ld", t);
}

void gen_dbl(struct node *n)
{
    long t = 0;
    switch (n->kind) {
    case N_FNUM:
        t = new_temp(6);
        li2(2, n->w_lo);
        emit("STW r2, %ld(fp)", t);
        li2(2, n->w_hi);
        emit("STW r2, %ld(fp)", t + 3);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_CAST:
        if (is_dbl(n->a->ty)) { gen_dbl(n->a); return; }
        gen_expr(n->a);
        gen_convert(ty_double, n->a->ty);
        return;
    case N_BIN: {
        static char *dop[] = {0, "DADD", "DSUB", "DMUL", "DDIV"};
        if (n->op < OP_ADD || n->op > OP_DIV) break;
        gen_dbl(n->a);
        emit("PUSH r1");
        gen_dbl(n->b);
        emit("POP r2");
        emit("LDW r3, 0(r2)");
        emit("LDW r4, 3(r2)");
        emit("LDW r5, 0(r1)");
        emit("LDW r6, 3(r1)");
        emit("%s r3, r3, r5", dop[n->op]);
        dtemp(3);
        return;
    }
    case N_NEG:
        gen_dbl(n->a);
        emit("LDW r2, 0(r1)");
        emit("LDW r3, 3(r1)");
        emit("DNEG r2, r2");
        dtemp(2);
        return;
    case N_ASSIGN:
        gen_dbl(is_dbl(n->b->ty) ? n->b : mk_cast(n->b, ty_double));
        emit("PUSH r1");
        gen_addr(n->a);
        emit("MOV r2, r1");
        emit("POP r1");
        gen_copy(6);
        return;
    case N_PREINC: case N_POSTINC:
        gen_addr(n->a);
        emit("PUSH r1");
        emit("LDW r2, 0(r1)");
        emit("LDW r3, 3(r1)");
        if (n->kind == N_POSTINC) {
            t = new_temp(6);
            emit("STW r2, %ld(fp)", t);
            emit("STW r3, %ld(fp)", t + 3);
        }
        emit("MOVI r4, %ld", n->val > 0 ? 1L : -1L);
        emit("DCVTID r4, r4");
        emit("DADD r2, r2, r4");
        emit("POP r1");
        emit("STW r2, 0(r1)");
        emit("STW r3, 3(r1)");
        if (n->kind == N_POSTINC) emit("ADDI r1, fp, %ld", t);
        return;
    case N_VAR: case N_DEREF: case N_MEMBER: case N_COND: case N_CALL: case N_COMMA:
        gen_wide(n);
        return;
    }
    error("unsupported double expression", 0);
}

/* nz = sign(a - b) for floating operands; > and >= swap the operands so
 * an unordered compare (nz = +1) is false for every ordered test */
void gen_fp_cmp(struct node *n, int *op)
{
    struct node *x = n->a, *y = n->b;
    if (*op == OP_GT || *op == OP_GE) {
        x = n->b;
        y = n->a;
        *op = *op == OP_GT ? OP_LT : OP_LE;
    }
    if (is_dbl(x->ty)) {
        gen_dbl(x);
        emit("PUSH r1");
        gen_dbl(y);
        emit("POP r2");
        emit("LDW r3, 0(r2)");
        emit("LDW r4, 3(r2)");
        emit("LDW r5, 0(r1)");
        emit("LDW r6, 3(r1)");
        emit("DCMP r3, r5");
        return;
    }
    gen_expr(x);
    emit("PUSH r1");
    gen_expr(y);
    emit("POP r2");
    emit("FCMP r2, r1");
}

/* nz = 0 if the floating value of n is zero (NaN counts as nonzero) */
void gen_fp_test(struct node *n)
{
    if (is_dbl(n->ty)) {
        gen_dbl(n);
        emit("LDW r2, 0(r1)");
        emit("LDW r3, 3(r1)");
        emit("MOVI r4, 0");
        emit("MOVI r5, 0");
        emit("DCMP r2, r4");
        return;
    }
    gen_expr(n);
    emit("FCMP r1, r0");
}

void gen_wide(struct node *n)
{
    long t, lo, hi;
    struct cval cv;
    int l1, l2;
    if (is_dbl(n->ty) && n->kind != N_VAR && n->kind != N_DEREF && n->kind != N_MEMBER &&
        n->kind != N_COND && n->kind != N_CALL && n->kind != N_COMMA) {
        gen_dbl(n);
        return;
    }
    switch (n->kind) {
    case N_NUM:
        num_cval(n, &cv);
        lo = cv.lo;
        hi = cv.hi;
        t = new_temp(6);
        li2(2, lo);
        emit("STW r2, %ld(fp)", t);
        li2(2, hi);
        emit("STW r2, %ld(fp)", t + 3);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_VAR: case N_DEREF: case N_MEMBER:
        gen_addr(n);
        return;
    case N_CAST:
        if (is_flt(n->a->ty)) {                  /* float/double -> int64 */
            gen_expr(n->a);
            gen_convert(n->ty, n->a->ty);
            return;
        }
        if (is_wide(n->a->ty)) { gen_wide(n->a); return; }
        t = new_temp(6);
        gen_expr(n->a);
        if (n->a->ty->umod != UMOD32)            /* a u32 is a word already: no int32 wrap */
            gen_convert(ty_int, n->a->ty);
        emit("PUSH r1");
        emit("ADDI r1, fp, %ld", t);
        emit("PUSH r1");
        call_helper(tv_unsigned(n->a->ty) ? "__from_ulong64" : "__from_long64", 2);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_BIN:
        binary(op_helper(n->op, n->ty->wide == 2), n->a, n->b, n->op == OP_SHL || n->op == OP_SHR);
        return;
    case N_NEG: case N_TNOT:
        t = new_temp(6);
        gen_wide(n->a);
        emit("PUSH r1");
        emit("ADDI r1, fp, %ld", t);
        emit("PUSH r1");
        call_helper(n->kind == N_NEG ? "__neg64" : "__not64", 2);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_ASSIGN:
        if (wide_compat(n->b->ty, n->a->ty)) gen_wide(n->b);
        else gen_wide(mk_cast(n->b, n->a->ty));
        emit("PUSH r1");
        gen_addr(n->a);
        emit("MOV r2, r1");
        emit("POP r1");
        gen_copy(6);
        return;
    case N_OPASSIGN: {
        int count = n->op == OP_SHL || n->op == OP_SHR;
        gen_addr(n->a);
        emit("PUSH r1");                         /* lvalue address */
        if (count) gen_expr(is_wide(n->b->ty) ? mk_cast(n->b, ty_int) : n->b);   /* u64 <<= i64 */
        else gen_wide(wide_compat(n->b->ty, n->a->ty) ? n->b : mk_cast(n->b, n->a->ty));
        emit("POP r2");
        emit("PUSH r2");                         /* keep for the result */
        emit("PUSH r1");                         /* b */
        emit("PUSH r2");                         /* a */
        emit("PUSH r2");                         /* dst = a, in place */
        call_helper(op_helper(n->op, n->a->ty->wide == 2), 3);
        emit("POP r1");
        return;
    }
    case N_PREINC: case N_POSTINC: {
        long one = new_temp(6);
        emit("MOVI r2, 1");
        emit("STW r2, %ld(fp)", one);
        emit("STW r0, %ld(fp)", one + 3);
        gen_addr(n->a);
        if (n->kind == N_POSTINC) {
            emit("PUSH r1");
            to_temp();                           /* old value */
            emit("POP r2");
            emit("PUSH r1");
            emit("MOV r1, r2");
        }
        emit("PUSH r1");
        emit("ADDI r3, fp, %ld", one);
        emit("PUSH r3");
        emit("PUSH r1");
        emit("PUSH r1");
        call_helper(n->val > 0 ? "__add64" : "__sub64", 3);
        emit("POP r1");                          /* the lvalue */
        if (n->kind == N_POSTINC) emit("POP r1");
        return;
    }
    case N_COND:
        t = new_temp(6);
        l1 = new_label();
        l2 = new_label();
        gen_cond(n->a, l1, 0);
        gen_wide(wide_compat(n->b->ty, n->ty) ? n->b : mk_cast(n->b, n->ty));
        emit("ADDI r2, fp, %ld", t);
        gen_copy(6);
        emit_jump(l2);
        label(l1);
        gen_wide(wide_compat(n->c->ty, n->ty) ? n->c : mk_cast(n->c, n->ty));
        emit("ADDI r2, fp, %ld", t);
        gen_copy(6);
        label(l2);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_CALL:
        gen_call_value(n);                       /* value comes back in r1:r2 */
        t = new_temp(6);
        emit("STW r1, %ld(fp)", t);
        emit("STW r2, %ld(fp)", t + 3);
        emit("ADDI r1, fp, %ld", t);
        return;
    case N_COMMA:
        gen_expr(n->a);
        gen_wide(n->b);
        return;
    }
    error("unsupported 64-bit expression", 0);
}

/* r1 = 1 if the 64-bit value of n is nonzero */
void gen_wide_test(struct node *n)
{
    gen_wide(n);
    emit("PUSH r1");
    call_helper("__test64", 1);
}

/* comparison of two 64-bit operands; leaves nz = sign(a - b) */
void gen_wide_cmp(struct node *n)
{
    gen_wide(n->a);
    emit("PUSH r1");
    gen_wide(n->b);
    emit("POP r2");
    emit("PUSH r1");
    emit("PUSH r2");
    call_helper(n->a->ty->wide == 2 ? "__ucmp64" : "__cmp64", 2);
    emit("CMPI r1, 0");
}
