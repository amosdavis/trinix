# boot.s - the state at entry: M mode, a0 = hart 0, a1 = struct
# bootinfo at the last page of RAM; the device window's registers.
#include "util.h"
        .text
        .globl _start
_start:
        mv s0, a0
        mv s1, a1
        la sp, stack_top
        SAY("hartid ", s0)
        SAY("bootinfo at ", s1)
        ld t0, 0(s1)
        SAY("magic ", t0)
        ld t0, 16(s1)
        SAY("size ", t0)
        ld t0, 32(s1)
        SAY("memsz ", t0)
        ld t0, 40(s1)
        SAY("nharts ", t0)
        ld t0, 96(s1)
        SAY("timer ", t0)
        ld t0, 128(s1)
        SAY("slot ", t0)
        csrr t0, mstatus
        srli t0, t0, 11
        andi t0, t0, 3
        SAY("mpp ", t0)
        csrr t0, misa
        SAY("misa ", t0)
        li t1, MEMSZ
        ld t0, 0(t1)
        SAY("MEMSZ ", t0)
        li t1, NHARTS
        ld t0, 0(t1)
        SAY("NHARTS ", t0)
        li t1, ENTROPY          # two reads differ (a 2^-32 chance not to)
        ld t0, 0(t1)
        ld t2, 0(t1)
        sub t0, t0, t2
        snez t0, t0
        SAY("entropy differs ", t0)
        EXIT(0)

UTIL_ROUTINES

        .data
        .align 4
stack:  .zero 256
stack_top:
