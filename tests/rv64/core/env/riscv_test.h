/* riscv_test.h - trivm's environment for riscv-tests' -p- tests.
 *
 * Ours, in place of riscv-test-env (a submodule the tests' tarball does
 * not carry). It works like that environment's "p" (physical memory)
 * variant: the program starts in M mode at _start, sets up a trap
 * handler, clears satp, PMP and delegation, and enters the test body
 * with MRET in the mode the test asks for (U for RV64U, S for RV64S,
 * with SSI and STI delegated, M for RV64M; RV64UF is U with mstatus.FS
 * Initial, as riscv-test-env's RVTEST_FP_ENABLE). RVTEST_PASS and RVTEST_FAIL leave with ECALL. From U
 * or S mode it traps to the handler here, which ends the run with the
 * host call exit (docs/ISA-RV64.md "Host calls"): status 0 on PASS,
 * the failing test number on FAIL. In M mode the ECALL is the host
 * call itself: status 0 on PASS, 2 * test + 1 on FAIL. riscv-test-env
 * writes to `tohost` instead; nothing else differs in what a test sees.
 */
#ifndef TRIVM_RISCV_TEST_H
#define TRIVM_RISCV_TEST_H

#define TESTNUM gp

#define RVTEST_RV64U .set RVTEST_MPP, 0; .set RVTEST_MIDELEG, 0; .set RVTEST_FS, 0
#define RVTEST_RV64UF .set RVTEST_MPP, 0; .set RVTEST_MIDELEG, 0; .set RVTEST_FS, 1
#define RVTEST_RV64S .set RVTEST_MPP, 1; .set RVTEST_MIDELEG, 0x22; .set RVTEST_FS, 0
#define RVTEST_RV64M .set RVTEST_MPP, 3; .set RVTEST_MIDELEG, 0; .set RVTEST_FS, 0
#define RVTEST_RV32U RVTEST_RV64U

#define CAUSE_MISALIGNED_FETCH 0
#define CAUSE_FETCH_ACCESS 1
#define CAUSE_ILLEGAL_INSTRUCTION 2
#define CAUSE_BREAKPOINT 3
#define CAUSE_MISALIGNED_LOAD 4
#define CAUSE_LOAD_ACCESS 5
#define CAUSE_MISALIGNED_STORE 6
#define CAUSE_STORE_ACCESS 7
#define CAUSE_USER_ECALL 8
#define CAUSE_SUPERVISOR_ECALL 9
#define CAUSE_MACHINE_ECALL 11
#define CAUSE_FETCH_PAGE_FAULT 12
#define CAUSE_LOAD_PAGE_FAULT 13
#define CAUSE_STORE_PAGE_FAULT 15

#define MSTATUS_SIE 0x2
#define MSTATUS_MIE 0x8
#define MSTATUS_SPIE 0x20
#define MSTATUS_MPIE 0x80
#define MSTATUS_SPP 0x100
#define MSTATUS_MPP 0x1800
#define MSTATUS_MPRV 0x20000
#define MSTATUS_SUM 0x40000
#define MSTATUS_MXR 0x80000
#define MSTATUS_FS 0x6000
#define MSTATUS_TVM 0x100000
#define MSTATUS_TW 0x200000
#define MSTATUS_TSR 0x400000
#define SSTATUS_UXL 0x300000000
#define SSTATUS_SIE MSTATUS_SIE
#define SSTATUS_SPIE MSTATUS_SPIE
#define SSTATUS_SPP MSTATUS_SPP
#define SSTATUS_SUM MSTATUS_SUM
#define SSTATUS_MXR MSTATUS_MXR
#define MIP_SSIP 0x2
#define SIP_SSIP MIP_SSIP
#define SIP_STIP MIP_STIP
#define MIP_MSIP 0x8
#define MIP_STIP 0x20
#define MIP_MTIP 0x80
#define MIP_SEIP 0x200
#define PRV_U 0
#define PRV_S 1
#define PRV_M 3
#define SATP_MODE 0xF000000000000000
#define SATP_MODE_SV39 8
#define PTE_V 0x1
#define PTE_R 0x2
#define PTE_W 0x4
#define PTE_X 0x8
#define PTE_U 0x10
#define PTE_G 0x20
#define PTE_A 0x40
#define PTE_D 0x80
#define PTE_PPN_SHIFT 10
#define RISCV_PGSHIFT 12
#define RISCV_PGSIZE 4096
#define DRAM_BASE 0x80000000
#define MCONTROL_LOAD 0x1
#define MCONTROL_STORE 0x2
#define MCONTROL_EXECUTE 0x4
#define MCONTROL_U 0x8
#define MCONTROL_S 0x10
#define MCONTROL_M 0x40
#define PMP_R 0x01
#define PMP_W 0x02
#define PMP_X 0x04
#define PMP_NAPOT 0x18

/* each step that may touch a CSR the machine lacks runs with mtvec at
 * the label after it, as riscv-test-env does */
#define RVTEST_CODE_BEGIN                                               \
        .text;                                                          \
        .weak mtvec_handler;                                            \
        .weak stvec_handler;                                            \
        .globl _start;                                                  \
_start:                                                                 \
        j reset_vector;                                                 \
        .align 2;                                                       \
trap_vector:                                                            \
        csrr t5, mcause;                                                \
        li t6, CAUSE_USER_ECALL;                                        \
        beq t5, t6, rvtest_exit;                                        \
        li t6, CAUSE_SUPERVISOR_ECALL;                                  \
        beq t5, t6, rvtest_exit;                                        \
        la t5, mtvec_handler;                                           \
        beqz t5, 1f;                                                    \
        jr t5;                                                          \
1:      ori TESTNUM, TESTNUM, 1337;                                     \
rvtest_exit:                                                            \
        srli a0, TESTNUM, 1;                                            \
        li a7, 93;                                                      \
        ecall;                                                          \
        j rvtest_exit;                                                  \
reset_vector:                                                           \
        li x1, 0; li x2, 0; li x3, 0; li x4, 0; li x5, 0; li x6, 0;     \
        li x7, 0; li x8, 0; li x9, 0; li x10, 0; li x11, 0; li x12, 0;  \
        li x13, 0; li x14, 0; li x15, 0; li x16, 0; li x17, 0;          \
        li x18, 0; li x19, 0; li x20, 0; li x21, 0; li x22, 0;          \
        li x23, 0; li x24, 0; li x25, 0; li x26, 0; li x27, 0;          \
        li x28, 0; li x29, 0; li x30, 0; li x31, 0;                     \
        la t0, 1f; csrw mtvec, t0; csrwi satp, 0; .align 2; 1:          \
        la t0, 1f; csrw mtvec, t0;                                      \
        li t0, -1; csrw pmpaddr0, t0;                                   \
        li t0, PMP_NAPOT | PMP_R | PMP_W | PMP_X; csrw pmpcfg0, t0;     \
        .align 2; 1:                                                    \
        csrwi mie, 0;                                                   \
        la t0, 1f; csrw mtvec, t0;                                      \
        csrwi medeleg, 0; csrwi mideleg, 0; .align 2; 1:                \
        li TESTNUM, 0;                                                  \
        la t0, trap_vector;                                             \
        csrw mtvec, t0;                                                 \
        la t0, stvec_handler;                                           \
        beqz t0, 1f;                                                    \
        csrw stvec, t0;                                                 \
        li t0, (1 << CAUSE_LOAD_PAGE_FAULT) |                           \
               (1 << CAUSE_STORE_PAGE_FAULT) |                          \
               (1 << CAUSE_FETCH_PAGE_FAULT) |                          \
               (1 << CAUSE_MISALIGNED_FETCH) |                          \
               (1 << CAUSE_USER_ECALL) |                                \
               (1 << CAUSE_BREAKPOINT);                                 \
        csrw medeleg, t0;                                               \
1:      csrwi mstatus, 0;                                               \
        li t0, (RVTEST_MPP << 11) | (RVTEST_FS << 13);  /* FS Initial */ \
        csrs mstatus, t0;                                               \
        li t0, RVTEST_MIDELEG;      /* S tests: SSI and STI to S */     \
        csrs mideleg, t0;                                               \
        la t0, 1f;                                                      \
        csrw mepc, t0;                                                  \
        csrr a0, mhartid;                                               \
        mret;                                                           \
1:

#define RVTEST_CODE_END unimp

#define RVTEST_PASS                                                     \
        fence;                                                          \
        li TESTNUM, 1;                                                  \
        li a7, 93;                                                      \
        li a0, 0;                                                       \
        ecall

#define RVTEST_FAIL                                                     \
        fence;                                                          \
1:      beqz TESTNUM, 1b;                                               \
        sll TESTNUM, TESTNUM, 1;                                        \
        or TESTNUM, TESTNUM, 1;                                         \
        li a7, 93;                                                      \
        addi a0, TESTNUM, 0;                                            \
        ecall

#define EXTRA_DATA
#define RVTEST_DATA_BEGIN EXTRA_DATA .align 4; begin_signature:
#define RVTEST_DATA_END .align 4; end_signature:

#endif
