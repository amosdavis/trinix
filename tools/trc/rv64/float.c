/* rv64_float.c - the riscv64 back end: float and double.
 *
 * Under the lp64 ABI (docs/TOOLCHAIN-RV64.md §3.2) a float or double
 * value is its bit pattern in an integer register, like any other
 * scalar: a double all 64 bits, a float its 32 bits sign-extended (as
 * LW and FMV.X.W leave them). Only the arithmetic goes through the f
 * registers: the operands' bits into ft0 and ft1 (FMV.D.X, FMV.W.X),
 * the F or D instruction, the result back (FMV.X.D, FMV.X.W). ft0 and
 * ft1 are never live across anything else. Comparisons are FEQ, FLT and
 * FLE, false on NaN; a value's truth is "not FEQ with zero", so -0.0
 * is false and NaN true. Conversions to an integer round toward zero
 * (rtz); everything else rounds by frm (dyn), round to nearest unless
 * a program changes it.
 */
#include "../trc.h"
#include "rv64.h"

static char *sfx(struct type *t) { return is_dbl(t) ? "D" : "S"; }
static char *xfx(struct type *t) { return is_dbl(t) ? "D" : "W"; }

/* f register f = the value of type t in integer register r, and back */
static void tof(int f, int r, struct type *t) { emit("FMV.%s.X ft%d, %s", xfx(t), f, rn(r)); }
static void fromf(int r, int f, struct type *t) { emit("FMV.X.%s %s, ft%d", xfx(t), rn(r), f); }

/* register r = a floating constant's bits */
void rv_fconst(struct node *n, int r)
{
    struct cval c;
    if (is_dbl(n->ty)) { c.lo = n->w_lo; c.hi = n->w_hi; }
    else {
        cv_set(&c, n->w_lo);
        cv_wrap(&c, &c, 32, 0);                    /* sign-extended, as FMV.X.W leaves it */
    }
    rv_li(r, &c);
}

/* r = (r != 0.0) for a value of type t; with eq: (r == 0.0) */
void rv_ftruth(int r, struct type *t, int eq)
{
    tof(0, r, t);
    emit("FMV.%s.X ft1, zero", xfx(t));
    emit("FEQ.%s %s, ft0, ft1", sfx(t), rn(r));
    if (!eq) emit("XORI %s, %s, 1", rn(r), rn(r));
}

void rv_fneg(int r, struct type *t)
{
    tof(0, r, t);
    emit("FNEG.%s ft0, ft0", sfx(t));
    fromf(r, 0, t);
}

/* the FCVT letter of an integer type: W, WU, L or LU */
static char *ifx(struct type *t)
{
    int s = rv_size(t), u = rv_uns(t);
    if (s == 8) return u ? "LU" : "L";
    if (s == 4) return u ? "WU" : "W";
    return "L";                                     /* char, short, _Bool: already extended */
}

/* convert register r from src to dst, one of them floating */
void rv_fconv(int r, struct type *dst, struct type *src)
{
    if (dst->kind == TY_VOID) return;
    if (is_flt(dst) && is_flt(src)) {
        if (is_dbl(dst) == is_dbl(src)) return;
        tof(0, r, src);
        emit("FCVT.%s.%s ft0, ft0", sfx(dst), sfx(src));
        fromf(r, 0, dst);
        return;
    }
    if (is_flt(dst)) {                              /* from an integer */
        emit("FCVT.%s.%s ft0, %s", sfx(dst), ifx(src), rn(r));
        fromf(r, 0, dst);
        return;
    }
    if (dst->kind == TY_INT && dst->ct == CT_BOOL) { rv_ftruth(r, src, 0); return; }
    if (!is_int(dst)) { error("cannot convert a floating-point value to this type", 0); return; }
    tof(0, r, src);
    if (rv_size(dst) >= 4) {
        emit("FCVT.%s.%s %s, ft0, rtz", ifx(dst), sfx(src), rn(r));
        return;
    }
    emit("FCVT.W.%s %s, ft0, rtz", sfx(src), rn(r));   /* char, short: through int */
    rv_conv(r, dst, tgt_ctype(CT_INT));
}

/* a0 = a0 op b, both of type ot (floating); a comparison gives 0 or 1 */
void rv_fbin(int op, struct type *ot, struct node *b)
{
    if (rv_simple(b)) rv_simple_into(b, RA1);
    else {
        rv_push(RA0);
        rv_expr(b);
        emit("MV a1, a0");
        rv_pop(RA0);
    }
    rv_conv(RA1, ot, decay(b->ty));
    tof(0, RA0, ot);
    tof(1, RA1, ot);
    char *s = sfx(ot);
    switch (op) {
    case OP_ADD: emit("FADD.%s ft0, ft0, ft1", s); break;
    case OP_SUB: emit("FSUB.%s ft0, ft0, ft1", s); break;
    case OP_MUL: emit("FMUL.%s ft0, ft0, ft1", s); break;
    case OP_DIV: emit("FDIV.%s ft0, ft0, ft1", s); break;
    case OP_EQ: emit("FEQ.%s a0, ft0, ft1", s); return;
    case OP_NE: emit("FEQ.%s a0, ft0, ft1", s); emit("XORI a0, a0, 1"); return;
    case OP_LT: emit("FLT.%s a0, ft0, ft1", s); return;
    case OP_LE: emit("FLE.%s a0, ft0, ft1", s); return;
    case OP_GT: emit("FLT.%s a0, ft1, ft0", s); return;
    case OP_GE: emit("FLE.%s a0, ft1, ft0", s); return;
    default: error("invalid floating-point operator", 0); return;
    }
    fromf(RA0, 0, ot);
}

/* a0 = a0 + step (1.0 or -1.0) for ++ and -- on type t */
void rv_fstep(struct type *t, long step)
{
    tof(0, RA0, t);
    emit("ADDI t0, zero, %ld", step > 0 ? 1L : -1L);
    emit("FCVT.%s.L ft1, t0", sfx(t));
    emit("FADD.%s ft0, ft0, ft1", sfx(t));
    fromf(RA0, 0, t);
}
