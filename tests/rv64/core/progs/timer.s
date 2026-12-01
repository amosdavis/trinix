# timer.s - interrupts: the CLINT's software interrupt (msip) and timer
# (mtimecmp) in M mode through a vectored mtvec, WFI, then the S-mode
# timer of Sstc (stimecmp) delegated to S.
#include "util.h"
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, vec
        ori t0, t0, 1                   # vectored
        csrw mtvec, t0
        li t0, 1 << 3                   # MSIE
        csrs mie, t0
        csrsi mstatus, 8                # MIE
        li s1, 0
        li t1, MSIP
        li t0, 1
        sw t0, 0(t1)
1:      beqz s1, 1b
        SAY("after msip, flag ", s1)

        li t1, MTIME
        ld t0, 0(t1)
        li t2, 10000                    # 1 ms
        add t0, t0, t2
        li t1, MTIMECMP
        sd t0, 0(t1)
        li t0, 1 << 7                   # MTIE
        csrs mie, t0
2:      wfi
        li t0, 2
        bne s1, t0, 2b
        SAY("after mtimer, flag ", s1)

        csrci mstatus, 8
        li t0, 1 << 63                  # menvcfg.STCE
        csrs menvcfg, t0
        csrsi mcounteren, 2             # time for S
        li t0, 1 << 5                   # STI to S, STIE
        csrs mideleg, t0
        csrs mie, t0
        la t0, s_vec
        csrw stvec, t0
        li t0, 3 << 11
        csrc mstatus, t0
        li t0, 1 << 11
        csrs mstatus, t0
        la t0, s_code
        csrw mepc, t0
        mret

s_code:
        rdtime t0
        li t2, 10000
        add t0, t0, t2
        csrw stimecmp, t0
        csrsi sstatus, 2                # SIE
3:      wfi
        li t0, 3
        bne s1, t0, 3b
        SAY("S timer, flag ", s1)
        ecall

        .align 2
s_vec:
        csrr s4, scause
        SAY("S timer interrupt, scause ", s4)
        li t0, -1
        csrw stimecmp, t0
        li s1, 3
        sret

        .align 6
vec:    j m_exc                         # 0: exceptions
        j bad
        j bad
        j m_soft                        # 3
        j bad
        j bad
        j bad
        j m_timer                       # 7
        j bad
        j bad
        j bad
        j bad

m_soft:
        li t1, MSIP
        sw zero, 0(t1)
        csrr s4, mcause
        SAY("M soft interrupt, mcause ", s4)
        li s1, 1
        mret

m_timer:
        li t1, MTIMECMP
        li t0, -1
        sd t0, 0(t1)
        csrr s4, mcause
        SAY("M timer interrupt, mcause ", s4)
        li s1, 2
        mret

m_exc:
        csrr s4, mcause
        SAY("M exception ", s4)
        li t0, 9
        bne s4, t0, bad
        EXIT(0)
bad:
        csrr s4, mcause
        SAY("unexpected ", s4)
        EXIT(1)

UTIL_ROUTINES

        .data
        .align 4
stack:  .zero 512
stack_top:
