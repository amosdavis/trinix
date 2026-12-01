/* tas_rv64.c - tas's riscv64 target: RV64IMA, Zicsr, Zifencei and the
 * privileged instructions trinix needs (ECALL, EBREAK, MRET, SRET, WFI,
 * SFENCE.VMA), in tas's own syntax (docs/TOOLCHAIN-RV64.md §3.6); F and
 * D are in tas/rv64f.c. The names are the ISA manual's, in any case;
 * operands as the manual writes them: registers by ABI name (or
 * x0..x31), memory as imm(reg),
 * AMOs as rd, rs2, (rs1), CSRs by number or name.
 *
 * Pseudo-instructions: NOP LI LA MV NOT NEG NEGW SEXT.W SEQZ SNEZ SLTZ
 * SGTZ, BEQZ BNEZ BLEZ BGEZ BLTZ BGTZ BGT BLE BGTU BLEU, J JR RET CALL
 * TAIL, FENCE without operands, CSRR CSRW CSRS CSRC CSRWI, and loads
 * and stores of a symbol (LD rd, sym; SD rs, sym, rt: an AUIPC pair).
 *
 * Branch relaxation: a conditional branch to a label of the same
 * section that is out of reach (+-4 KiB) becomes the inverted branch
 * over a JAL, 8 bytes. Pass 1 decides it, statement by statement, and
 * runs again (tas.c) until no statement grows. Data directives, LI and
 * the TOB8 object's numbers are in tas_rv64d.c.
 */
#include "tas.h"
#include "rv64enc.h"

/* instruction formats; P_* are pseudo-instructions */
enum { K_R, K_I, K_SH, K_SHW, K_LD, K_ST, K_BR, K_U, K_JAL, K_JALR, K_SYS, K_SFENCE, K_FENCE,
       K_FENCEI, K_CSR, K_CSRI, K_LR, K_SC, K_AMO,
       P_NOP, P_LI, P_LA, P_MV, P_NOT, P_NEG, P_NEGW, P_SEXTW, P_SEQZ, P_SNEZ, P_SLTZ, P_SGTZ,
       P_BZ, P_BSWAP, P_J, P_JR, P_RET, P_CALL, P_TAIL, P_CSRR, P_CSRW, P_CSRWI };

/* f3 and f7 as the manual's tables give them; for K_SYS f7 is the
 * 12-bit immediate; for P_BZ: which side is zero (1 rs2, 2 rs1) */
struct op { char *name; int kind; int opc, f3, f7; };

