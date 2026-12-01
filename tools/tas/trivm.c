/* tas_trivm.c - tas's trivm target (ISA v2, docs/ISA.md): the opcode
 * table, the R/I/U/B/X encoders, the pseudo-instructions (PUSH, POP,
 * MOV, NEG, LI, CALL, J, RET), the data directives .word .tryte .zero
 * .asciz, word alignment, the four relocation kinds, and TOB3's words.
 */
#include "tas.h"
#include "../wio.h"

/* instruction formats */
enum { K_NONE, K_R3, K_CMP, K_I, K_CMPI, K_U, K_MEM, K_B, K_JALR, K_TRAP,
       K_PUSH, K_POP, K_MOV, K_LI, K_CALL, K_J, K_RET, K_NEG, K_R2, K_IDX };

/* relocation kinds */
enum { R_I12 = 1, R_U17, R_B17, R_W27 };

struct op { char *name; int code; int kind; };

static struct op ops[] = {
    {"HALT", 1, K_NONE}, {"TRAP", 2, K_TRAP}, {"RFE", 3, K_NONE},
    {"WFI", 4, K_NONE}, {"NOP", 5, K_NONE},
    {"ADD", 10, K_R3}, {"SUB", 11, K_R3}, {"MUL", 12, K_R3}, {"DIV", 13, K_R3},
    {"MOD", 14, K_R3}, {"SHL", 15, K_R3}, {"CMP", 16, K_CMP},
    {"TMIN", 17, K_R3}, {"TMAX", 18, K_R3}, {"TMUL", 19, K_R3},
    {"TSUM", 20, K_R2}, {"TDOT", 21, K_R3},
    {"ADDI", 30, K_I}, {"MULI", 31, K_I}, {"DIVI", 32, K_I}, {"MODI", 33, K_I},
    {"SHLI", 34, K_I}, {"CMPI", 35, K_CMPI}, {"TEXT", 36, K_I}, {"TINS", 37, K_I},
    {"LUI", 40, K_U}, {"MOVI", 41, K_U},
    {"LDT", 50, K_MEM}, {"STT", 51, K_MEM}, {"LDW", 52, K_MEM}, {"STW", 53, K_MEM},
    {"CAS", 54, K_R3},
    {"LDTX", 55, K_IDX}, {"STTX", 56, K_IDX}, {"LDWX", 57, K_IDX}, {"STWX", 58, K_IDX},
    {"B", 60, K_B}, {"JALR", 61, K_JALR},
    {"FADD", 70, K_R3}, {"FSUB", 71, K_R3}, {"FMUL", 72, K_R3}, {"FDIV", 73, K_R3},
    {"FCMP", 74, K_CMP}, {"FCVTIF", 75, K_R2}, {"FCVTFI", 76, K_R2}, {"FNEG", 77, K_R2},
    {"FSQRT", 78, K_R2},
    {"DADD", 80, K_R3}, {"DSUB", 81, K_R3}, {"DMUL", 82, K_R3}, {"DDIV", 83, K_R3},
    {"DCMP", 84, K_CMP}, {"DCVTID", 85, K_R2}, {"DCVTDI", 86, K_R2}, {"DCVTFD", 87, K_R2},
    {"DCVTDF", 88, K_R2}, {"DNEG", 89, K_R2}, {"DSQRT", 90, K_R2},
    {"PUSH", 0, K_PUSH}, {"POP", 0, K_POP}, {"MOV", 0, K_MOV}, {"LI", 0, K_LI},
    {"CALL", 0, K_CALL}, {"J", 0, K_J}, {"RET", 0, K_RET}, {"NEG", 0, K_NEG},
    {0, 0, 0}
};

static long balmod(long v, long m)
{
    long h = (m - 1) / 2;
    v = v % m;
    if (v > h) v = v - m;
    if (v < -h) v = v + m;
    return v;
}

static void emit_word(long v)
{
    long t0 = balmod(v, 19683);
    long r = (v - t0) / 19683;
    long t1 = balmod(r, 19683);
    put_unit(t0);
    put_unit(t1);
    put_unit(balmod((r - t1) / 19683, 19683));
}

static void align_word(void)
{
    while (secsz[cursec] % 3) put_unit(0);
}


static int reg(char *s)
{
    if (!strcmp(s, "sp")) return 24;
    if (!strcmp(s, "fp")) return 25;
    if (!strcmp(s, "lr")) return 26;
    if (!strcmp(s, "zero")) return 0;
    if ((s[0] == 'r' || s[0] == 'R') && isdigit(s[1])) {
        int n = 0, i = 1;
        while (isdigit(s[i]) && n <= 26) n = n * 10 + s[i++] - '0';
        if (!s[i] && n <= 26) return n;           /* the whole token: r2x is no register */
    }
    die("bad register", s);
    return 0;
}


/* resolve a symbol reference for the field of the word being emitted:
 * returns the value to put in the field now and records a relocation */
