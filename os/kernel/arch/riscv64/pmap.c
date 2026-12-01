/* pmap.c - Sv39 page tables for riscv64 (trivm's is arch/trivm/pmap.c;
 * docs/ARCH-PORT.md "The RV64 boot path").
 *
 * Every address space is a root table (its physical address is struct
 * tgroup's pt) with three parts:
 *   - root[2]: all of RAM at its own address, one 1 GiB page, kernel
 *     only (the kernel's pointers are real addresses: machine.h P2V);
 *   - root[0] -> a table for the low gigabyte, whose entry 128 is the
 *     device window (2 MiB at 0x10000000, kernel only), and whose
 *     entries below hold the user's level-0 tables: user pages lie in
 *     [0, USTACK_TOP), 0x10000000;
 *   - nothing else.
 * The kernel's own table (rv_kroot, rv_kl1 in entry.tas) has the same
 * kernel parts and no user pages; it is the one in satp at boot and
 * whenever the current table is being freed. */
#include "../../kernel.h"

#ifdef __riscv

#define PTE_V 1L
#define PTE_R 2L
#define PTE_W 4L
#define PTE_X 8L
#define PTE_U 16L
#define PTE_G 32L
#define PTE_A 64L
#define PTE_D 128L
#define NPTE  512
#define DEV_L1 (IO_BASE / (2L * 1024 * 1024))   /* 128: the device window's entry */

extern long rv_kroot[NPTE], rv_kl1[NPTE];
static long kpt;                                /* the kernel's table */

/* a PTE pointing at kernel physical address pa, and back */
static long mkpte(long pa, long flags) { return (pa + RAM_BASE) / 4096 * 1024 + flags; }
static long pte_pa(long pte) { return pte / 1024 * 4096 - RAM_BASE; }
static long *table(long pte) { return (long *)P2V(pte_pa(pte)); }
static int valid(long pte) { return pte % 2 != 0; }
static int leaf(long pte) { return pte / 2 % 8 != 0; }   /* R, W or X */

static void kernel_parts(long *root, long *l1)
{
    root[2] = mkpte(0, PTE_V | PTE_R | PTE_W | PTE_X | PTE_G | PTE_A | PTE_D);
    l1[DEV_L1] = mkpte(IO_BASE - RAM_BASE, PTE_V | PTE_R | PTE_W | PTE_G | PTE_A | PTE_D);
    root[0] = mkpte(V2P(l1), PTE_V);
}

/* entry.tas, before kmain: the kernel's table, then Sv39 on */
void rv_vm_init(void)
{
    kernel_parts(rv_kroot, rv_kl1);
    kpt = V2P(rv_kroot);
    arch_pt_load(kpt);
}

/* satp for table pt: mode 8 (Sv39) in bits 63..60, so the value is
 * negative as a long; the table's page number below */
static long satp_of(long pt) { return (long)(8UL << 60) + (pt + RAM_BASE) / 4096; }

/* a new address space may hold code another hart (or this one) put in
 * recycled frames: exec, fork, a migration all come through here */
void arch_pt_load(long pt) { rv_set_satp(satp_of(pt)); rv_fence_i(); }

/* a started hart (entry.tas ap_entry): the kernel's table, as hart 0 made it */
void rv_vm_ap(void) { arch_pt_load(kpt); }

long arch_pt_current(void) { return (long)((unsigned long)rv_csr_satp() % (1UL << 44)) * 4096 - RAM_BASE; }

/* an empty address space: its root table, 0 if no memory */
long pmap_create(void)
{
    long r = frame_alloc(), l = r ? frame_alloc() : 0;
    if (!l) {
        if (r) frame_unref(r);
        return 0;
    }
    kernel_parts((long *)P2V(r * PAGE), (long *)P2V(l * PAGE));
    return r * PAGE;
}

/* the level-0 table of user page pg, 0 if there is none */
static long *l0_of(long pt, long pg)
{
    long *l1 = table(((long *)P2V(pt))[0]);
    long e = l1[pg / NPTE];
    return valid(e) && !leaf(e) ? table(e) : 0;
}

/* free the tables (uvm_free removed every page already) */
void pmap_destroy(long pt)
{
    if (rv_csr_satp() == satp_of(pt)) arch_pt_load(kpt);   /* not the table in use */
    long l1pte = ((long *)P2V(pt))[0], *l1 = table(l1pte);
    for (long i = 0; i < DEV_L1; i++)
        if (valid(l1[i])) frame_unref(pte_pa(l1[i]) / PAGE);
    frame_unref(pte_pa(l1pte) / PAGE);
    frame_unref(pt / PAGE);
}

/* the frame at user page pg, 0 if none; *prot gets PROT_RW, PROT_R or
 * PROT_NONE */
long pmap_lookup(long pt, long pg, int *prot)
{
    long *l0 = l0_of(pt, pg), e = l0 ? l0[pg % NPTE] : 0;
    if (!valid(e)) e = 0;
    if (prot) *prot = !e ? PROT_NONE : e / PTE_W % 2 ? PROT_RW : PROT_R;
    return e ? pte_pa(e) / PAGE : 0;
}

/* map frame f at user page pg. pmap_enter cannot fail on trivm; here a
 * level-0 table may be needed, and without memory for one the kernel
 * stops */
void pmap_enter(long pt, long pg, long f, int prot)
{
    long *l0 = l0_of(pt, pg);
    if (!l0) {
        long *l1 = table(((long *)P2V(pt))[0]), t = frame_alloc();
        if (!t) panic("pmap: no memory for a page table");
        l1[pg / NPTE] = mkpte(t * PAGE, PTE_V);
        l0 = (long *)P2V(t * PAGE);
    }
    long fl = PTE_V | PTE_R | PTE_X | PTE_U | PTE_A | (prot == PROT_RW ? PTE_W | PTE_D : 0);
    l0[pg % NPTE] = mkpte(f * PAGE, fl);
}

void pmap_remove(long pt, long pg)
{
    long *l0 = l0_of(pt, pg);
    if (l0) l0[pg % NPTE] = 0;
}

/* the first mapped page in [pg, end), else end: empty level-0 tables
 * are skipped whole */
long pmap_next(long pt, long pg, long end)
{
    long *l1 = table(((long *)P2V(pt))[0]);
    while (pg < end) {
        long e = l1[pg / NPTE], next = (pg / NPTE + 1) * NPTE;
        if (valid(e) && !leaf(e)) {
            long *l0 = table(e);
            for (; pg < end && pg < next; pg++) if (valid(l0[pg % NPTE])) return pg;
        }
        pg = next;
    }
    return end;
}

#endif
