# args: --no-host-calls
# nohost.s - without host calls ECALL from M mode traps (cause 11) as on
# hardware, even with a7 = 93; the program ends through POWER.
#include "util.h"
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, handler
        csrw mtvec, t0
        la s2, 1f
        li a7, 93
        li a0, 5
1:      ecall
        SAY("back, a0 ", a0)
        EXIT(0)

        .align 2
handler:
        csrr s4, mcause
        csrr s5, mepc
        SAY("cause ", s4)
        sub t0, s5, s2
        seqz t0, t0
        SAY("epc ok ", t0)
        addi t0, s5, 4
        csrw mepc, t0
        li a0, 6
        mret

UTIL_ROUTINES

        .data
        .align 4
stack:  .zero 256
stack_top:
