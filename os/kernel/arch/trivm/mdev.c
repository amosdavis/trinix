/* mdev.c - what trivm says about itself in /proc (docs/ARCH.md step
 * B3: the device texts that are functions): /proc/cpuinfo's lines about
 * the machine and /proc/meminfo's note on units. procfs.c writes the
 * rest around them with the same helpers. */
#include "../../kernel.h"

#ifdef __trivm__

static void ci(char *k, char *v) { procfs_key(k); procfs_put(v); procfs_put("\n"); }

/* the host's CPU name, a character a read of HOSTINFO */
static void host_cpu(void)
{
    char c[2];
    c[1] = 0;
    arch_hostinfo_rewind();
    for (int i = 0; i < 200; i++) {
        long ch = arch_hostinfo_getc();
        if (ch <= 0) break;
        c[0] = (char)ch;
        procfs_put(c);
    }
}

/* /proc/cpuinfo for hart 0: part 0 before the generic lines (speed,
 * instructions, timer), part 1 after them */
void arch_cpuinfo(int part)
{
    if (part == 0) {
        ci("vendor_id", "TernaryTrivm");
        ci("model name", CPU_MODEL);
        ci("cpu family", "3 (radix)");
        ci("word size", "27 trits = 3 trytes of 9 trits");
        ci("registers", "27 x 27 trits (r0 = 0, sp = r24, fp = r25, lr = r26)");
        procfs_key("address bits"); procfs_put("27 trits virtual ("); procfs_putn(NPAGES * PAGE);
        procfs_put(" trytes per process), "); procfs_putn(bootinfo_memsz()); procfs_put(" trytes physical\n");
        procfs_key("page size"); procfs_putn(PAGE); procfs_put(" trytes (3^7)\n");
        ci("fpu", "yes: float 21-trit, double 45-trit mantissa, radix 3, correctly rounded");
        return;
    }
    ci("flags", "mmu paging umode rfe wfi timer-irq console-irq dma-disk tmin tmax tmul text tins fpu dfpu fsqrt");
    procfs_key("emulated on"); host_cpu(); procfs_put("\n");
}

/* /proc/meminfo's last line: what its unit is */
void arch_meminfo(void) { procfs_put("(T = trytes: 9 trits each; a word is 3 trytes)\n"); }

#endif
