# priv.s - M, S and U mode with Sv39: M builds page tables (gigapages
# for the devices and for RAM, 4 KiB pages for U at 0x40000000),
# delegates page faults, illegal instructions and U's ECALL to S, and
# enters S with MRET. S checks SUM and an M-only CSR, then runs U with
# SRET. U faults on an unmapped page, a read-only page, an S page, and
# reads a CSR it may not; S reports each trap. U's ECALL ends in S,
# which checks the A and D bits the walk set, and S's ECALL goes to M.
#include "util.h"
#define UVA 0x40000000
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, m_handler
        csrw mtvec, t0
        la t0, root
        la t1, l1
        la t2, l0
        li t3, 0xc7                     # root[0]: 0..1 GiB, devices, RW
        sd t3, 0(t0)
        li t3, 0x200000cf               # root[2]: RAM at itself, RWX
        sd t3, 16(t0)
        srli t3, t1, 12                 # root[1] -> l1 -> l0
        slli t3, t3, 10
        ori t3, t3, 1
        sd t3, 8(t0)
        srli t3, t2, 12
        slli t3, t3, 10
        ori t3, t3, 1
        sd t3, 0(t1)
        la t4, user_code                # l0[0]: U code, R X U
        srli t3, t4, 12
        slli t3, t3, 10
        ori t3, t3, 0x1b
        sd t3, 0(t2)
        la t4, udata                    # l0[1]: U data, R W U
        srli t3, t4, 12
        slli t3, t3, 10
        ori t3, t3, 0x17
        sd t3, 8(t2)
        ori t3, t3, 0xc0                # l0[3]: the same page for S only
        xori t3, t3, 0x10
        sd t3, 24(t2)
        li t0, (1 << 2) | (1 << 8) | (1 << 12) | (1 << 13) | (1 << 15)
        csrw medeleg, t0
        la t0, s_handler
        csrw stvec, t0
        la t0, root
        srli t0, t0, 12
        li t1, 8 << 60
        or t0, t0, t1
        csrw satp, t0
        sfence.vma
        li t0, 3 << 11
        csrc mstatus, t0
        li t0, 1 << 11
        csrs mstatus, t0
        la t0, s_entry
        csrw mepc, t0
        mret

s_entry:
        li s9, UVA + 0x1000
        ld t0, 0(s9)                    # a U page with SUM 0: fault
        li t0, 1 << 18
        csrs sstatus, t0
        ld t0, 0(s9)                    # with SUM 1
        SAY("S: U page with SUM ", t0)
        li t0, 1 << 18
        csrc sstatus, t0
        li t0, 5
        li s9, UVA + 0x3000
        sd t0, 0(s9)                    # the S alias
        csrr t0, mstatus                # not for S: illegal
        li t0, UVA
        csrw sepc, t0
        li t0, 1 << 8
        csrc sstatus, t0                # SPP = U
        sret

        .align 2
s_handler:
        csrr s4, scause
        csrr s5, stval
        li t0, 8
        beq s4, t0, s_after_user
        SAY("S trap cause ", s4)
        SAY("  tval ", s5)
        csrr t0, sepc
        addi t0, t0, 4
        csrw sepc, t0
        sret

s_after_user:
        SAY("U ecall, a0 ", a0)
        csrr t0, sstatus
        srli t0, t0, 8
        andi t0, t0, 1
        SAY("  SPP ", t0)
        la s8, l0
        ld t0, 8(s8)
        andi t0, t0, 0xc0
        SAY("U data pte AD ", t0)
        ld t0, 0(s8)
        andi t0, t0, 0xc0
        SAY("U code pte AD ", t0)
        ecall                           # to M

        .align 2
m_handler:
        csrr s4, mcause
        csrr s5, mstatus
        srli s5, s5, 11
        andi s5, s5, 3
        SAY("M trap cause ", s4)
        SAY("  MPP ", s5)
        li t0, 9
        bne s4, t0, 1f
        EXIT(0)
1:      EXIT(1)

UTIL_ROUTINES

# U mode, run at UVA from its own page
        .align 12
user_code:
        li a1, UVA + 0x1000
        li t0, 77
        sd t0, 0(a1)                    # U data: fine
        li a1, UVA + 0x1ffc
        sd t0, 0(a1)                    # into the unmapped page: tval there
        li a1, UVA + 0x2000
        ld t0, 0(a1)                    # not mapped
        li a1, UVA
        sd t0, 0(a1)                    # read-only
        li a1, UVA + 0x3000
        ld t0, 0(a1)                    # an S page
        li a1, 0x80000000
        ld t0, 0(a1)                    # S's gigapage
        csrr t0, sstatus                # not for U
        li a1, UVA + 0x1000
        ld a0, 0(a1)
        ecall
        .align 12

        .data
        .align 12
root:   .zero 4096
l1:     .zero 4096
l0:     .zero 4096
udata:  .zero 4096
stack:  .zero 512
stack_top:
