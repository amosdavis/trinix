# os/kernel/arch/riscv64/Makefile.inc - riscv64's part of the kernel
# build (the Makefile includes it for TARGET=riscv64).
# The kernel: an ELF64 at 0x80000000. IPv4 and the NIC's driver are
# loadable modules, as on trivm (os/modules, os/modules/arch/riscv64):
# /etc/rc.net loads them with insmod.
KERNEL        = $(OSO)/kernel.elf
KERN_LDFLAGS  =
KERN_BUILTIN  =
KERN_MORE     =
# the firmware (os/boot/riscv64, around os/boot/boot.c): an ELF at
# FW_BASE (bios.c), 64 MiB into RAM, which boots the kernel from the
# disk's slot A or B, as trivm's BIOS does
BOOT          = $(OSO)/bios.elf
MODULES       = yes
$(OSO)/bios.elf: $(OSO)/boot/start.o $(OSO)/boot/bios.o $(OSO)/boot/sbi.o $(OUT)/tld
	$(TLD) -b 0x84000000 -e _start -o $@ $(OSO)/boot/start.o $(OSO)/boot/bios.o $(OSO)/boot/sbi.o
# running it (make run, trinix.sh): trivm -m rv64 starts the firmware,
# which boots the kernel from the disk's slots and starts the other
# harts for it through SBI (trivm -m rv64 KERNEL.elf still runs a kernel,
# with one hart, or a bare program directly); up to 8 harts and an
# optional NIC on the shared gateway (docs/ARCH-PORT.md)
EMU_ARGS      = -m rv64 -d $(DISK) $(BOOT)
HARTS_MAX     = 8
EMU_NET       = yes

