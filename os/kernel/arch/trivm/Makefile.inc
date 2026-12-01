# os/kernel/arch/trivm/Makefile.inc - the ternary machine's part of the
# kernel build (the Makefile includes it for TARGET=trivm).
# The kernel: a TRX linked raw at 2187, with trc's runtime (rt.o).
KERNEL        = $(OUT)/kernel.trx
KERN_LDFLAGS  = -r -b 2187
KERN_MORE     = $(OSO)/lib/rt.o
# the BIOS (os/boot/trivm) and loadable modules (os/modules)
BOOT          = $(OUT)/bios.trx
MODULES       = yes
# running it (make run, trinix.sh): the BIOS boots the kernel from the
# disk's slots; up to NCPU harts (machine.h); the NIC on the slirp gateway
EMU_ARGS      = -s $(OSO)/kernel.map -d $(DISK) $(OUT)/bios.trx
HARTS_MAX     = 8
EMU_NET       = yes
