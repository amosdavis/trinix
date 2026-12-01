# smp.s - four harts (trivm -m rv64 -c 4): every hart starts at _start
# with a0 = its hart id, as out of reset. Each adds 1 to two shared
# counters 20000 times, one with AMOADD.D and one with an LR/SC loop;
# neither may lose an addition. Then the others sleep in WFI and hart 0
# wakes each with its msip (an IPI); mhartid and NHARTS are checked.
# args: -c 4
#include "util.h"
#define N 20000
        .text
        .globl _start
_start:
        mv s0, a0                       # the hart id
        la sp, stacks
        addi t0, a0, 1
        slli t0, t0, 10                 # 1 KiB of stack each
        add sp, sp, t0
        csrr t0, mhartid
        bne t0, s0, bad
        li s1, N
        la s2, amo_count
        la s3, lrsc_count
1:      li t0, 1
        amoadd.d zero, t0, (s2)
2:      lr.d t1, (s3)
        addi t1, t1, 1
        sc.d t2, t1, (s3)
        bnez t2, 2b
        addi s1, s1, -1
        bnez s1, 1b
        la t0, done
        li t1, 1
        amoadd.w zero, t1, (t0)
        beqz s0, hart0

        li t0, 1 << 3                   # MSIE: an IPI ends the WFI (MIE stays off: no trap)
        csrs mie, t0
3:      wfi
        li t1, MSIP
        slli t2, s0, 2
        add t1, t1, t2
        lw t0, 0(t1)
        beqz t0, 3b
        sw zero, 0(t1)                  # clear our msip
        la t0, woken
        li t1, 1
        amoadd.w zero, t1, (t0)
4:      wfi
        j 4b

hart0:
        la t0, done
5:      lw t1, 0(t0)
        li t2, 4
        bne t1, t2, 5b
        la t0, amo_count
        ld s4, 0(t0)
        SAY("amoadd total ", s4)
        la t0, lrsc_count
        ld s4, 0(t0)
        SAY("lr/sc total ", s4)
        li t0, NHARTS
        ld s4, 0(t0)
        SAY("harts ", s4)
        li s5, 1                        # wake harts 1..3 in turn
6:      li t1, MSIP
        slli t2, s5, 2
        add t1, t1, t2
        li t0, 1
        sw t0, 0(t1)
        la t0, woken
7:      lw t1, 0(t0)
        bne t1, s5, 7b                  # hart s5 counted itself
        addi s5, s5, 1
        li t0, 4
        bne s5, t0, 6b
        la t0, woken
        lw s4, 0(t0)
        SAY("woken by ipi ", s4)
        EXIT(0)
bad:
        EXIT(1)

UTIL_ROUTINES

        .data
        .align 3
amo_count:  .dword 0
lrsc_count: .dword 0
done:       .word 0
woken:      .word 0
        .align 4
stacks: .zero 4096
