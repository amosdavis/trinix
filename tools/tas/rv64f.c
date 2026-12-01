/* rv64f.c - tas's riscv64 F and D instructions (docs/TOOLCHAIN-RV64.md
 * §3.6), next to rv64.c's integer set. Names and operand order are the
 * ISA manual's; f registers by number (f0..f31) or ABI name (ft0..ft11,
 * fs0..fs11, fa0..fa7); integer ones as in rv64.c. An instruction that
 * rounds takes the rounding mode as an optional last operand: rne, rtz,
 * rdn, rup, rmm or dyn (the default).
 *
 * Pseudo-instructions: FMV.S FMV.D FNEG.S FNEG.D FABS.S FABS.D (sign
 * injection with both sources the same), FMV.X.S and FMV.S.X (the old
 * names of FMV.X.W and FMV.W.X), and the CSR forms FRCSR FSCSR FRFLAGS
 * FSFLAGS FRRM FSRM (FSCSR rs alone writes zero as rd).
 */
#include "tas.h"
#include "rv64enc.h"

/* operand shapes: d = f register, x = integer register */
enum { F_LD, F_ST, F_R4, F_DDD, F_DD, F_XDD, F_XD, F_DX, F_MV, F_CSRR, F_CSRW };

/* f5: bits 31..27; fmt: 26..25; f3: 14..12, or -1 for a rounding mode;
 * r2: the fixed rs2 field (24..20), or -1 when it is a register; for
 * F_LD and F_ST f3 is the width, for F_R4 f5 is the major opcode; for
 * the CSR forms f5 is the CSR's number */
struct fop { char *name; int kind, f5, fmt, f3, r2; };

