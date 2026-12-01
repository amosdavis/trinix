# trap.s - exceptions in M mode: cause, tval and epc for an illegal
# instruction, EBREAK, a misaligned jump, access faults and a
# misaligned AMO; misaligned loads and stores to RAM work.
#include "util.h"
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, handler
        csrw mtvec, t0

        la s2, 1f                       # s2: the instruction, s7: the tval
        li s7, 0xffffffff
1:      .word 0xffffffff                # illegal
        call report
        la s2, 1f
        mv s7, s2
1:      ebreak
        call report
        la s2, 1f
        la t0, 2f
        addi t0, t0, 2
        mv s7, t0
1:      jr t0                           # target not 4-aligned
2:      call report
        la s2, 1f
        li s7, 0
1:      ld t0, 0(zero)                  # nothing at 0
        call report
        la s2, 1f
        li t1, 0x10000001
        mv s7, t1
1:      sd t0, 0(t1)                    # device window, misaligned
        call report
        la s2, 1f
        la t1, word
        addi t1, t1, 4
        mv s7, t1
1:      amoadd.d t0, t0, (t1)           # misaligned AMO
        call report
        la s2, 1f
        li s7, 0
1:      lr.w t0, (zero)                 # LR outside RAM
        call report

        la s8, word                     # misaligned data works
        li t0, 0x0102030405060708
        sd t0, 3(s8)
        ld t2, 3(s8)
        SAY("misaligned ld ", t2)
        lw t2, 5(s8)
        SAY("misaligned lw ", t2)
        EXIT(0)

# print mcause, and whether mtval and mepc are as expected
report:
        mv s3, ra
        SAY("cause ", s4)
        sub t0, s5, s7
        seqz t0, t0
        SAY("  tval ok ", t0)
        sub t0, s6, s2
        seqz t0, t0
        SAY("  epc ok ", t0)
        mv ra, s3
        ret

        .align 2
handler:
        csrr s4, mcause
        csrr s5, mtval
        csrr s6, mepc
        addi t0, s6, 4
        csrw mepc, t0
        mret

UTIL_ROUTINES

        .data
        .align 4
word:   .dword 0, 0, 0
stack:  .zero 256
stack_top:
