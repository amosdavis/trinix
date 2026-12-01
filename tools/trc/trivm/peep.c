/* trivm_peep.c - trivm's mnemonic table for the peephole engine (peep.c;
 * target.c's pk_* reach these).
 *
 * The accumulator is r1. CALL writes it (arguments are on the stack,
 * r1 = the result); RET reads it. Double-precision ops use register
 * pairs, so they count as reading everything.
 */
#include "../trc.h"
#include "../peep.h"

static int mnem(struct pline *p, char *m) { return !strcmp(p->op, m); }

static int is_r1(char *a)
{
    int n = (int)strlen(a);
    if (!strcmp(a, "r1")) return 1;
    return n >= 4 && !strcmp(a + n - 4, "(r1)");
}

int tv_pk_kind(struct pline *p)
{
    if (mnem(p, "J")) return PK_JUMP;
    if (mnem(p, "B")) return PK_BRANCH;
    return PK_OTHER;
}

int tv_pk_acc_use(struct pline *p)
{
    if (p->op[0] == '?' || p->op[0] == 0) return 1;
    if (mnem(p, "RET")) return 1;
    if (mnem(p, "CALL")) return 2;          /* arguments are on the stack; r1 = the result */
    if (p->op[0] == 'D' && strcmp(p->op, "DIV") && strcmp(p->op, "DIVI")) return 1;   /* pairs */
    if (mnem(p, "J") || mnem(p, "B")) return 0;
    int all_read = mnem(p, "STW") || mnem(p, "STT") || mnem(p, "STWX") || mnem(p, "STTX") ||
                   mnem(p, "CMP") || mnem(p, "CMPI") ||
                   mnem(p, "FCMP") || mnem(p, "PUSH") || mnem(p, "TINS");
    for (int k = all_read ? 0 : 1; k < p->narg; k++) if (is_r1(p->arg[k])) return 1;
    if (!all_read && p->narg > 0) {
        if (is_r1(p->arg[0])) return strcmp(p->arg[0], "r1") ? 1 : 2;
    }
    if (mnem(p, "TINS") && p->narg > 0 && !strcmp(p->arg[0], "r1")) return 1;
    return 0;
}

int tv_pk_writes_first(struct pline *p)
{
    static char *ok[] = { "ADD", "SUB", "MUL", "DIV", "MOD", "ADDI", "MULI", "DIVI", "MODI", "SHLI",
                          "SHL", "TMUL", "TMIN", "TMAX", "TDOT", "TSUM", "TEXT", "MOV", "MOVI", "LI",
                          "LDW", "LDT", "LDWX", "LDTX", "POP", "FADD", "FSUB", "FMUL", "FDIV", "FNEG", "FCVTIF",
                          "FCVTFI", 0 };
    for (int k = 0; ok[k]; k++) if (mnem(p, ok[k])) return 1;
    return 0;
}

int tv_pk_is_move(struct pline *p) { return mnem(p, "MOV"); }
int tv_pk_is_acc(char *a) { return !strcmp(a, "r1"); }

int tv_pk_plain_reg(char *a)
{
    if (a[0] != 'r' || !a[1]) return 0;
    for (char *c = a + 1; *c; c++) if (*c < '0' || *c > '9') return 0;
    return 1;
}