static struct fop fops[] = {
    {"FLW", F_LD, 0, 0, 2, 0}, {"FLD", F_LD, 0, 0, 3, 0},
    {"FSW", F_ST, 0, 0, 2, 0}, {"FSD", F_ST, 0, 0, 3, 0},
    {"FMADD.S", F_R4, 67, 0, -1, 0}, {"FMSUB.S", F_R4, 71, 0, -1, 0},
    {"FNMSUB.S", F_R4, 75, 0, -1, 0}, {"FNMADD.S", F_R4, 79, 0, -1, 0},
    {"FMADD.D", F_R4, 67, 1, -1, 0}, {"FMSUB.D", F_R4, 71, 1, -1, 0},
    {"FNMSUB.D", F_R4, 75, 1, -1, 0}, {"FNMADD.D", F_R4, 79, 1, -1, 0},
    {"FADD.S", F_DDD, 0, 0, -1, -1}, {"FSUB.S", F_DDD, 1, 0, -1, -1},
    {"FMUL.S", F_DDD, 2, 0, -1, -1}, {"FDIV.S", F_DDD, 3, 0, -1, -1},
    {"FADD.D", F_DDD, 0, 1, -1, -1}, {"FSUB.D", F_DDD, 1, 1, -1, -1},
    {"FMUL.D", F_DDD, 2, 1, -1, -1}, {"FDIV.D", F_DDD, 3, 1, -1, -1},
    {"FSGNJ.S", F_DDD, 4, 0, 0, -1}, {"FSGNJN.S", F_DDD, 4, 0, 1, -1},
    {"FSGNJX.S", F_DDD, 4, 0, 2, -1}, {"FMIN.S", F_DDD, 5, 0, 0, -1},
    {"FMAX.S", F_DDD, 5, 0, 1, -1},
    {"FSGNJ.D", F_DDD, 4, 1, 0, -1}, {"FSGNJN.D", F_DDD, 4, 1, 1, -1},
    {"FSGNJX.D", F_DDD, 4, 1, 2, -1}, {"FMIN.D", F_DDD, 5, 1, 0, -1},
    {"FMAX.D", F_DDD, 5, 1, 1, -1},
    {"FSQRT.S", F_DD, 11, 0, -1, 0}, {"FSQRT.D", F_DD, 11, 1, -1, 0},
    {"FCVT.S.D", F_DD, 8, 0, -1, 1}, {"FCVT.D.S", F_DD, 8, 1, -1, 0},
    {"FEQ.S", F_XDD, 20, 0, 2, -1}, {"FLT.S", F_XDD, 20, 0, 1, -1}, {"FLE.S", F_XDD, 20, 0, 0, -1},
    {"FEQ.D", F_XDD, 20, 1, 2, -1}, {"FLT.D", F_XDD, 20, 1, 1, -1}, {"FLE.D", F_XDD, 20, 1, 0, -1},
    {"FCVT.W.S", F_XD, 24, 0, -1, 0}, {"FCVT.WU.S", F_XD, 24, 0, -1, 1},
    {"FCVT.L.S", F_XD, 24, 0, -1, 2}, {"FCVT.LU.S", F_XD, 24, 0, -1, 3},
    {"FCVT.W.D", F_XD, 24, 1, -1, 0}, {"FCVT.WU.D", F_XD, 24, 1, -1, 1},
    {"FCVT.L.D", F_XD, 24, 1, -1, 2}, {"FCVT.LU.D", F_XD, 24, 1, -1, 3},
    {"FMV.X.W", F_XD, 28, 0, 0, 0}, {"FMV.X.S", F_XD, 28, 0, 0, 0}, {"FMV.X.D", F_XD, 28, 1, 0, 0},
    {"FCLASS.S", F_XD, 28, 0, 1, 0}, {"FCLASS.D", F_XD, 28, 1, 1, 0},
    {"FCVT.S.W", F_DX, 26, 0, -1, 0}, {"FCVT.S.WU", F_DX, 26, 0, -1, 1},
    {"FCVT.S.L", F_DX, 26, 0, -1, 2}, {"FCVT.S.LU", F_DX, 26, 0, -1, 3},
    {"FCVT.D.W", F_DX, 26, 1, -1, 0}, {"FCVT.D.WU", F_DX, 26, 1, -1, 1},
    {"FCVT.D.L", F_DX, 26, 1, -1, 2}, {"FCVT.D.LU", F_DX, 26, 1, -1, 3},
    {"FMV.W.X", F_DX, 30, 0, 0, 0}, {"FMV.S.X", F_DX, 30, 0, 0, 0}, {"FMV.D.X", F_DX, 30, 1, 0, 0},
    {"FMV.S", F_MV, 4, 0, 0, 0}, {"FNEG.S", F_MV, 4, 0, 1, 0}, {"FABS.S", F_MV, 4, 0, 2, 0},
    {"FMV.D", F_MV, 4, 1, 0, 0}, {"FNEG.D", F_MV, 4, 1, 1, 0}, {"FABS.D", F_MV, 4, 1, 2, 0},
    {"FRCSR", F_CSRR, 3, 0, 0, 0}, {"FRFLAGS", F_CSRR, 1, 0, 0, 0}, {"FRRM", F_CSRR, 2, 0, 0, 0},
    {"FSCSR", F_CSRW, 3, 0, 0, 0}, {"FSFLAGS", F_CSRW, 1, 0, 0, 0}, {"FSRM", F_CSRW, 2, 0, 0, 0},
    {0, 0, 0, 0, 0, 0}
};

int rv_reg(char *s);

static char *fabi[32] = {
    "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "fs0", "fs1", "fa0", "fa1", "fa2", "fa3",
    "fa4", "fa5", "fa6", "fa7", "fs2", "fs3", "fs4", "fs5", "fs6", "fs7", "fs8", "fs9", "fs10",
    "fs11", "ft8", "ft9", "ft10", "ft11"
};

static int freg(char *s)
{
    for (int i = 0; i < 32; i++) if (!strcmp(s, fabi[i])) return i;
    if (s[0] == 'f' && isdigit(s[1]) && (!s[2] || (isdigit(s[2]) && !s[3]))) {
        int n = atoi(s + 1);
        if (n < 32) return n;
    }
    die("bad f register", s);
    return 0;
}

static char *rms[8] = { "rne", "rtz", "rdn", "rup", "rmm", 0, 0, "dyn" };

/* the rounding mode in operand k when there are n, else dyn */
static long rmode(char **a, int n, int k)
{
    if (n <= k) return 7;
    for (int i = 0; i < 8; i++) if (rms[i] && !strcmp(a[k], rms[i])) return i;
    die("bad rounding mode", a[k]);
    return 7;
}

