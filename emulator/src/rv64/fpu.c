/* fpu.c - the F and D extensions (RV64F, RV64D): decode, the f
 * registers with NaN-boxing, loads and stores, sign injection, min and
 * max, compares, FCLASS, moves; fcsr's rounding mode and flags and
 * mstatus.FS. Arithmetic is in fphost.c, conversions in fpround.c. */
#include "rv64.h"
#include "fpu.h"

#define RD  ((insn >> 7) & 31)
#define RS1 ((insn >> 15) & 31)
#define RS2 ((insn >> 20) & 31)
#define RS3 (insn >> 27)
#define F3  ((insn >> 12) & 7)
#define BOX 0xffffffff00000000ULL

/* an operand: a single that is not NaN-boxed reads as the canonical NaN */
static uint64_t get(RV *rv, int fmt, int r)
{
    uint64_t v = rv->f[r];
    if (fmt == FMT_D) return v;
    return (v & BOX) == BOX ? (uint32_t)v : fpf[FMT_S].nan;
}

static void put(RV *rv, int fmt, int r, uint64_t v)
{
    rv->f[r] = fmt == FMT_D ? v : BOX | (uint32_t)v;
    rv->mstatus |= MS_FS;                            /* Dirty */
}

static void accrue(RV *rv, unsigned fl)
{
    if (fl) { rv->fflags |= fl; rv->mstatus |= MS_FS; }
}

static void setx(RV *rv, int r, uint64_t v) { if (r) rv->x[r] = v; }

/* the rounding mode of an instruction: rm, or frm for DYN; -1 reserved */
static int rmode(RV *rv, uint32_t insn)
{
    int rm = (int)F3;
    if (rm == 7) rm = (int)rv->frm;
    return rm <= RM_RMM ? rm : -1;
}

/* an ordered key: a < b as values iff key(a) < key(b); -0 < +0 when
 * zeros differ is set */
static int64_t key(int fmt, uint64_t v, int zeros_differ)
{
    int64_t m = (int64_t)fp_mag(fmt, v);
    if (!(v & fpf[fmt].sign)) return m;
    return zeros_differ ? -m - 1 : -m;
}

/* FMIN, FMAX: a NaN loses to a number; -0 < +0 */
static uint64_t minmax(int fmt, uint64_t a, uint64_t b, int max, unsigned *fl)
{
    int na = fp_isnan(fmt, a), nb = fp_isnan(fmt, b);
    if (fp_issnan(fmt, a) || fp_issnan(fmt, b)) *fl |= FL_NV;
    if (na && nb) return fpf[fmt].nan;
    if (na) return b;
    if (nb) return a;
    int lt = key(fmt, a, 1) < key(fmt, b, 1);
    return lt != max ? a : b;
}

/* FLE (0), FLT (1), FEQ (2) */
static uint64_t compare(int fmt, int op, uint64_t a, uint64_t b, unsigned *fl)
{
    if (fp_isnan(fmt, a) || fp_isnan(fmt, b)) {
        if (op != 2 || fp_issnan(fmt, a) || fp_issnan(fmt, b)) *fl |= FL_NV;
        return 0;
    }
    int64_t ka = key(fmt, a, 0), kb = key(fmt, b, 0);
    return op == 0 ? ka <= kb : op == 1 ? ka < kb : ka == kb;
}

static uint64_t fclass(int fmt, uint64_t v)
{
    int neg = (v & fpf[fmt].sign) != 0;
    uint64_t m = fp_mag(fmt, v), inf = fpf[fmt].inf;
    if (m > inf) return v & fpf[fmt].quiet ? 1 << 9 : 1 << 8;
    if (m == inf) return neg ? 1 << 0 : 1 << 7;
    if (m == 0) return neg ? 1 << 3 : 1 << 4;
    if (m < fpf[fmt].minnorm) return neg ? 1 << 2 : 1 << 5;
    return neg ? 1 << 1 : 1 << 6;
}

static uint64_t sgnj(int fmt, int op, uint64_t a, uint64_t b)
{
    uint64_t s = fpf[fmt].sign;
    uint64_t sb = op == 0 ? b & s : op == 1 ? ~b & s : (a ^ b) & s;
    return (a & ~s) | sb;
}

