/* trivm_ops.c - the trivm back end: operators, constants and conversions.
 *
 * binop computes r1 = rX op b. The C bit operators keep binary
 * two's-complement meaning through runtime helpers (__and __or __xor
 * __shl __shr in libc), or inline arithmetic when one operand is a
 * constant; __tmin/__tmax/__tmul expose the native tritwise ops.
 * Unsigned types wrap by a modulus (wrap_r1); gen_convert converts r1
 * between types, floating ones included.
 */
#include "../trc.h"
#include "trivm.h"

long umod_ctx;                 /* unsigned result modulus of the op being emitted */

static char *helpers_used[32];
static int nhelpers;

void note_helper(char *h)
{
    for (int i = 0; i < nhelpers; i++) if (!strcmp(helpers_used[i], h)) return;
    helpers_used[nhelpers++] = h;
}

void emit_helper_externs(void)
{
    for (int i = 0; i < nhelpers; i++) emit(".extern %s", helpers_used[i]);
}

/* an unsigned type that wraps by its modulus (umod); not the two-word ones */
int tv_unsigned(struct type *t) { return (t->kind == TY_INT || t->kind == TY_CHAR) && t->umod; }

int fits12(long v) { return v <= LIM12 && v >= -LIM12; }

void tv_li(int r, long v)
{
    if (v <= LIM17 && v >= -LIM17) emit("MOVI r%d, %ld", r, v);
    else emit("LI r%d, %ld", r, v);
}

char *cond_name(int op, int negate)
{
    if (negate) {
        if (op == OP_EQ) op = OP_NE; else if (op == OP_NE) op = OP_EQ;
        else if (op == OP_LT) op = OP_GE; else if (op == OP_GE) op = OP_LT;
        else if (op == OP_GT) op = OP_LE; else if (op == OP_LE) op = OP_GT;
    }
    switch (op) {
    case OP_EQ: return "eq";
    case OP_NE: return "ne";
    case OP_LT: return "lt";
    case OP_LE: return "le";
    case OP_GT: return "gt";
    }
    return "ge";
}

int is_cmp(int op) { return op >= OP_EQ && op <= OP_GE; }

char *tname(int op)
{
    return op == 100 ? "TMIN" : op == 101 ? "TMAX" : op == 102 ? "TMUL" : op == 107 ? "TDOT" : "SHL";
}

/* ---- C bit operators with a constant operand, without the helpers ----
 * The helpers (os/lib/rt.c) work on a 41-bit two's-complement window;
 * these sequences give the same results for values within it. */

static long pow2(long k)
{
    long p = 1;
    while (k-- > 0) p = p * 2;
    return p;
}

static int log2_exact(long m)                /* k when m == 2^k, else -1 */
{
    int k = 0;
    if (m <= 0) return -1;
    while (m % 2 == 0) { m = m / 2; k++; }
    return m == 1 ? k : -1;
}

/* r<dst> = r<src> mod d in 0..d-1 (tmp holds d when it is no immediate) */
static void normmod(int dst, int src, long d, int tmp)
{
    int l = new_label();
    if (fits12(d)) {
        emit("MODI r%d, r%d, %ld", dst, src, d);
        emit("B ge, .L%d", l);
        emit("ADDI r%d, r%d, %ld", dst, dst, d);
    } else {
        tv_li(tmp, d);
        emit("MOD r%d, r%d, r%d", dst, src, tmp);
        emit("B ge, .L%d", l);
        emit("ADD r%d, r%d, r%d", dst, dst, tmp);
    }
    label(l);
}

static void addc(int r, long v, int tmp)
{
    if (fits12(v)) emit("ADDI r%d, r%d, %ld", r, r, v);
    else { tv_li(tmp, v); emit("ADD r%d, r%d, r%d", r, r, tmp); }
}

static void cmpc(int r, long v, int tmp)
{
    if (fits12(v)) emit("CMPI r%d, %ld", r, v);
    else { tv_li(tmp, v); emit("CMP r%d, r%d", r, tmp); }
}

/* bit k of r<ra> into the flag: lt when clear, ge when set (r2, r3 scratch) */
static void bit_test(int ra, int k)
{
    normmod(2, ra, pow2(k + 1), 3);
    cmpc(2, pow2(k), 3);
}

/* r1 = r<ra> op m for a constant m; 0 when there is no short form */
static int bit_const(int op, int ra, long m, long um)
{
    long lim = pow2(40);
    int k, l1, l2;
    if (m >= lim || m <= -lim) return 0;
    if (op == OP_AND) {
        if (m == 0) { emit("MOVI r1, 0"); return 1; }
        if (m == -1) { if (ra != 1) emit("MOV r1, r%d", ra); return 1; }
        if ((k = log2_exact(m + 1)) >= 1) { normmod(1, ra, pow2(k), 2); return 1; }   /* low bits */
        if ((k = log2_exact(m)) >= 0 && k <= 39) {                                   /* one bit */
            l1 = new_label();
            bit_test(ra, k);
            emit("MOVI r1, 0");                  /* MOVI leaves the flag alone */
            emit("B lt, .L%d", l1);
            tv_li(1, m);
            label(l1);
            return 1;
        }
        if ((k = log2_exact(-m - 1)) >= 0 && k <= 39) {                              /* & ~bit */
            l1 = new_label();
            if (ra != 1) emit("MOV r1, r%d", ra);
            bit_test(1, k);
            emit("B lt, .L%d", l1);
            addc(1, -pow2(k), 3);
            label(l1);
            return 1;
        }
        return 0;
    }
    if (op == OP_OR || op == OP_XOR) {
        if (m == 0) { if (ra != 1) emit("MOV r1, r%d", ra); return 1; }
        if (op == OP_XOR && m == -1) {                                               /* ~x */
            emit("SUB r1, r0, r%d", ra);
            emit("ADDI r1, r1, -1");
            return 1;
        }
        if ((k = log2_exact(m)) < 0 || k > 39) return 0;
        l1 = new_label();
        if (ra != 1) emit("MOV r1, r%d", ra);
        bit_test(1, k);
        emit("B ge, .L%d", l1);                  /* clear: add the bit */
        addc(1, m, 3);
        if (op == OP_XOR) {                      /* set: take it away */
            l2 = new_label();
            emit_jump(l2);
            label(l1);
            addc(1, -m, 3);
            label(l2);
        } else label(l1);
        return 1;
    }
    if (op == OP_SHR) {                          /* floor division by 2^m */
        if (m == 0) { if (ra != 1) emit("MOV r1, r%d", ra); return 1; }
        if (m < 0 || m > 40) return 0;
        long d = pow2(m);
        if (um) {                                /* unsigned: never negative */
            if (fits12(d)) emit("DIVI r1, r%d, %ld", ra, d);
            else { tv_li(2, d); emit("DIV r1, r%d, r2", ra); }
            return 1;
        }
        l1 = new_label();
        if (fits12(d)) {
            emit("MODI r2, r%d, %ld", ra, d);
            emit("DIVI r1, r%d, %ld", ra, d);
        } else {
            tv_li(3, d);
            emit("MOD r2, r%d, r3", ra);
            emit("DIV r1, r%d, r3", ra);
        }
        emit("CMPI r2, 0");
        emit("B ge, .L%d", l1);
        emit("ADDI r1, r1, -1");
        label(l1);
        return 1;
    }
    if (op == OP_SHL && m >= 0 && m <= 40) {
        if (m <= 17) emit("MULI r1, r%d, %ld", ra, pow2(m));
        else { tv_li(2, pow2(m)); emit("MUL r1, r%d, r2", ra); }
        return 1;
    }
    return 0;
}

/* r1 = r<ra> op b, where ra is 1 (the left operand was computed into
 * r1) or the register home of the left operand */