static struct op ops[] = {
    {"LUI", K_U, 55, 0, 0}, {"AUIPC", K_U, 23, 0, 0}, {"JAL", K_JAL, 111, 0, 0},
    {"JALR", K_JALR, 103, 0, 0},
    {"BEQ", K_BR, 99, 0, 0}, {"BNE", K_BR, 99, 1, 0}, {"BLT", K_BR, 99, 4, 0},
    {"BGE", K_BR, 99, 5, 0}, {"BLTU", K_BR, 99, 6, 0}, {"BGEU", K_BR, 99, 7, 0},
    {"LB", K_LD, 3, 0, 0}, {"LH", K_LD, 3, 1, 0}, {"LW", K_LD, 3, 2, 0}, {"LD", K_LD, 3, 3, 0},
    {"LBU", K_LD, 3, 4, 0}, {"LHU", K_LD, 3, 5, 0}, {"LWU", K_LD, 3, 6, 0},
    {"SB", K_ST, 35, 0, 0}, {"SH", K_ST, 35, 1, 0}, {"SW", K_ST, 35, 2, 0}, {"SD", K_ST, 35, 3, 0},
    {"ADDI", K_I, 19, 0, 0}, {"SLTI", K_I, 19, 2, 0}, {"SLTIU", K_I, 19, 3, 0},
    {"XORI", K_I, 19, 4, 0}, {"ORI", K_I, 19, 6, 0}, {"ANDI", K_I, 19, 7, 0},
    {"SLLI", K_SH, 19, 1, 0}, {"SRLI", K_SH, 19, 5, 0}, {"SRAI", K_SH, 19, 5, 32},
    {"ADD", K_R, 51, 0, 0}, {"SUB", K_R, 51, 0, 32}, {"SLL", K_R, 51, 1, 0},
    {"SLT", K_R, 51, 2, 0}, {"SLTU", K_R, 51, 3, 0}, {"XOR", K_R, 51, 4, 0},
    {"SRL", K_R, 51, 5, 0}, {"SRA", K_R, 51, 5, 32}, {"OR", K_R, 51, 6, 0}, {"AND", K_R, 51, 7, 0},
    {"ADDIW", K_I, 27, 0, 0}, {"SLLIW", K_SHW, 27, 1, 0}, {"SRLIW", K_SHW, 27, 5, 0},
    {"SRAIW", K_SHW, 27, 5, 32},
    {"ADDW", K_R, 59, 0, 0}, {"SUBW", K_R, 59, 0, 32}, {"SLLW", K_R, 59, 1, 0},
    {"SRLW", K_R, 59, 5, 0}, {"SRAW", K_R, 59, 5, 32},
    {"MUL", K_R, 51, 0, 1}, {"MULH", K_R, 51, 1, 1}, {"MULHSU", K_R, 51, 2, 1},
    {"MULHU", K_R, 51, 3, 1}, {"DIV", K_R, 51, 4, 1}, {"DIVU", K_R, 51, 5, 1},
    {"REM", K_R, 51, 6, 1}, {"REMU", K_R, 51, 7, 1},
    {"MULW", K_R, 59, 0, 1}, {"DIVW", K_R, 59, 4, 1}, {"DIVUW", K_R, 59, 5, 1},
    {"REMW", K_R, 59, 6, 1}, {"REMUW", K_R, 59, 7, 1},
    {"LR.W", K_LR, 47, 2, 8}, {"SC.W", K_SC, 47, 2, 12}, {"LR.D", K_LR, 47, 3, 8},
    {"SC.D", K_SC, 47, 3, 12},
    {"AMOSWAP.W", K_AMO, 47, 2, 4}, {"AMOADD.W", K_AMO, 47, 2, 0}, {"AMOXOR.W", K_AMO, 47, 2, 16},
    {"AMOAND.W", K_AMO, 47, 2, 48}, {"AMOOR.W", K_AMO, 47, 2, 32}, {"AMOMIN.W", K_AMO, 47, 2, 64},
    {"AMOMAX.W", K_AMO, 47, 2, 80}, {"AMOMINU.W", K_AMO, 47, 2, 96}, {"AMOMAXU.W", K_AMO, 47, 2, 112},
    {"AMOSWAP.D", K_AMO, 47, 3, 4}, {"AMOADD.D", K_AMO, 47, 3, 0}, {"AMOXOR.D", K_AMO, 47, 3, 16},
    {"AMOAND.D", K_AMO, 47, 3, 48}, {"AMOOR.D", K_AMO, 47, 3, 32}, {"AMOMIN.D", K_AMO, 47, 3, 64},
    {"AMOMAX.D", K_AMO, 47, 3, 80}, {"AMOMINU.D", K_AMO, 47, 3, 96}, {"AMOMAXU.D", K_AMO, 47, 3, 112},
    {"FENCE", K_FENCE, 15, 0, 0}, {"FENCE.I", K_FENCEI, 15, 1, 0},
    {"ECALL", K_SYS, 115, 0, 0}, {"EBREAK", K_SYS, 115, 0, 1}, {"SRET", K_SYS, 115, 0, 258},
    {"MRET", K_SYS, 115, 0, 770}, {"WFI", K_SYS, 115, 0, 261}, {"SFENCE.VMA", K_SFENCE, 115, 0, 9},
    {"CSRRW", K_CSR, 115, 1, 0}, {"CSRRS", K_CSR, 115, 2, 0}, {"CSRRC", K_CSR, 115, 3, 0},
    {"CSRRWI", K_CSRI, 115, 5, 0}, {"CSRRSI", K_CSRI, 115, 6, 0}, {"CSRRCI", K_CSRI, 115, 7, 0},
    {"NOP", P_NOP, 0, 0, 0}, {"LI", P_LI, 0, 0, 0}, {"LA", P_LA, 0, 0, 0}, {"MV", P_MV, 0, 0, 0},
    {"NOT", P_NOT, 0, 0, 0}, {"NEG", P_NEG, 0, 0, 0}, {"NEGW", P_NEGW, 0, 0, 0},
    {"SEXT.W", P_SEXTW, 0, 0, 0}, {"SEQZ", P_SEQZ, 0, 0, 0}, {"SNEZ", P_SNEZ, 0, 0, 0},
    {"SLTZ", P_SLTZ, 0, 0, 0}, {"SGTZ", P_SGTZ, 0, 0, 0},
    {"BEQZ", P_BZ, 99, 0, 1}, {"BNEZ", P_BZ, 99, 1, 1}, {"BLEZ", P_BZ, 99, 5, 2},
    {"BGEZ", P_BZ, 99, 5, 1}, {"BLTZ", P_BZ, 99, 4, 1}, {"BGTZ", P_BZ, 99, 4, 2},
    {"BGT", P_BSWAP, 99, 4, 0}, {"BLE", P_BSWAP, 99, 5, 0}, {"BGTU", P_BSWAP, 99, 6, 0},
    {"BLEU", P_BSWAP, 99, 7, 0},
    {"J", P_J, 0, 0, 0}, {"JR", P_JR, 0, 0, 0}, {"RET", P_RET, 0, 0, 0}, {"CALL", P_CALL, 0, 0, 0},
    {"TAIL", P_TAIL, 0, 0, 0},
    {"CSRR", P_CSRR, 115, 2, 0}, {"CSRW", P_CSRW, 115, 1, 0}, {"CSRS", P_CSRW, 115, 2, 0},
    {"CSRC", P_CSRW, 115, 3, 0}, {"CSRWI", P_CSRWI, 115, 5, 0},
    {0, 0, 0, 0, 0}
};