/* OP-FP (opcode 0x53); 0 ok, 1 illegal */
static int opfp(RV *rv, uint32_t insn)
{
    int fmt = (insn >> 25) & 3, f5 = (int)(insn >> 27), rm;
    unsigned fl = 0;
    uint64_t a, b, r;
    if (fmt > FMT_D) return 1;
    a = get(rv, fmt, RS1);
    b = get(rv, fmt, RS2);
    switch (f5) {
    case 0x00: case 0x01: case 0x02: case 0x03:      /* FADD, FSUB, FMUL, FDIV */
    case 0x0b:                                       /* FSQRT */
        if (f5 == 0x0b && RS2) return 1;
        if ((rm = rmode(rv, insn)) < 0) return 1;
        r = fp_arith(fmt, f5 == 0x0b ? FOP_SQRT : f5, a, b, 0, rm, &fl);
        put(rv, fmt, RD, r);
        break;
    case 0x04:                                       /* FSGNJ, FSGNJN, FSGNJX */
        if (F3 > 2) return 1;
        put(rv, fmt, RD, sgnj(fmt, (int)F3, a, b));
        break;
    case 0x05:                                       /* FMIN, FMAX */
        if (F3 > 1) return 1;
        put(rv, fmt, RD, minmax(fmt, a, b, (int)F3, &fl));
        break;
    case 0x08:                                       /* FCVT.S.D, FCVT.D.S */
        if ((int)RS2 != !fmt || (rm = rmode(rv, insn)) < 0) return 1;
        put(rv, fmt, RD, fp_convert(fmt, get(rv, !fmt, RS1), rm, &fl));
        break;
    case 0x14:                                       /* FLE, FLT, FEQ */
        if (F3 > 2) return 1;
        setx(rv, RD, compare(fmt, (int)F3, a, b, &fl));
        break;
    case 0x18:                                       /* FCVT.W/WU/L/LU.fmt */
        if (RS2 > 3 || (rm = rmode(rv, insn)) < 0) return 1;
        setx(rv, RD, fp_to_int(fmt, (int)RS2, a, rm, &fl));
        break;
    case 0x1a:                                       /* FCVT.fmt.W/WU/L/LU */
        if (RS2 > 3 || (rm = rmode(rv, insn)) < 0) return 1;
        put(rv, fmt, RD, fp_from_int(fmt, (int)RS2, rv->x[RS1], rm, &fl));
        break;
    case 0x1c:                                       /* FMV.X.W/D, FCLASS */
        if (RS2) return 1;
        if (F3 == 0) {                               /* the raw bits, boxed or not */
            uint64_t v = rv->f[RS1];
            setx(rv, RD, fmt == FMT_D ? v : (uint64_t)(int64_t)(int32_t)v);
        } else if (F3 == 1) setx(rv, RD, fclass(fmt, a));
        else return 1;
        break;
    case 0x1e:                                       /* FMV.W.X, FMV.D.X */
        if (RS2 || F3) return 1;
        put(rv, fmt, RD, rv->x[RS1]);
        break;
    default:
        return 1;
    }
    accrue(rv, fl);
    return 0;
}

/* FMADD, FMSUB, FNMSUB, FNMADD: a*b + c with the signs of the opcode */
static int fused(RV *rv, uint32_t insn)
{
    int fmt = (insn >> 25) & 3, rm, op = (insn >> 2) & 3;   /* 0 madd, 1 msub, 2 nmsub, 3 nmadd */
    unsigned fl = 0;
    if (fmt > FMT_D || (rm = rmode(rv, insn)) < 0) return 1;
    uint64_t s = fpf[fmt].sign;
    uint64_t a = get(rv, fmt, RS1), b = get(rv, fmt, RS2), c = get(rv, fmt, RS3);
    if (op >= 2) a ^= s;                             /* -(a*b) */
    if (op == 1 || op == 3) c ^= s;
    put(rv, fmt, RD, fp_arith(fmt, FOP_FMA, a, b, c, rm, &fl));
    accrue(rv, fl);
    return 0;
}

/* every F and D instruction; 0 ok, -1 trapped, 1 illegal */
int rv_fp(RV *rv, uint32_t insn)
{
    uint64_t v;
    if (!(rv->mstatus & MS_FS)) return 1;            /* FS Off */
    switch (insn & 0x7f) {
    case 0x07: {                                     /* FLW, FLD */
        int64_t imm = (int64_t)(int32_t)insn >> 20;
        if (F3 != 2 && F3 != 3) return 1;
        if (rv_load(rv, rv->x[RS1] + (uint64_t)imm, F3 == 2 ? 4 : 8, &v)) return -1;
        put(rv, F3 == 2 ? FMT_S : FMT_D, RD, v);
        return 0;
    }
    case 0x27: {                                     /* FSW, FSD: the raw bits */
        int64_t imm = ((int64_t)(int32_t)(insn & 0xfe000000) >> 20) | ((insn >> 7) & 31);
        if (F3 != 2 && F3 != 3) return 1;
        return rv_store(rv, rv->x[RS1] + (uint64_t)imm, F3 == 2 ? 4 : 8, rv->f[RS2]) ? -1 : 0;
    }
    case 0x53:
        return opfp(rv, insn);
    default:                                         /* 0x43, 0x47, 0x4b, 0x4f */
        return fused(rv, insn);
    }
}