static long symref(struct sym *s, long add, int kind)
{
    if (pass == 1) return 0;
    if (s->sec < 0 && !s->ext) die("undefined symbol", s->name);
    if (kind == R_B17 && s->sec == cursec) {
        long target = s->off + add;
        return (target - (secsz[cursec] + 3)) / 3;
    }
    add_rel(kind, s, add);
    if (kind == R_B17) return 0;
    return s->sec >= 0 ? s->off + add : add;
}

static void check(long v, long lim, char *what)
{
    if (v > lim || v < -lim) die("immediate out of range", what);
}

#define T22 31381059609L   /* 3^22 */
#define T17 129140163L     /* 3^17 */
#define T12 531441L        /* 3^12 */
#define T7  2187L          /* 3^7  */
#define LIM12 265720L
#define LIM17 64570081L

static void emit_r(int op, int rd, int rs1, int rs2)
{
    emit_word(op * T22 + rd * T17 + rs1 * T12 + rs2 * T7);
}

static void emit_i(int op, int rd, int rs1, long imm)
{
    check(imm, LIM12, "12-trit");
    emit_word(op * T22 + rd * T17 + rs1 * T12 + imm);
}

static void emit_u(int op, int rd, long imm)
{
    check(imm, LIM17, "17-trit");
    emit_word(op * T22 + rd * T17 + imm);
}

static long condval(char *c)
{
    /* trit0 lt, trit1 eq, trit2 gt, trit3 link */
    if (!strcmp(c, "lt")) return 1;
    if (!strcmp(c, "eq")) return 3;
    if (!strcmp(c, "gt")) return 9;
    if (!strcmp(c, "le")) return 4;
    if (!strcmp(c, "ge")) return 12;
    if (!strcmp(c, "ne")) return 10;
    if (!strcmp(c, "jmp") || !strcmp(c, "al")) return 13;
    if (!strcmp(c, "call")) return 40;
    die("bad branch condition", c);
    return 0;
}

static void emit_b(long cond, char *target)
{
    struct sym *s;
    long v = expr(target, &s);
    if (s) v = symref(s, v, R_B17);
    else die("branch target must be a label", target);
    check(v, LIM17, "branch");
    emit_word(60 * T22 + cond * T17 + v);
}

/* imm operand for I-type: number, .equ or symbol (absolute, R_I12) */
static long immop(char *s, int kind)
{
    struct sym *y;
    long v = expr(s, &y);
    if (y) v = symref(y, v, kind);
    return v;
}

static void memop(char *s, int *base, long *off)
{
    char *lp = strrchr(s, '(');
    if (!lp) { *base = 0; *off = immop(s, R_I12); return; }
    char *rp = strchr(lp, ')');
    if (!rp) die("missing )", s);
    if (*skipws(rp + 1)) die("junk after )", rp + 1);
    *rp = 0;
    *base = reg(skipws(lp + 1));
    *lp = 0;
    rtrim(s);
    *off = *skipws(s) ? immop(s, R_I12) : 0;
}

/* mnemonics by hash (a strcmp walk over the table was the hot spot) */
#define OPHASH 127
static struct op *ophash[OPHASH];
static int ophash_next[128];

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
        for (i = 0; i < OPHASH; i++) ophash[i] = 0;
        for (i = 0; ops[i].name; i++) {
            int h = ophashv(ops[i].name);
            ophash_next[i] = ophash[h] ? (int)(ophash[h] - ops) : -1;
            ophash[h] = &ops[i];
        }
        built = 1;
    }
    struct op *o = ophash[ophashv(name)];
    while (o) {
        if (!strcmp(o->name, name)) return o;
        int nx = ophash_next[o - ops];
        o = nx >= 0 ? &ops[nx] : 0;
    }
    return 0;
}

