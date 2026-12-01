/* sys/boot.h - the boot contract (docs/OS.md "Boot"):
 *   - the boot block, disk block 0: two kernel slots, A and B, each
 *     with a checksum, the active one and a tries counter;
 *   - struct bootinfo, what the firmware hands to the kernel.
 * Shared by the BIOS (os/boot), the kernel, kinstall and the host tool
 * tfs. Plain C that trc and a host compiler read alike: no bit
 * operations, and no value or intermediate beyond 26 trits. */
#ifndef _SYS_BOOT_H
#define _SYS_BOOT_H

/* ---- the boot block (729 words) ----
 * Words 1..5 always describe the active kernel, as in the first format
 * (version 0), so an old BIOS still boots it; word 6 locates the
 * superblock in both formats. */
#define BB_MAGIC     4782969L  /* word 0: 3^14, as a TRX file */
#define BB_START     1         /* first block of the active kernel */
#define BB_BLOCKS    2         /* blocks of its slot */
#define BB_WORDS     3         /* kernel words */
#define BB_LOAD      4         /* load address */
#define BB_ENTRY     5         /* entry */
#define BB_SUPER     6         /* the superblock's block */
#define BB_VER       7         /* format: 0 the first (one kernel), 2 two slots */
#define BB_ACTIVE    8         /* the slot to boot: 0 = A, 1 = B */
#define BB_TRIES     9         /* boots of a trial slot so far */
#define BB_MAXTRIES  10        /* after this many, the BIOS falls back */
#define BB_GEN       11        /* generation of the last install */
#define BB_TREE      12        /* the base tree of slot A (B at BB_TREE + 1): 0 is
                                * /system/A, 1 /system/B; the kernel puts it under
                                * /usr (docs/OS.md "The base: trees A and B") */
#define BB_SLOT      27        /* slot A's record; slot B's at BB_SLOT + BB_SLOTW */
#define BB_SLOTW     27

#define BB_VERSION   2
#define BB_SLOTSIZE  486       /* blocks per slot on a new disk: twice today's kernel */
#define BB_OLDRESERVE 243      /* the first format's kernel area */
#define BB_DEFTRIES  3

/* a slot's record (words from its start in the boot block) */
#define SL_START     0         /* first block */
#define SL_BLOCKS    1         /* size in blocks */
#define SL_WORDS     2         /* kernel words, 0 = empty */
#define SL_LOAD      3
#define SL_ENTRY     4
#define SL_SUM       5         /* boot_sum of the kernel words */
#define SL_STATE     6         /* SLOT_* */
#define SL_GEN       7         /* install generation */
#define SL_TIME      8         /* install time, seconds since 1970 */
#define SL_BUILD     9         /* build id ("#812 7f26fd0"), a character a word, 0-ended */
#define SL_BUILDN    18

#define SLOT_EMPTY   0
#define SLOT_GOOD    1         /* reached a good start (or written by mkfs) */
#define SLOT_TRIAL   2         /* installed, not yet confirmed by a good start */
#define SLOT_BAD     3         /* failed its checksum or ran out of tries */

/* The checksum of a kernel image: Fletcher's, over its words reduced
 * modulo a prime below 3^13, so no intermediate leaves 26 trits on
 * trivm or differs on a 64-bit host (both use C's remainder).
 * ab[0], ab[1] start at 0; boot_sum_end gives the value. */
#define BOOT_SUM_P   1594301L

static void boot_sum_step(long *ab, long *w, long n)
{
    long a = ab[0], b = ab[1];
    for (long i = 0; i < n; i++) {
        a = (a + w[i] % BOOT_SUM_P) % BOOT_SUM_P;
        b = (b + a) % BOOT_SUM_P;
    }
    ab[0] = a;
    ab[1] = b;
}

static long boot_sum_end(long *ab) { return ab[1] * BOOT_SUM_P + ab[0]; }

/* ---- boot information: firmware -> kernel ----
 * On trivm the BIOS writes it at physical BOOTINFO_PA (in page 0, below
 * the kernel and never a page frame). The kernel copies it before it
 * hands out memory. On another machine the arch's early code fills the
 * same structure (docs/ARCH.md). */
#define BOOTINFO_PA  729
#define BI_MAGIC     4782975L  /* 3^14 + 6 */
#define BI_VERSION   2         /* 2: resv_base, resv_size, sbi */

/* riscv64 (docs/ARCH-PORT.md "SBI"): a kernel that starts in S mode
 * under a resident SBI firmware says so with KERNEL_SMODE right after
 * its first instruction (a jump over it), as Linux's Image header does;
 * the firmware then enters it in S mode with a2 = SBI_HANDOFF. Without
 * the mark (an older kernel) it enters in M mode, as before. */
#define KERNEL_SMODE 1396853075L       /* "SBIS" */
#define SBI_HANDOFF  5456457L          /* "SBI" */

/* why another slot than the active one booted */
#define BI_FB_NONE   0
#define BI_FB_SUM    1         /* the active slot failed its checksum */
#define BI_FB_TRIES  2         /* the active slot never reached a good start */

struct bootinfo {
    long magic, version;
    long size;                 /* sizeof(struct bootinfo), to check */
    long firmware;             /* BIOS version * 100 */
    long memsz;                /* RAM in trytes */
    long nharts;
    long con_tty;              /* 1: the console is a terminal */
    long disk_blocks;          /* 0: no disk */
    long nic;                  /* 1: a network card */
    long mac_lo, mac_hi;       /* its MAC address: low 32 and high 16 bits */
    long rtc;                  /* wall clock at hand-off, 0: none */
    long timer;                /* 1: a timer (TMR, CLOCK) */
    long entropy;              /* 1: the ENTROPY register gives random bits */
    long clock_ms;             /* CLOCK at hand-off */
    long bootfmt;              /* boot block format: 0 the first, 2 two slots */
    long slot;                 /* booted: 0 = A, 1 = B, -1 the only kernel (format 0) */
    long active;               /* the boot block's active slot after the BIOS */
    long fallback;             /* BI_FB_*: why `slot` booted instead of `failed` */
    long failed;               /* the slot that failed */
    long chosen;               /* 1: picked in the boot menu, for this boot only */
    long tries;                /* this is try N of a trial slot; 0: not a trial */
    long maxtries;
    long gen;                  /* install generation of the booted kernel */
    long kwords, ksum;         /* its size in words and checksum */
    long resv_base, resv_size; /* RAM the firmware keeps (its SBI part), real
                                * addresses; the kernel leaves it alone */
    long sbi;                  /* 1: the firmware answers SBI calls (riscv64) */
    char build[18];            /* its build id, when the installer found one */
    char args[128];            /* the boot argument line, 0-ended */
};

#endif
