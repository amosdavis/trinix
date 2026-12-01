# fp.s - the F and D extensions where riscv-tests do not look: misa,
# mstatus.FS (Off traps, writes make it Dirty, SD follows), NaN-boxing
# and the raw moves, RMM ties (normal and subnormal), the sign of an
# exact zero under RDN, underflow after rounding, inf * 0 + qNaN,
# conversions with RMM, reserved rounding modes.
#include "util.h"
#define FSET(f, v)  li t0, v; fmv.w.x f, t0
#define FDSET(f, v) li t0, v; fmv.d.x f, t0
#define FLAGS(str)  frflags t0; fsflags x0; SAY(str, t0)
#define STATUS(str) csrr t0, mstatus; srli t1, t0, 13; andi t1, t1, 3; srli t0, t0, 63; \
                    slli t0, t0, 4; or t0, t0, t1; SAY(str, t0)
        .text
        .globl _start
_start:
        la sp, stack_top
        la t0, handler
        csrw mtvec, t0
        csrr t0, misa
        andi t0, t0, 0x28
        SAY("misa F and D ", t0)

        li s4, 0                        # FS Off: all illegal
        fadd.s f1, f2, f3
        SAY("fadd.s, FS Off: cause ", s4)
        li s4, 0
        la t1, word
        fld f1, 0(t1)
        SAY("fld, FS Off: cause ", s4)
        li s4, 0
        frflags t0
        SAY("frflags, FS Off: cause ", s4)

        li t0, 0x2000                   # FS Initial
        csrs mstatus, t0
        STATUS("SD and FS ")
        fmv.x.d t0, f1                  # reads only
        STATUS("after fmv.x.d ")
        fmv.d.x f1, zero
        STATUS("after fmv.d.x ")
        csrr t0, sstatus
        srli t0, t0, 63
        SAY("sstatus SD ", t0)
        li t0, 0x4000                   # back to Initial
        csrc mstatus, t0
        csrwi frm, 0
        STATUS("after csrwi frm ")

        li t0, 0x3f800000               # 1.0f, not NaN-boxed
        fmv.d.x f1, t0
        fadd.s f2, f1, f1
        fmv.x.d t0, f2
        SAY("unboxed + unboxed ", t0)
        fclass.s t0, f1
        SAY("fclass.s unboxed ", t0)
        fsgnjn.s f2, f1, f1
        fmv.x.d t0, f2
        SAY("fneg.s unboxed ", t0)
        fmv.x.w t0, f1
        SAY("fmv.x.w unboxed ", t0)
        la s8, word
        fsw f1, 0(s8)
        lwu t0, 0(s8)
        SAY("fsw unboxed ", t0)
        flw f2, 0(s8)
        fmv.x.d t0, f2
        SAY("flw ", t0)
        li t0, -1
        fmv.w.x f2, t0
        fmv.x.w t0, f2
        SAY("fmv.x.w sign-extends ", t0)

        FSET(f1, 0x3f800000)            # 1 + 2^-24: a tie
        FSET(f2, 0x33800000)
        fadd.s f3, f1, f2, rne
        fmv.x.w t0, f3
        SAY("1+2^-24 rne ", t0)
        fadd.s f3, f1, f2, rmm
        fmv.x.w t0, f3
        SAY("1+2^-24 rmm ", t0)
        csrwi frm, 4
        fadd.s f3, f1, f2
        fmv.x.w t0, f3
        SAY("1+2^-24 dyn=rmm ", t0)
        csrwi frm, 0
        fsub.s f3, f1, f2, rmm
        fmv.x.w t0, f3
        SAY("1-2^-24 rmm ", t0)
        FLAGS("  flags ")
        FDSET(f1, 0x3ff0000000000000)   # 1 + 2^-53
        FDSET(f2, 0x3ca0000000000000)
        fadd.d f3, f1, f2, rne
        fmv.x.d t0, f3
        SAY("1+2^-53 rne ", t0)
        fadd.d f3, f1, f2, rmm
        fmv.x.d t0, f3
        SAY("1+2^-53 rmm ", t0)
        FDSET(f1, 0x3ff0000000000001)   # (1+2^-52)^2 = 1 + 2^-51 + 2^-104
        fmul.d f3, f1, f1, rmm
        fmv.x.d t0, f3
        SAY("(1+2^-52)^2 rmm ", t0)
        FSET(f1, 5)                     # 5 * 2^-149 / 2: a subnormal tie
        FSET(f2, 0x40000000)
        fdiv.s f3, f1, f2, rne
        fmv.x.w t0, f3
        SAY("2.5 * 2^-149 rne ", t0)
        fdiv.s f3, f1, f2, rmm
        fmv.x.w t0, f3
        SAY("2.5 * 2^-149 rmm ", t0)
        FLAGS("  flags ")
        FDSET(f1, 0x3ff8000000000000)   # 1.5 * 1.5 + 2^-52: fused, one rounding
        FDSET(f2, 0x3cb0000000000000)
        fmadd.d f3, f1, f1, f2, rmm
        fmv.x.d t0, f3
        SAY("1.5*1.5+2^-52 rmm ", t0)

        FDSET(f1, 0x3ff0000000000000)   # x - x
        fsub.d f3, f1, f1, rdn
        fmv.x.d t0, f3
        SAY("1-1 rdn ", t0)
        fsub.d f3, f1, f1, rne
        fmv.x.d t0, f3
        SAY("1-1 rne ", t0)

        FDSET(f1, 0x0028000000000000)   # rounds to the smallest normal: not tiny
        FDSET(f2, 0x3fd5555555555555)
        fmul.d f3, f1, f2
        fmv.x.d t0, f3
        SAY("tiny before rounding ", t0)
        FLAGS("  flags ")
        FDSET(f1, 0x0010000000000000)   # just below the smallest normal: tiny
        FDSET(f2, 0x3fefffffffffffff)
        fmul.d f3, f1, f2, rdn
        fmv.x.d t0, f3
        SAY("tiny after rounding ", t0)
        FLAGS("  flags ")

        FDSET(f1, 0x7ff0000000000000)   # inf * 0 + qNaN
        FDSET(f2, 0)
        FDSET(f3, 0x7ff8000000000000)
        fmadd.d f4, f1, f2, f3
        fmv.x.d t0, f4
        SAY("inf*0+qNaN ", t0)
        FLAGS("  flags ")
        FSET(f1, 0x7f800001)            # fmin(sNaN, 1)
        FSET(f2, 0x3f800000)
        fmin.s f3, f1, f2
        fmv.x.w t0, f3
        SAY("fmin(sNaN, 1) ", t0)
        FLAGS("  flags ")
        FDSET(f1, 0x8000000000000000)
        FDSET(f2, 0)
        fmin.d f3, f2, f1
        fmv.x.d t0, f3
        SAY("fmin(+0, -0) ", t0)
        fmax.d f3, f1, f2
        fmv.x.d t0, f3
        SAY("fmax(-0, +0) ", t0)

        FDSET(f1, 0xbff0000000000000)   # -1.0
        fcvt.wu.d t0, f1
        SAY("fcvt.wu.d -1 ", t0)
        FLAGS("  flags ")
        FSET(f1, 0x7fc00000)
        fcvt.w.s t0, f1
        SAY("fcvt.w.s NaN ", t0)
        fcvt.lu.s t0, f1
        SAY("fcvt.lu.s NaN ", t0)
        FLAGS("  flags ")
        FDSET(f1, 0xc004000000000000)   # -2.5
        fcvt.l.d t0, f1, rmm
        SAY("fcvt.l.d -2.5 rmm ", t0)
        fcvt.l.d t0, f1, rne
        SAY("fcvt.l.d -2.5 rne ", t0)
        fcvt.l.d t0, f1, rup
        SAY("fcvt.l.d -2.5 rup ", t0)
        li s8, 0x1000001                # 2^24 + 1
        fcvt.s.l f3, s8, rmm
        fmv.x.w t0, f3
        SAY("fcvt.s.l 2^24+1 rmm ", t0)
        fcvt.s.l f3, s8, rne
        fmv.x.w t0, f3
        SAY("fcvt.s.l 2^24+1 rne ", t0)
        FDSET(f1, 0x3ff0000010000000)   # 1 + 2^-24
        fcvt.s.d f3, f1, rmm
        fmv.x.w t0, f3
        SAY("fcvt.s.d 1+2^-24 rmm ", t0)
        FLAGS("  flags ")

        li s4, 0                        # rm 5: reserved
        .word 0x003150d3                # fadd.s f1, f2, f3, rm=5
        SAY("rm 5: cause ", s4)
        li s4, 0
        csrwi frm, 5                    # DYN with a reserved frm
        fadd.s f1, f2, f3
        SAY("frm 5: cause ", s4)
        li s4, 0
        fsgnj.s f1, f2, f3              # no rounding: frm does not matter
        SAY("frm 5, fsgnj.s: cause ", s4)
        csrr t0, fcsr
        SAY("fcsr ", t0)
        EXIT(0)

        .align 2
handler:
        csrr s4, mcause
        csrr t6, mepc
        addi t6, t6, 4
        csrw mepc, t6
        mret

UTIL_ROUTINES

        .data
        .align 4
word:   .dword 0, 0
stack:  .zero 256
stack_top:
