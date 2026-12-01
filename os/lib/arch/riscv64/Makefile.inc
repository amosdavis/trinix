# os/lib/arch/riscv64/Makefile.inc - riscv64's part of libc and of
# linking programs (the Makefile includes it for TARGET=riscv64).
# Programs are linked at 0x10000 (UTEXT).
# Hand-written assembly: system call stubs, the libm functions that are
# one F or D instruction (fpu).
LIBC_ASM      = sys fpu
PROG_LDFLAGS  = -b 65536
# trivm's own parts of the C list: its trc helpers (rt64, fp) and its
# ternary float conversions (tfconv). riscv64's own: the IEEE
# conversions it shares with trc (tools/trc/bfconv.c) and the rest of
# libm (math.c here is the simple functions).
LIBC_SKIP     = rt64 fp tfconv
LIBC_MORE     = bfconv mathexp mathtrig

$(OSO)/lib/crypt.tas: os/lib/arch/riscv64/sha512.h