static char *abi[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2", "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

int rv_reg(char *s)
{
    if (!strcmp(s, "fp")) return 8;
    for (int i = 0; i < 32; i++) if (!strcmp(s, abi[i])) return i;
    if (s[0] == 'x' && isdigit(s[1]) && (!s[2] || (isdigit(s[2]) && !s[3]))) {
        int n = atoi(s + 1);
        if (n < 32) return n;
    }
    die("bad register", s);
    return 0;
}

static struct { char *name; int num; } csrs[] = {
    {"fflags", 1}, {"frm", 2}, {"fcsr", 3}, {"cycle", 3072}, {"time", 3073}, {"instret", 3074},
    {"sstatus", 256}, {"sie", 260}, {"stvec", 261}, {"scounteren", 262}, {"sscratch", 320},
    {"sepc", 321}, {"scause", 322}, {"stval", 323}, {"sip", 324}, {"satp", 384},
    {"mstatus", 768}, {"misa", 769}, {"medeleg", 770}, {"mideleg", 771}, {"mie", 772},
    {"mtvec", 773}, {"mcounteren", 774}, {"mscratch", 832}, {"mepc", 833}, {"mcause", 834},
    {"mtval", 835}, {"mip", 836}, {"mhartid", 3860}, {0, 0}
};

static long csrnum(char *s)
{
    struct sym *y;
    for (int i = 0; csrs[i].name; i++) if (!strcmp(s, csrs[i].name)) return csrs[i].num;
    long v = expr(s, &y);
    if (y || !rv_fits(v, 0, 4095)) die("bad CSR", s);
    return v;
}

/* a number (or .equ) within lo..hi */
static long imm(char *s, long lo, long hi)
{
    struct sym *y;
    long v = expr(s, &y);
    if (y) die("immediate must be a number", s);
    if (!rv_fits(v, lo, hi)) die("immediate out of range", s);
    return v;
}

void rv_put_word(long w)
{
    for (int i = 0; i < 4; i++) {
        put_unit(w % 256);
        w = w / 256;
    }
}

static long base(struct op *o) { return o->f7 * RV_P25 + o->f3 * RV_P12 + o->opc; }
static long rtype(long b, int rd, int rs1, int rs2) { return b + rs2 * RV_P20 + rs1 * 32768L + rd * RV_P7; }
static long itype(long b, int rd, int rs1, long v) { return rv_set_i(rs1 * 32768L + rd * RV_P7 + b, v); }

static void emit_r(int f7, int f3, int opc, int rd, int rs1, int rs2)
{
    rv_put_word(rtype(f7 * RV_P25 + f3 * RV_P12 + opc, rd, rs1, rs2));
}

void rv_emit_i(int f3, int opc, int rd, int rs1, long v) { rv_put_word(itype(f3 * RV_P12 + opc, rd, rs1, v)); }
void rv_emit_u(int opc, int rd, long hi20) { rv_put_word(rv_set_u(rd * RV_P7 + opc, hi20)); }

/* imm(reg), (reg) or reg alone; 0 when there is no register: a symbol */
static int memop(char *s, int *r, long *off)
{
    char *lp = strrchr(s, '(');
    if (!lp) return 0;
    char *rp = strchr(lp, ')');
    if (!rp || rp[1]) die("bad memory operand", s);
    *rp = 0;
    *r = rv_reg(skipws(lp + 1));
    *lp = 0;
    rtrim(s);
    *off = *skipws(s) ? imm(s, -2048, 2047) : 0;
    return 1;
}

/* ---- symbols: PC-relative pairs, branches, jumps ---- */

/* the symbol of a label or address operand, defined or declared */
static struct sym *target(char *s, long *add)
{
    struct sym *y;
    *add = expr(s, &y);
    if (!y) die("expected a symbol", s);
    if (pass == 2 && y->sec < 0 && !y->ext) die("undefined symbol", y->name);
    return y;
}

/* is y in this section (known to tas, no relocation)? */
static int here_sec(struct sym *y) { return y->sec == cursec; }

/* an AUIPC rd and the instruction after it (base word b2 with its rd and
 * rs1 set, immediate to come), to y+add: resolved here when y is in this
 * section, else HI20/LO12 relocations (or CALL for a jalr pair) */
static void pcpair(int rd, long b2, int stype, struct sym *y, long add, int call)
{
    long at = secsz[cursec], v = 0;
    if (pass == 2 && here_sec(y)) {
        v = y->off + add - at;
        if (!rv_fits(rv_hi20(v), -524288, 524287)) die("PC-relative reference out of range", y->name);
    } else if (call) add_rel(RV_CALL, y, add);
    else add_rel(RV_HI20, y, add);
    rv_emit_u(23, rd, rv_hi20(v));
    if (!call && !(pass == 2 && here_sec(y))) {
        int k = add_rel(stype ? RV_LO12_S : RV_LO12_I, y, add);
        if (k >= 0) rels[k].anchor = at;
    }
    rv_put_word(stype ? rv_set_s(b2, rv_lo12(v)) : rv_set_i(b2, rv_lo12(v)));
}

/* relaxation: the statements whose branch takes the long form */
static char *longf;
static long nlongf;
static int changed, unknown;

static int is_long(void)
{
    if (stmtno >= nlongf) {
        long n = nlongf ? nlongf * 2 : 1024;
        while (n <= stmtno) n *= 2;
        char *f = malloc(n);
        memset(f, 0, n);
        if (longf) { memcpy(f, longf, nlongf); free(longf); }
        longf = f;
        nlongf = n;
    }
    return longf[stmtno];
}

int rv_relax_again(void)
{
    int again = changed || (iter == 0 && unknown);
    changed = 0;
    unknown = 0;
    return again;
}

/* JAL rd to a label: J-type, +-1 MiB */
static void jal(int rd, struct sym *y, long add)
{
    long v = 0;
    if (pass == 2 && here_sec(y)) {
        v = y->off + add - secsz[cursec];
        if (!rv_fits(v, -1048576, 1048574)) die("jump out of range", y->name);
    } else add_rel(RV_JAL, y, add);
    rv_put_word(rv_set_j(rd * RV_P7 + 111, v));
}

/* a conditional branch: B-type, +-4 KiB, or the long form */
static void branch(int f3, int rs1, int rs2, char *label)
{
    long add, here = secsz[cursec];
    struct sym *y = target(label, &add);
    int lng = is_long();
    if (pass == 1 && !lng) {
        if (y->sec < 0 && !y->ext) unknown = 1;                     /* forward: look again */
        else if (here_sec(y) && !rv_fits(y->off + add - here, -4096, 4094)) {
            longf[stmtno] = 1;
            changed = 1;
            lng = 1;
        }
    }
    if (lng) {                          /* the inverted branch over a jump */
        rv_put_word(rv_set_b(rtype((f3 % 2 ? f3 - 1 : f3 + 1) * RV_P12 + 99, 0, rs1, rs2), 8));
        jal(0, y, add);
        return;
    }
    long v = 0;
    if (pass == 2 && here_sec(y)) {
        v = y->off + add - here;
        if (!rv_fits(v, -4096, 4094)) die("internal: branch out of range after relaxation", y->name);
    } else add_rel(RV_BRANCH, y, add);
    rv_put_word(rv_set_b(rtype(f3 * RV_P12 + 99, 0, rs1, rs2), v));
}

/* ---- the mnemonics ---- */

#define OPHASH 127
static int ophash[OPHASH], opnext[256];

static int ophashv(char *s)
{
    long h = 0;
    while (*s) h = (h * 31 + *s++) % OPHASH;
    return (int)h;
}

static struct op *find_op(char *name)
{
    static int built;
    int i;
    if (!built) {
        for (i = 0; i < OPHASH; i++) ophash[i] = -1;
        for (i = 0; ops[i].name; i++) {
            int h = ophashv(ops[i].name);
            opnext[i] = ophash[h];
            ophash[h] = i;
        }
        built = 1;
    }
    for (i = ophash[ophashv(name)]; i >= 0; i = opnext[i])
        if (!strcmp(ops[i].name, name)) return &ops[i];
    return 0;
}

/* FENCE's sets: letters of "iorw" */
static long fenceset(char *s)
{
    long v = 0;
    for (; *s; s++) {
        if (*s == 'i') v += 8; else if (*s == 'o') v += 4;
        else if (*s == 'r') v += 2; else if (*s == 'w') v += 1;
        else die("bad fence set", s);
    }
    return v;
}

/* (rs1) of an AMO; 0(rs1) is accepted too */
static int amoaddr(char *s)
{
    int r;
    long off;
    if (!memop(s, &r, &off) || off) die("expected (register)", s);
    return r;
}

void rv_li(int rd, char *s);            /* tas_rv64d.c */
int rv_fp_instr(char *mn, char **a, int n);

void rv_instr(char *mn, char *rest)
{
    char *a[8], up[24];
    int n = split(rest, a, 8), i, aq = 0, r;
    long off, add;
    struct sym *y;
    for (i = 0; mn[i] && i < 23; i++) up[i] = (char)toupper(mn[i]);
    up[i] = 0;
    if (rv_fp_instr(up, a, n)) return;  /* F and D: tas/rv64f.c */
    struct op *o = find_op(up);
    if (!o) {                           /* AMO, LR and SC with .AQ, .RL, .AQRL */
        int k = (int)strlen(up);
        if (k > 5 && !strcmp(up + k - 5, ".AQRL")) { aq = 3; up[k - 5] = 0; }
        else if (k > 3 && !strcmp(up + k - 3, ".AQ")) { aq = 2; up[k - 3] = 0; }
        else if (k > 3 && !strcmp(up + k - 3, ".RL")) { aq = 1; up[k - 3] = 0; }
        o = find_op(up);
        if (!o || o->kind < K_LR || o->kind > K_AMO) die("unknown instruction", mn);
    }
    if (cursec != 0) die("instruction outside .text", mn);
    rv_align();
    long b = base(o);
    switch (o->kind) {
    case K_R: need(n, 3, mn); rv_put_word(rtype(b, rv_reg(a[0]), rv_reg(a[1]), rv_reg(a[2]))); break;
    case K_I: need(n, 3, mn); rv_put_word(itype(b, rv_reg(a[0]), rv_reg(a[1]), imm(a[2], -2048, 2047))); break;
    case K_SH: case K_SHW:
        need(n, 3, mn);
        rv_put_word(rtype(b, rv_reg(a[0]), rv_reg(a[1]), 0) + imm(a[2], 0, o->kind == K_SH ? 63 : 31) * RV_P20);
        break;
    case K_LD:
        need(n, 2, mn);
        if (memop(a[1], &r, &off)) { rv_put_word(itype(b, rv_reg(a[0]), r, off)); break; }
        y = target(a[1], &add);             /* LD rd, sym */
        pcpair(rv_reg(a[0]), b + rv_reg(a[0]) * 32768L + rv_reg(a[0]) * RV_P7, 0, y, add, 0);
        break;
    case K_ST:
        if (n == 3) {                       /* SD rs, sym, rt */
            int rt = rv_reg(a[2]);
            y = target(a[1], &add);
            pcpair(rt, b + rv_reg(a[0]) * RV_P20 + rt * 32768L, 1, y, add, 0);
            break;
        }
        need(n, 2, mn);
        if (!memop(a[1], &r, &off)) die("store to a symbol needs a scratch register", a[1]);
        rv_put_word(rv_set_s(b + rv_reg(a[0]) * RV_P20 + r * 32768L, off));
        break;
    case K_BR: need(n, 3, mn); branch(o->f3, rv_reg(a[0]), rv_reg(a[1]), a[2]); break;
    case P_BZ:
        need(n, 2, mn);
        if (o->f7 == 1) branch(o->f3, rv_reg(a[0]), 0, a[1]);
        else branch(o->f3, 0, rv_reg(a[0]), a[1]);
        break;
    case P_BSWAP: need(n, 3, mn); branch(o->f3, rv_reg(a[1]), rv_reg(a[0]), a[2]); break;
    case K_U: need(n, 2, mn); rv_emit_u(o->opc, rv_reg(a[0]), imm(a[1], -524288, 1048575)); break;
    case K_JAL:
        if (n == 1) { y = target(a[0], &add); jal(1, y, add); break; }
        need(n, 2, mn);
        y = target(a[1], &add);
        jal(rv_reg(a[0]), y, add);
        break;
    case K_JALR:
        if (n == 1) { rv_put_word(itype(b, 1, rv_reg(a[0]), 0)); break; }
        need(n, 2, mn);
        if (!memop(a[1], &r, &off)) die("expected imm(register)", a[1]);
        rv_put_word(itype(b, rv_reg(a[0]), r, off));
        break;
    case K_SYS: need(n, 0, mn); rv_put_word(o->f7 * RV_P20 + o->f3 * RV_P12 + o->opc); break;
    case K_SFENCE: need(n, 2, mn); rv_put_word(rtype(b, 0, rv_reg(a[0]), rv_reg(a[1]))); break;
    case K_FENCE:
        if (n == 0) { rv_put_word(255 * RV_P20 + 15); break; }     /* iorw, iorw */
        need(n, 2, mn);
        rv_put_word(fenceset(a[0]) * 16777216L + fenceset(a[1]) * RV_P20 + 15);
        break;
    case K_FENCEI: need(n, 0, mn); rv_put_word(b); break;
    case K_CSR: need(n, 3, mn); rv_put_word(itype(b, rv_reg(a[0]), rv_reg(a[2]), 0) + csrnum(a[1]) * RV_P20); break;
    case K_CSRI: need(n, 3, mn); rv_put_word(itype(b, rv_reg(a[0]), (int)imm(a[2], 0, 31), 0) + csrnum(a[1]) * RV_P20); break;
    case K_LR: need(n, 2, mn); rv_put_word(rtype(b + aq * RV_P25, rv_reg(a[0]), amoaddr(a[1]), 0)); break;
    case K_SC: case K_AMO:
        need(n, 3, mn);
        rv_put_word(rtype(b + aq * RV_P25, rv_reg(a[0]), amoaddr(a[2]), rv_reg(a[1])));
        break;
    case P_NOP: need(n, 0, mn); rv_emit_i(0, 19, 0, 0, 0); break;
    case P_LI: need(n, 2, mn); rv_li(rv_reg(a[0]), a[1]); break;
    case P_LA:
        need(n, 2, mn);
        y = target(a[1], &add);
        pcpair(rv_reg(a[0]), 19 + rv_reg(a[0]) * 32768L + rv_reg(a[0]) * RV_P7, 0, y, add, 0);
        break;
    case P_MV: need(n, 2, mn); rv_emit_i(0, 19, rv_reg(a[0]), rv_reg(a[1]), 0); break;
    case P_NOT: need(n, 2, mn); rv_emit_i(4, 19, rv_reg(a[0]), rv_reg(a[1]), -1); break;
    case P_NEG: need(n, 2, mn); emit_r(32, 0, 51, rv_reg(a[0]), 0, rv_reg(a[1])); break;
    case P_NEGW: need(n, 2, mn); emit_r(32, 0, 59, rv_reg(a[0]), 0, rv_reg(a[1])); break;
    case P_SEXTW: need(n, 2, mn); rv_emit_i(0, 27, rv_reg(a[0]), rv_reg(a[1]), 0); break;
    case P_SEQZ: need(n, 2, mn); rv_emit_i(3, 19, rv_reg(a[0]), rv_reg(a[1]), 1); break;
    case P_SNEZ: need(n, 2, mn); emit_r(0, 3, 51, rv_reg(a[0]), 0, rv_reg(a[1])); break;
    case P_SLTZ: need(n, 2, mn); emit_r(0, 2, 51, rv_reg(a[0]), rv_reg(a[1]), 0); break;
    case P_SGTZ: need(n, 2, mn); emit_r(0, 2, 51, rv_reg(a[0]), 0, rv_reg(a[1])); break;
    case P_J: need(n, 1, mn); y = target(a[0], &add); jal(0, y, add); break;
    case P_JR: need(n, 1, mn); rv_emit_i(0, 103, 0, rv_reg(a[0]), 0); break;
    case P_RET: need(n, 0, mn); rv_emit_i(0, 103, 0, 1, 0); break;
    case P_CALL: case P_TAIL: {         /* AUIPC ra (t1) + JALR ra (zero), lo(ra (t1)) */
        int t = o->kind == P_CALL ? 1 : 6;
        need(n, 1, mn);
        y = target(a[0], &add);
        pcpair(t, 103 + t * 32768L + (o->kind == P_CALL ? RV_P7 : 0), 0, y, add, 1);
        break;
    }
    case P_CSRR: need(n, 2, mn); rv_put_word(itype(b, rv_reg(a[0]), 0, 0) + csrnum(a[1]) * RV_P20); break;
    case P_CSRW: need(n, 2, mn); rv_put_word(itype(b, 0, rv_reg(a[1]), 0) + csrnum(a[0]) * RV_P20); break;
    case P_CSRWI: need(n, 2, mn); rv_put_word(itype(b, 0, (int)imm(a[1], 0, 31), 0) + csrnum(a[0]) * RV_P20); break;
    default: die("unknown instruction", mn);
    }
}
