# stdin: xy
# con.s - console input through the device window: the device IRQ is
# the supervisor external interrupt (SEIP), here taken in M mode; the
# handler echoes CON_IN until end of input, IACK clears the IRQ.
#include "util.h"
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, handler
        csrw mtvec, t0
        li t0, 1 << 9                   # SEIE
        csrs mie, t0
        csrsi mstatus, 8
        li s1, 0
        li s2, 0
1:      wfi
        beqz s1, 1b
        la a0, eof
        call puts
        EXIT(0)

        .align 2
handler:
        csrr s4, mcause
        li t1, IPEND
        ld s5, 0(t1)
        bnez s2, 1f
        li s2, 1
        SAY("mcause ", s4)
        SAY("IPEND ", s5)
1:      li t1, CON_STAT
        ld t0, 0(t1)
        bltz t0, 3f
        beqz t0, 2f
        li t1, CON_IN
        ld t0, 0(t1)
        li t1, CON_OUT
        sd t0, 0(t1)
        j 1b
3:      li s1, 1
2:      li t1, IACK
        li t0, 2
        sd t0, 0(t1)
        mret

UTIL_ROUTINES

        .data
eof:    .asciz "eof\n"
        .align 4
stack:  .zero 512
stack_top:
