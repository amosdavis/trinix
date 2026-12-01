/* peep.h - the peephole engine (peep.c) and the table a target gives it.
 *
 * The engine knows labels, operands split at commas, jumps and
 * branches, and "the accumulator": the register every expression is
 * computed into. What each mnemonic does to the accumulator is the
 * target's table (trivm_peep.c for trivm).
 */
#ifndef PEEP_H
#define PEEP_H

struct pline {
    char *s;                    /* the line, without its newline */
    int len;
    int label;                  /* a label line ".L12:" */
    char op[12];                /* the mnemonic; "?" when not understood */
    char *arg[4];               /* operands (pointers into buf) */
    int narg;
    char buf[160];
    int target;                 /* jump/branch: index of the label line, or -1 */
    int dead;                   /* removed by the pass */
    char *repl;                 /* a rewritten line */
};

/* the target's table */
enum { PK_OTHER, PK_JUMP, PK_BRANCH };   /* PK_JUMP/PK_BRANCH: the label is the last operand */
int pk_kind(struct pline *p);
int pk_acc_use(struct pline *p);        /* 1 reads the accumulator (or not understood),
                                         * 2 writes it without reading, 0 neither */
int pk_writes_first(struct pline *p);   /* the first operand is only written */
int pk_is_move(struct pline *p);        /* a register-to-register move */
int pk_is_acc(char *a);                 /* the operand is the accumulator register */
int pk_plain_reg(char *a);              /* the operand is a register */
#endif
