# os/lib/arch/trivm/Makefile.inc - the ternary machine's part of libc
# and of linking programs (the Makefile includes it for TARGET=trivm).
# Hand-written assembly: system call stubs, the FPU's libm, string and
# TLM kernels; the C list of the Makefile has the rest.
LIBC_ASM      = sys fpu string_s tlm_s
LIBC_SKIP     =
LIBC_MORE     =
PROG_LDFLAGS  =
