/* mmu.c - Sv39 translation with a small TLB, and the slow paths of
 * loads, stores, fetches and atomics: translated, misaligned (done
 * byte by byte, as the platform allows), MMIO and faults. The A and D
 * bits are set by the hardware walk. */
#include "rv64.h"

#define PTE_V 1
#define PTE_R 2
#define PTE_W 4
#define PTE_X 8
#define PTE_U 16
#define PTE_A 64
#define PTE_D 128

static const int pf_cause[3] = { EXC_IPAGE, EXC_LPAGE, EXC_SPAGE };
static const int af_cause[3] = { EXC_IFAULT, EXC_LFAULT, EXC_SFAULT };

void rv_tlb_flush(RV *rv)
{
    for (int i = 0; i < TLB_N; i++) rv->tlb[i].tag = 0;
    rv->fpage = 1;
}

/* may the current mode use a leaf with these bits for this access? */
static int pte_ok(RV *rv, uint32_t pte, int acc)
{
    int priv = acc == ACC_FETCH ? rv->priv : rv->dpriv;
    if (priv == PRV_U && !(pte & PTE_U)) return 0;
    if (priv == PRV_S && (pte & PTE_U) && (acc == ACC_FETCH || !(rv->mstatus & MS_SUM))) return 0;
    if (acc == ACC_FETCH) return (pte & PTE_X) != 0;
    if (acc == ACC_LOAD) return (pte & PTE_R) || ((rv->mstatus & MS_MXR) && (pte & PTE_X));
    return (pte & PTE_W) != 0;
}

/* the walk of the privileged specification, section "Virtual Address
 * Translation Process", for Sv39 */
static int walk(RV *rv, uint64_t va, int acc, uint64_t *pa, uint32_t *flags)
{
    uint64_t a = (rv->satp & ((1ULL << 44) - 1)) << 12, pte;
    if ((uint64_t)((int64_t)(va << 25) >> 25) != va) return pf_cause[acc];
    for (int i = 2; i >= 0; i--) {
        uint64_t pteaddr = a + ((va >> (12 + 9 * i)) & 511) * 8;
        uint8_t *p = rv_ram(rv, pteaddr, 8);
        if (!p) return af_cause[acc];
        memcpy(&pte, p, 8);
        if (!(pte & PTE_V) || (!(pte & PTE_R) && (pte & PTE_W)) || (pte >> 54)) return pf_cause[acc];
        if (!(pte & (PTE_R | PTE_X))) {                  /* pointer to the next level */
            a = ((pte >> 10) & ((1ULL << 44) - 1)) << 12;
            continue;
        }
        if (!pte_ok(rv, (uint32_t)pte, acc)) return pf_cause[acc];
        uint64_t ppn = (pte >> 10) & ((1ULL << 44) - 1);
        uint64_t lowmask = (1ULL << (9 * i)) - 1;
        if (ppn & lowmask) return pf_cause[acc];         /* misaligned superpage */
        uint64_t nw = pte | PTE_A | (acc == ACC_STORE ? PTE_D : 0);
        if (nw != pte) { memcpy(p, &nw, 8); pte = nw; }
        *pa = ((ppn | ((va >> 12) & lowmask)) << 12) | (va & 4095);
        *flags = (uint32_t)pte & 0xff;
        return 0;
    }
    return pf_cause[acc];
}

/* 0 or the exception cause */
int rv_translate(RV *rv, uint64_t va, int acc, uint64_t *pa)
{
    if (acc == ACC_FETCH ? !rv->ixlate : !rv->dxlate) { *pa = va; return 0; }
    uint64_t vpn = va >> 12;
    unsigned i = (unsigned)(vpn & (TLB_N - 1));
    if (rv->tlb[i].tag == vpn + 1) {
        uint32_t f = rv->tlb[i].pte;
        if (pte_ok(rv, f, acc) && (acc != ACC_STORE || (f & PTE_D))) {
            *pa = rv->tlb[i].pa | (va & 4095);
            return 0;
        }
    }
    uint32_t f = 0;                       /* set by walk() when it returns 0 (gcc cannot see that) */
    int c = walk(rv, va, acc, pa, &f);
    if (c) return c;
    rv->tlb[i].tag = vpn + 1;
    rv->tlb[i].pa = *pa & ~4095ULL;
    rv->tlb[i].pte = f;
    return 0;
}