/* imm(reg) of a load or store */
static void fmem(char *s, int *r, long *off)
{
    char *lp = strrchr(s, '('), *rp = 0;
    struct sym *y;
    if (!lp || !(rp = strchr(lp, ')')) || rp[1]) die("expected imm(register)", s);
    *rp = 0;
    *r = rv_reg(skipws(lp + 1));
    *lp = 0;
    rtrim(s);
    *off = 0;
    if (*skipws(s)) {
        *off = expr(s, &y);
        if (y || !rv_fits(*off, -2048, 2047)) die("bad offset", s);
    }
}

void rv_put_word(long w);

/* an R-type word: f7 = f5 and fmt */
static void rword(struct fop *o, int rd, int rs1, int rs2, long f3)
{
    rv_put_word((o->f5 * 4L + o->fmt) * RV_P25 + rs2 * RV_P20 + rs1 * 32768L + f3 * RV_P12 + rd * RV_P7 + 83);
}

/* an F or D statement: 0 when mn is none of them */
int rv_fp_instr(char *mn, char **a, int n)
{
    struct fop *o = 0;
    int r;
    long off;
    for (int i = 0; fops[i].name; i++) if (!strcmp(fops[i].name, mn)) { o = &fops[i]; break; }
    if (!o) return 0;
    if (cursec != 0) die("instruction outside .text", mn);
    rv_align();
    long f3 = o->f3;
    switch (o->kind) {
    case F_LD:
        need(n, 2, mn);
        fmem(a[1], &r, &off);
        rv_put_word(rv_set_i(r * 32768L + f3 * RV_P12 + freg(a[0]) * RV_P7 + 7, off));
        break;
    case F_ST:
        need(n, 2, mn);
        fmem(a[1], &r, &off);
        rv_put_word(rv_set_s(freg(a[0]) * RV_P20 + r * 32768L + f3 * RV_P12 + 39, off));
        break;
    case F_R4:
        if (n != 5) need(n, 4, mn);
        rv_put_word((freg(a[3]) * 4L + o->fmt) * RV_P25 + freg(a[2]) * RV_P20 + freg(a[1]) * 32768L +
                    rmode(a, n, 4) * RV_P12 + freg(a[0]) * RV_P7 + o->f5);
        break;
    case F_DDD:
        if (f3 >= 0 || n != 4) need(n, 3, mn);
        rword(o, freg(a[0]), freg(a[1]), freg(a[2]), f3 >= 0 ? f3 : rmode(a, n, 3));
        break;
    case F_DD:
        if (n != 3) need(n, 2, mn);
        rword(o, freg(a[0]), freg(a[1]), o->r2, rmode(a, n, 2));
        break;
    case F_XDD: need(n, 3, mn); rword(o, rv_reg(a[0]), freg(a[1]), freg(a[2]), f3); break;
    case F_XD:
        if (f3 >= 0 || n != 3) need(n, 2, mn);
        rword(o, rv_reg(a[0]), freg(a[1]), o->r2, f3 >= 0 ? f3 : rmode(a, n, 2));
        break;
    case F_DX:
        if (f3 >= 0 || n != 3) need(n, 2, mn);
        rword(o, freg(a[0]), rv_reg(a[1]), o->r2, f3 >= 0 ? f3 : rmode(a, n, 2));
        break;
    case F_MV:
        need(n, 2, mn);
        r = freg(a[1]);
        rword(o, freg(a[0]), r, r, f3);
        break;
    case F_CSRR: need(n, 1, mn); rv_put_word(o->f5 * RV_P20 + 2 * RV_P12 + rv_reg(a[0]) * RV_P7 + 115); break;
    case F_CSRW:
        if (n == 1) { rv_put_word(o->f5 * RV_P20 + rv_reg(a[0]) * 32768L + RV_P12 + 115); break; }
        need(n, 2, mn);
        rv_put_word(o->f5 * RV_P20 + rv_reg(a[1]) * 32768L + RV_P12 + rv_reg(a[0]) * RV_P7 + 115);
        break;
    }
    return 1;
}