void binop(int op, int ra, struct node *b)
{
    long um = umod_ctx;
    umod_ctx = 0;                     /* nested expressions set their own */
    char *h = 0;
    if (um == UMOD32 && op == OP_MUL && !(b->kind == N_NUM && b->val >= 0 && b->val <= 511))
        h = "__umul32";                /* x * c < 2^41 fits: MULI, then the usual wrap */
    else if (um == UMOD32 && op == OP_SHL) h = "__ushl32";
    else if (op == OP_AND) h = "__and";
    else if (op == OP_OR) h = "__or";
    else if (op == OP_XOR) h = "__xor";
    else if (op == OP_SHR) h = "__shr";
    else if (op == OP_SHL) h = "__shl";
    if (um == UMOD32 && op == OP_SHL && b->kind == N_NUM && b->val >= 0 && b->val < 32) {
        /* (x mod 2^(32-k)) * 2^k: no product above 2^32, then the usual wrap */
        normmod(1, ra, pow2(32 - b->val), 2);
        if (b->val <= 17) emit("MULI r1, r1, %ld", pow2(b->val));
        else { tv_li(2, pow2(b->val)); emit("MUL r1, r1, r2"); }
        return;
    }
    if (h && !(um == UMOD32 && (op == OP_MUL || op == OP_SHL)) && b->kind == N_NUM &&
        bit_const(op, ra, b->val, um)) return;
    if (h) {
        note_helper(h);
        if (ra != 1) emit("MOV r1, r%d", ra);
        emit("PUSH r1");
        gen_expr(b);
        emit("POP r2");
        emit("PUSH r1");
        emit("PUSH r2");
        emit("CALL %s", h);
        emit("ADDI sp, sp, 6");
        return;
    }
    static char *rname[] = {0, "ADD", "SUB", "MUL", "DIV", "MOD"};
    static char *iname[] = {0, "ADDI", 0, "MULI", "DIVI", "MODI"};
    if (op == 103 && b->kind == N_NUM && fits12(b->val)) {      /* __tshl by a constant */
        emit("SHLI r1, r%d, %ld", ra, b->val);
        return;
    }
    if (op < 100 && b->kind == N_NUM && fits12(b->val)) {
        if (is_cmp(op)) { emit("CMPI r%d, %ld", ra, b->val); return; }
        if (op == OP_SUB) { emit("ADDI r1, r%d, %ld", ra, -b->val); return; }
        if ((op == OP_DIV || op == OP_MOD) && b->val == 0) error("division by zero", 0);
        emit("%s r1, r%d, %ld", iname[op], ra, b->val);
        return;
    }
    int rb = regof(b);
    if (!rb && tv_simple(b)) { gen_simple(b, 2); rb = 2; }
    else if (!rb && ra != 1) { gen_expr(b); rb = 1; }      /* ra survives b */
    else if (!rb) {
        emit("PUSH r1");
        gen_expr(b);
        emit("MOV r2, r1");
        emit("POP r1");
        rb = 2;
    }
    if (is_cmp(op)) emit("CMP r%d, r%d", ra, rb);
    else if (op >= 100) emit("%s r1, r%d, r%d", tname(op), ra, rb);
    else emit("%s r1, r%d, r%d", rname[op], ra, rb);
}

void binop_r1(int op, struct node *b) { binop(op, 1, b); }

void wrap_r1(long m)
{
    int l = new_label();
    if (m <= LIM12) {
        emit("MODI r1, r1, %ld", m);
        emit("B ge, .L%d", l);
        emit("ADDI r1, r1, %ld", m);
    } else {
        tv_li(2, m);
        emit("MOD r1, r1, r2");
        emit("B ge, .L%d", l);
        emit("ADD r1, r1, r2");
    }
    label(l);
}

/* convert the value in r1 from type src to type dst */
static void fp_helper(char *h, int nargs)
{
    note_helper(h);
    emit("CALL %s", h);
    emit("ADDI sp, sp, %d", nargs * 3);
}

/* conversions that involve a floating type; r1 holds the value (word
 * types, float bits) or its address (two-word types). Returns 1 when
 * done, 0 when an integer value is left in r1 for the integer rules. */