/* one access that does not cross a page: RAM or MMIO */
static int access1(RV *rv, uint64_t va, int size, uint64_t *v, int acc)
{
    uint64_t pa;
    int c = rv_translate(rv, va, acc, &pa);
    if (c) { rv_exception(rv, (uint64_t)c, va); return -1; }
    uint8_t *p = rv_ram(rv, pa, size);
    if (p) {
        if (acc == ACC_STORE) memcpy(p, v, (size_t)size);
        else { *v = 0; memcpy(v, p, (size_t)size); }
        return 0;
    }
    uint64_t mask = size == 8 ? ~0ULL : (1ULL << (8 * size)) - 1;
    if ((pa & (uint64_t)(size - 1)) == 0 &&
        (acc == ACC_STORE ? rv_mmio_write(rv, pa, size, *v & mask) : rv_mmio_read(rv, pa, size, v)) == 0) {
        *v &= mask;                      /* a narrow access sees the low bytes */
        return 0;
    }
    rv_exception(rv, (uint64_t)af_cause[acc], va);
    return -1;
}

/* misaligned across a page: byte by byte, all translations first so a
 * fault leaves memory unchanged; tval is the first byte that faults */
static int split(RV *rv, uint64_t va, int size, uint64_t *v, int acc)
{
    uint64_t pa[8];
    for (int i = 0; i < size; i++) {
        int c = rv_translate(rv, va + (uint64_t)i, acc, &pa[i]);
        if (c) { rv_exception(rv, (uint64_t)c, va + (uint64_t)i); return -1; }
        if (!rv_ram(rv, pa[i], 1)) { rv_exception(rv, (uint64_t)af_cause[acc], va + (uint64_t)i); return -1; }
    }
    uint8_t *b = (uint8_t *)v;
    if (acc != ACC_STORE) *v = 0;
    for (int i = 0; i < size; i++) {
        uint8_t *p = rv_ram(rv, pa[i], 1);
        if (acc == ACC_STORE) *p = b[i];
        else b[i] = *p;
    }
    return 0;
}

int rv_load_slow(RV *rv, uint64_t va, int size, uint64_t *v)
{
    if (((va & 4095) + (uint64_t)size) > 4096) return split(rv, va, size, v, ACC_LOAD);
    return access1(rv, va, size, v, ACC_LOAD);
}

int rv_store_slow(RV *rv, uint64_t va, int size, uint64_t v)
{
    if (((va & 4095) + (uint64_t)size) > 4096) return split(rv, va, size, &v, ACC_STORE);
    return access1(rv, va, size, &v, ACC_STORE);
}

/* fetch at rv->pc; sets the fetch page for the fast path in exec.c */
int rv_fetch_slow(RV *rv, uint32_t *insn)
{
    uint64_t pa, va = rv->pc;
    int c = rv_translate(rv, va, ACC_FETCH, &pa);
    if (c) { rv_exception(rv, (uint64_t)c, va); return -1; }
    uint8_t *p = rv_ram(rv, pa & ~4095ULL, 4096);
    if (!p) { rv_exception(rv, EXC_IFAULT, va); return -1; }
    rv->fpage = va & ~4095ULL;
    rv->fhost = p;
    memcpy(insn, p + (va & 4095), 4);
    return 0;
}

/* the RAM address of an aligned LR/SC/AMO operand; size < 0: LR
 * (reports load faults) */
int rv_amo_addr(RV *rv, uint64_t va, int size, uint8_t **p)
{
    int acc = size < 0 ? ACC_LOAD : ACC_STORE, n = size < 0 ? -size : size;
    uint64_t pa;
    if (va & (uint64_t)(n - 1)) {
        rv_exception(rv, acc == ACC_LOAD ? EXC_LMISALIGN : EXC_SMISALIGN, va);
        return -1;
    }
    int c = rv_translate(rv, va, acc, &pa);
    if (c) { rv_exception(rv, (uint64_t)c, va); return -1; }
    if (!(*p = rv_ram(rv, pa, n))) { rv_exception(rv, (uint64_t)af_cause[acc], va); return -1; }
    return 0;
}