static void instr(char *mn, char *rest)
{
    char *a[8];
    if (cursec != 0) die("instruction outside .text", mn);
    int n = split(rest, a, 8);
    int i, base;
    long off, v;
    struct op *o = 0;
    char up[16];
    for (i = 0; mn[i] && i < 15; i++) up[i] = toupper(mn[i]);
    up[i] = 0;
    o = find_op(up);
    if (!o) die("unknown instruction", mn);
    align_word();
    switch (o->kind) {
    case K_NONE: need(n, 0, mn); emit_r(o->code, 0, 0, 0); break;
    case K_TRAP: need(n, 1, mn); emit_u(o->code, 0, immop(a[0], R_U17)); break;
    case K_R3: need(n, 3, mn); emit_r(o->code, reg(a[0]), reg(a[1]), reg(a[2])); break;
    case K_R2: need(n, 2, mn); emit_r(o->code, reg(a[0]), reg(a[1]), 0); break;
    case K_IDX: {                      /* LDWX rd, base, index[, disp]: base + index*3 + disp */
        long d = 0;
        struct sym *y;
        if (n != 3 && n != 4) { need(n, 3, mn); break; }
        if (n == 4) {
            d = expr(a[3], &y);
            if (y) die("indexed displacement must be a number", a[3]);
            check(d, 1093, "7-trit");
        }
        emit_word(o->code * T22 + reg(a[0]) * T17 + reg(a[1]) * T12 + reg(a[2]) * T7 + d);
        break;
    }
    case K_CMP: need(n, 2, mn); emit_r(o->code, 0, reg(a[0]), reg(a[1])); break;
    case K_I: need(n, 3, mn); emit_i(o->code, reg(a[0]), reg(a[1]), immop(a[2], R_I12)); break;
    case K_CMPI: need(n, 2, mn); emit_i(o->code, 0, reg(a[0]), immop(a[1], R_I12)); break;
    case K_U: need(n, 2, mn); emit_u(o->code, reg(a[0]), immop(a[1], R_U17)); break;
    case K_MEM:
        need(n, 2, mn);
        memop(a[1], &base, &off);
        emit_i(o->code, reg(a[0]), base, off);
        break;
    case K_B: need(n, 2, mn); emit_b(condval(a[0]), a[1]); break;
    case K_JALR:
        need(n, 3, mn);
        emit_i(o->code, reg(a[0]), reg(a[1]), immop(a[2], R_I12));
        break;
    case K_PUSH:
        need(n, 1, mn);
        emit_i(30, 24, 24, -3);
        emit_i(53, reg(a[0]), 24, 0);
        break;
    case K_POP:
        need(n, 1, mn);
        emit_i(52, reg(a[0]), 24, 0);
        emit_i(30, 24, 24, 3);
        break;
    case K_MOV: need(n, 2, mn); emit_i(30, reg(a[0]), reg(a[1]), 0); break;
    case K_NEG: need(n, 2, mn); emit_r(11, reg(a[0]), 0, reg(a[1])); break;
    case K_LI: {
        struct sym *y;
        need(n, 2, mn);
        v = expr(a[1], &y);
        if (y) { emit_u(41, reg(a[0]), symref(y, v, R_U17)); break; }
        if (v <= LIM17 && v >= -LIM17) { emit_u(41, reg(a[0]), v); break; }
        long lo = balmod(v, T12);
        emit_u(40, reg(a[0]), (v - lo) / T12);
        emit_i(30, reg(a[0]), reg(a[0]), lo);
        break;
    }
    case K_CALL: need(n, 1, mn); emit_b(40, a[0]); break;
    case K_J: need(n, 1, mn); emit_b(13, a[0]); break;
    case K_RET: need(n, 0, mn); emit_i(61, 0, 26, 0); break;
    }
}

/* size of LI in words: depends only on a numeric operand (pass 1) */


void tv_instr(char *mn, char *rest) { instr(mn, rest); }
void tv_align(void) { align_word(); }

/* the data directives; 0 for one that is not trivm's */
int tv_directive(char *d, char *rest)
{
    char *a[256];
    int n, i;
    struct sym *y;
    if (!strcmp(d, ".word")) {
        n = split(rest, a, 256);
        align_word();
        for (i = 0; i < n; i++) {
            long v = expr(a[i], &y);
            if (y) v = symref(y, v, R_W27);
            emit_word(v);
        }
        return 1;
    }
    if (!strcmp(d, ".tryte")) {
        n = split(rest, a, 256);
        for (i = 0; i < n; i++) {
            long v = expr(a[i], &y);
            if (y) die(".tryte takes numbers", a[i]);
            if (v < -9841 || v > 19682) die(".tryte out of range (-9841..19682)", a[i]);
            put_unit(balmod(v, 19683));                /* 9842..19682 as unsigned trytes */
        }
        align_word();
        return 1;
    }
    if (!strcmp(d, ".zero") || !strcmp(d, ".space")) {
        long v = expr(rest, &y);
        if (y || v < 0) die("bad size", rest);
        for (i = 0; i < v; i++) put_unit(0);
        align_word();
        return 1;
    }
    if (!strcmp(d, ".asciz")) {
        char *p = skipws(rest);
        if (*p != '"') die("expected string", rest);
        p++;
        while (*p && *p != '"') {
            long c = *p;
            if (c == '\\') {
                p++;
                c = *p == 'n' ? 10 : *p == 't' ? 9 : *p == 'r' ? 13 :
                    *p == '0' ? 0 : *p == 'e' ? 27 : *p;
                p++;
            }
#ifndef __trivm__
            else if (c < 0 || c >= 128) {
                /* host side: UTF-8 bytes -> one codepoint (char signed on
                 * macOS, unsigned on Linux/ARM); inside trinix a char is a
                 * codepoint already */
                long b = c < 0 ? c + 256 : c;
                int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1;
                c = b % (more == 3 ? 8 : more == 2 ? 16 : 32);
                p++;
                while (more > 0) {
                    long d = (unsigned char)*p;
                    if (d < 128 || d >= 0xC0) break;
                    c = c * 64 + d % 64;
                    p++;
                    more--;
                }
            }
#endif
            else p++;
            put_unit(c);
        }
        if (*p != '"') die("unterminated string", rest);
        if (*skipws(p + 1)) die("junk after the string", p + 1);
        put_unit(0);
        align_word();
        return 1;
    }
    return 0;
}

void tv_put_magic(FILE *f) { put_word(f, OBJ_MAGIC); }
void tv_put_num(FILE *f, long v) { put_word(f, v); }
void tv_put_str(FILE *f, char *s) { put_str(f, s); }
void tv_put_units(FILE *f, long *u, long n) { put_trytes(f, u, n); }