static int fp_convert(struct type *dst, struct type *src)
{
    long t;
    if (is_dbl(src)) {
        if (is_dbl(dst)) return 1;
        if (dst->wide) {                         /* double -> int64 */
            t = new_temp(6);
            emit("PUSH r1");
            emit("ADDI r1, fp, %ld", t);
            emit("PUSH r1");
            fp_helper(dst->wide == 2 ? "__d_to_u64" : "__d_to_i64", 2);
            emit("ADDI r1, fp, %ld", t);
            return 1;
        }
        emit("LDW r2, 0(r1)");
        emit("LDW r3, 3(r1)");
        if (is_flt(dst)) { emit("DCVTDF r1, r2"); return 1; }
        emit("DCVTDI r1, r2");
        return 0;
    }
    if (is_flt(src)) {                           /* float bits in r1 */
        if (is_flt(dst) && !is_dbl(dst)) return 1;
        if (is_dbl(dst) || dst->wide) {
            emit("DCVTFD r2, r1");
            t = new_temp(6);
            emit("STW r2, %ld(fp)", t);
            emit("STW r3, %ld(fp)", t + 3);
            emit("ADDI r1, fp, %ld", t);
            if (dst->wide) return fp_convert(dst, ty_double);
            return 1;
        }
        emit("FCVTFI r1, r1");
        return 0;
    }
    /* integer (or pointer) -> floating */
    if (src->wide) {                             /* int64 at r1 -> double */
        t = new_temp(6);
        emit("PUSH r1");
        emit("ADDI r1, fp, %ld", t);
        emit("PUSH r1");
        fp_helper(src->wide == 2 ? "__u64_to_d" : "__i64_to_d", 2);
        emit("ADDI r1, fp, %ld", t);
        if (!is_dbl(dst)) {
            emit("LDW r2, 0(r1)");
            emit("LDW r3, 3(r1)");
            emit("DCVTDF r1, r2");
        }
        return 1;
    }
    if (is_dbl(dst)) {
        emit("DCVTID r2, r1");
        t = new_temp(6);
        emit("STW r2, %ld(fp)", t);
        emit("STW r3, %ld(fp)", t + 3);
        emit("ADDI r1, fp, %ld", t);
        return 1;
    }
    emit("FCVTIF r1, r1");
    return 1;
}

void gen_convert(struct type *dst, struct type *src)
{
    if (!dst || !src) return;
    if (is_flt(dst) || is_flt(src)) {
        if (dst->kind == TY_VOID) return;
        if (fp_convert(dst, src)) return;
        src = ty_int;
    }
    if (is_wide(src) && !is_wide(dst) && dst->umod && dst->umod <= UMOD32 &&
        (dst->kind == TY_INT || dst->kind == TY_CHAR)) {
        /* to a type that wraps: modulo its range, as C says, also for
         * values beyond a word */
        note_helper("__to_umod64");
        emit("MOV r2, r1");
        tv_li(1, dst->umod);
        emit("PUSH r1");
        emit("PUSH r2");
        emit("CALL __to_umod64");
        emit("ADDI sp, sp, 6");
        return;
    }
    if (is_wide(src) && !is_wide(dst)) {          /* r1 = address of a 64-bit value */
        note_helper(tv_unsigned(dst) ? "__to_ulong64" : "__to_long64");
        emit("PUSH r1");
        emit("CALL %s", tv_unsigned(dst) ? "__to_ulong64" : "__to_long64");
        emit("ADDI sp, sp, 3");
        src = ty_int;
    }
    if (dst->kind != TY_INT && dst->kind != TY_CHAR) return;
    if (int32_conv && dst->kind == TY_INT && !dst->umod && !is_wide(dst) && src->umod == UMOD32) {
        /* not to a 64-bit type: u32 -> u64 keeps the value */
        int l = new_label();                  /* 2^31.. -> negative, as in 32 bits */
        tv_li(2, 2147483648L);
        emit("CMP r1, r2");
        emit("B lt, .L%d", l);
        tv_li(2, UMOD32);
        emit("SUB r1, r1, r2");
        label(l);
        return;
    }
    if (dst->umod) {
        if (src->umod && src->umod <= dst->umod && (src->kind == TY_INT || src->kind == TY_CHAR)) return;
        wrap_r1(dst->umod);
        return;
    }
    if (is_char(dst) && !is_char(src)) emit("TEXT r1, r1, 243");
}

