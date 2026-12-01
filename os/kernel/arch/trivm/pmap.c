/* pmap.c - trivm's page tables (docs/ARCH.md step B5; docs/ISA.md
 * "Paging"). An address space is one flat table of NPAGES words in
 * PTFRAMES frames, at a physical address (struct tgroup's pt): a word
 * per user page, 0 unmapped, f > 0 frame f read-write, -f frame f
 * read-only. The generic code (mem.c's uvm_*, exec, core dumps, /proc)
 * sees only these calls and PROT_NONE, PROT_R (read-only) and PROT_RW;
 * loading the table into the hart is machine.h's arch_pt_* accessors. */
#include "../../kernel.h"

#ifdef __trivm__

static long pte_get(long pt, long pg) { return *(long *)(P2V(pt) + pg * WORD); }
static void pte_set(long pt, long pg, long pte) { *(long *)(P2V(pt) + pg * WORD) = pte; }

/* Page tables are 27 frames; zeroing one costs as much as a small
 * program's whole run. uvm_free removes every page it maps, so a freed
 * table is all zero again and is kept here for the next process. */
#define PTPOOL 8
static long ptpool[PTPOOL];
static int npt;

/* an empty address space: its table's address, 0 if no memory */
long pmap_create(void)
{
    if (npt > 0) {
        long pt = ptpool[--npt];
        for (long pg = 0; vm_check && pg < NPAGES; pg++)
            if (pte_get(pt, pg)) {
                kprintf("vmcheck: pooled page table %ld has page %ld mapped (%ld)\n", pt, pg, pte_get(pt, pg));
                panic("vmcheck");
            }
        return pt;
    }
    return V2P(frames_alloc(PTFRAMES));         /* 0 stays 0: the identity */
}

/* the table of an address space with no page mapped any more */
void pmap_destroy(long pt)
{
    if (npt < PTPOOL) { ptpool[npt++] = pt; return; }   /* clean: see uvm_free */
    for (int k = 0; k < PTFRAMES; k++) frame_unref(pt / PAGE + k);
}

/* the frame at user page pg, 0 if none; *prot (when prot is not 0)
 * gets PROT_RW, PROT_R or PROT_NONE */
long pmap_lookup(long pt, long pg, int *prot)
{
    long pte = pte_get(pt, pg);
    if (prot) *prot = pte > 0 ? PROT_RW : pte < 0 ? PROT_R : PROT_NONE;
    return pte < 0 ? -pte : pte;
}

/* map frame f at user page pg, PROT_RW or PROT_R */
void pmap_enter(long pt, long pg, long f, int prot)
{
    pte_set(pt, pg, prot == PROT_RW ? f : -f);
}

void pmap_remove(long pt, long pg) { pte_set(pt, pg, 0); }

/* the first mapped page in [pg, end), else end: a scan of the table's
 * words (end is at most NPAGES) */
long pmap_next(long pt, long pg, long end)
{
    long *t = (long *)P2V(pt);
    while (pg < end && !t[pg]) pg++;
    return pg;
}

#endif
