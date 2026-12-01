/* csr.c - the privileged part of the RV64 core: CSRs (Zicsr), traps
 * and their delegation, interrupts, ECALL/EBREAK, MRET/SRET, WFI and
 * SFENCE.VMA. docs/ISA-RV64.md lists what is implemented. */
#include "rv64.h"

#define MSTATUS_W (MS_SIE | MS_MIE | MS_SPIE | MS_MPIE | MS_SPP | MS_MPP | \
                   MS_MPRV | MS_SUM | MS_MXR | MS_TVM | MS_TW | MS_TSR | MS_FS)
#define SSTATUS_M (MS_SIE | MS_SPIE | MS_SPP | MS_SUM | MS_MXR | MS_FS | (3ULL << 32))
#define MEDELEG_W 0xb3ffULL              /* causes 0-9, 12, 13, 15 */
#define SI_MASK   ((1ULL << IRQ_SSI) | (1ULL << IRQ_STI) | (1ULL << IRQ_SEI))
#define MIE_W     (SI_MASK | (1ULL << IRQ_MSI) | (1ULL << IRQ_MTI) | (1ULL << IRQ_MEI))
#define STCE      (1ULL << 63)
#define MISA      ((2ULL << 62) | (1 << 0) | (1 << 3) | (1 << 5) | (1 << 8) | (1 << 12) | \
                   (1 << 18) | (1 << 20))      /* A, D, F, I, M, S, U */

void rv_reset(RV *rv)
{
    rv->priv = PRV_M;
    rv->mstatus = MS_UXL | MS_SXL;
    rv->mtimecmp = rv->stimecmp = ~0ULL;
    rv->countdown = 1;
    rv_mode_changed(rv);
}

/* the translation flags and the fetch page follow priv, satp, mstatus */
void rv_mode_changed(RV *rv)
{
    int on = (rv->satp >> 60) == 8;
    rv->dpriv = rv->priv == PRV_M && (rv->mstatus & MS_MPRV) ? (int)((rv->mstatus >> 11) & 3) : rv->priv;
    rv->ixlate = on && rv->priv < PRV_M;
    rv->dxlate = on && rv->dpriv < PRV_M;
    rv->fpage = 1;                       /* no page starts at 1: next fetch is slow */
}

uint64_t rv_mip(RV *rv)
{
    uint64_t sw = rv->mip_sw;
    if (rv->menvcfg & STCE) sw &= ~(1ULL << IRQ_STI);
    return sw | rv->mip_hw;
}

static uint64_t tvec_target(uint64_t tvec, uint64_t cause, int irq)
{
    uint64_t base = tvec & ~3ULL;
    return (tvec & 1) && irq ? base + 4 * cause : base;
}

static void trap(RV *rv, uint64_t cause, uint64_t tval, int irq)
{
    uint64_t bit = 1ULL << cause;
    rv->resv = 0;
    if (rv->priv <= PRV_S && ((irq ? rv->mideleg : rv->medeleg) & bit)) {
        rv->scause = cause | ((uint64_t)irq << 63);
        rv->sepc = rv->pc;
        rv->stval = tval;
        uint64_t s = rv->mstatus & ~(MS_SPP | MS_SPIE | MS_SIE);
        if (rv->priv == PRV_S) s |= MS_SPP;
        if (rv->mstatus & MS_SIE) s |= MS_SPIE;
        rv->mstatus = s;
        rv->priv = PRV_S;
        rv->pc = tvec_target(rv->stvec, cause, irq);
    } else {
        rv->mcause = cause | ((uint64_t)irq << 63);
        rv->mepc = rv->pc;
        rv->mtval = tval;
        uint64_t s = rv->mstatus & ~(MS_MPP | MS_MPIE | MS_MIE);
        s |= (uint64_t)rv->priv << 11;
        if (rv->mstatus & MS_MIE) s |= MS_MPIE;
        rv->mstatus = s;
        rv->priv = PRV_M;
        rv->pc = tvec_target(rv->mtvec, cause, irq);
        if (!irq && !rv_ram(rv, rv->pc, 4)) {
            /* no handler: a bare program died; say where */
            fprintf(stderr, "\n[rv64: exception %llu (tval 0x%llx) at pc 0x%llx, no trap handler]\n",
                    (unsigned long long)cause, (unsigned long long)tval, (unsigned long long)rv->mepc);
            rv_stop(rv, 70);
        }
    }
    rv_mode_changed(rv);
}

void rv_exception(RV *rv, uint64_t cause, uint64_t tval) { trap(rv, cause, tval, 0); }

/* take the highest-priority pending and enabled interrupt, if any */
int rv_check_irq(RV *rv)
{
    uint64_t pend = rv_mip(rv) & rv->mie;
    if (!pend) return 0;
    uint64_t m = pend & ~rv->mideleg, s = pend & rv->mideleg;
    int men = rv->priv < PRV_M || (rv->mstatus & MS_MIE);
    int sen = rv->priv < PRV_S || (rv->priv == PRV_S && (rv->mstatus & MS_SIE));
    static const int order[] = { IRQ_MEI, IRQ_MSI, IRQ_MTI, IRQ_SEI, IRQ_SSI, IRQ_STI };
    uint64_t take = men && m ? m : sen && s ? s : 0;
    if (!take) return 0;
    for (int i = 0; i < 6; i++)
        if (take & (1ULL << order[i])) { trap(rv, (uint64_t)order[i], 0, 1); return 1; }
    return 0;
}

/* counters readable at this privilege (mcounteren, scounteren) */
static int counter_ok(RV *rv, int n)
{
    if (rv->priv == PRV_M) return 1;
    if (!((rv->mcounteren >> n) & 1)) return 0;
    return rv->priv == PRV_S || ((rv->scounteren >> n) & 1);
}

/* mstatus with SD, which is 1 while FS is Dirty */
static uint64_t status(RV *rv)
{
    return (rv->mstatus & MS_FS) == MS_FS ? rv->mstatus | MS_SD : rv->mstatus;
}

/* read CSR n; 0 ok, -1 illegal */
static int csr_read(RV *rv, int n, uint64_t *v)
{
    if ((n >> 8 & 3) > rv->priv) return -1;
    if (n >= 0x001 && n <= 0x003 && !(rv->mstatus & MS_FS)) return -1;   /* FS Off */
    switch (n) {
    case 0x001: *v = rv->fflags; return 0;
    case 0x002: *v = rv->frm; return 0;
    case 0x003: *v = rv->frm << 5 | rv->fflags; return 0;
    case 0xc00: case 0xc02:
        if (!counter_ok(rv, n & 31)) return -1;
        *v = rv->steps - 1 + rv->instret_off; return 0;
    case 0xc01:
        if (!counter_ok(rv, 1)) return -1;
        *v = rv_mtime(); return 0;
    case 0xb00: case 0xb02: *v = rv->steps - 1 + rv->instret_off; return 0;
    case 0x100: *v = status(rv) & (SSTATUS_M | MS_SD); return 0;
    case 0x104: *v = rv->mie & rv->mideleg; return 0;
    case 0x105: *v = rv->stvec; return 0;
    case 0x106: *v = rv->scounteren; return 0;
    case 0x10a: *v = 0; return 0;
    case 0x140: *v = rv->sscratch; return 0;
    case 0x141: *v = rv->sepc; return 0;
    case 0x142: *v = rv->scause; return 0;
    case 0x143: *v = rv->stval; return 0;
    case 0x144: *v = rv_mip(rv) & rv->mideleg; return 0;
    case 0x14d:
        if (rv->priv < PRV_M && (!(rv->menvcfg & STCE) || !(rv->mcounteren & 2))) return -1;
        *v = rv->stimecmp; return 0;
    case 0x180:
        if (rv->priv == PRV_S && (rv->mstatus & MS_TVM)) return -1;
        *v = rv->satp; return 0;
    case 0xf14: *v = (uint64_t)rv->hartid; return 0;                  /* mhartid */
    case 0xf11: case 0xf12: case 0xf13: case 0xf15: *v = 0; return 0;
    case 0x300: *v = status(rv); return 0;
    case 0x301: *v = MISA; return 0;
    case 0x302: *v = rv->medeleg; return 0;
    case 0x303: *v = rv->mideleg; return 0;
    case 0x304: *v = rv->mie; return 0;
    case 0x305: *v = rv->mtvec; return 0;
    case 0x306: *v = rv->mcounteren; return 0;
    case 0x30a: *v = rv->menvcfg; return 0;
    case 0x320: *v = 0; return 0;
    case 0x340: *v = rv->mscratch; return 0;
    case 0x341: *v = rv->mepc; return 0;
    case 0x342: *v = rv->mcause; return 0;
    case 0x343: *v = rv->mtval; return 0;
    case 0x344: *v = rv_mip(rv); return 0;
    case 0x7a0: case 0x7a1: case 0x7a2: case 0x7a3: *v = 0; return 0;   /* no triggers */
    }
    if (n >= 0x3a0 && n <= 0x3af) { if (n & 1) return -1; *v = rv->pmpcfg[n - 0x3a0]; return 0; }
    if (n >= 0x3b0 && n <= 0x3ef) { *v = rv->pmpaddr[n - 0x3b0]; return 0; }
    if ((n >= 0xb03 && n <= 0xb1f) || (n >= 0x323 && n <= 0x33f)) { *v = 0; return 0; }
    if (n >= 0xc03 && n <= 0xc1f) { if (!counter_ok(rv, n & 31)) return -1; *v = 0; return 0; }
    return -1;
}

static uint64_t tvec_w(uint64_t old, uint64_t v) { return (v & 3) >= 2 ? old : v; }

/* write CSR n (already checked readable); 0 ok, -1 illegal */
static int csr_write(RV *rv, int n, uint64_t v)
{
    if ((n >> 10) == 3) return -1;                       /* read-only */
    rv->countdown = 1;                                   /* an interrupt may be due */
    switch (n) {
    case 0x001: rv->fflags = v & 31; rv->mstatus |= MS_FS; return 0;
    case 0x002: rv->frm = v & 7; rv->mstatus |= MS_FS; return 0;
    case 0x003: rv->fflags = v & 31; rv->frm = (v >> 5) & 7; rv->mstatus |= MS_FS; return 0;
    case 0xb00: case 0xb02: rv->instret_off = v - rv->steps; return 0;
    case 0x100: rv->mstatus = (rv->mstatus & ~(SSTATUS_M & ~(3ULL << 32))) | (v & SSTATUS_M & ~(3ULL << 32)); break;
    case 0x104: rv->mie = (rv->mie & ~rv->mideleg) | (v & rv->mideleg); return 0;
    case 0x105: rv->stvec = tvec_w(rv->stvec, v); return 0;
    case 0x106: rv->scounteren = v & 7; return 0;
    case 0x10a: return 0;
    case 0x140: rv->sscratch = v; return 0;
    case 0x141: rv->sepc = v & ~3ULL; return 0;
    case 0x142: rv->scause = v; return 0;
    case 0x143: rv->stval = v; return 0;
    case 0x144: {
        uint64_t m = rv->mideleg & (1ULL << IRQ_SSI);
        rv->mip_sw = (rv->mip_sw & ~m) | (v & m);
        return 0;
    }
    case 0x14d: rv->stimecmp = v; rv_poll(rv); return 0;
    case 0x180: {
        uint64_t mode = v >> 60;
        if (mode != 0 && mode != 8) return 0;            /* unsupported mode: no effect */
        rv->satp = v & ((0xfULL << 60) | (0xffffULL << 44) | ((1ULL << 44) - 1));
        rv_tlb_flush(rv);
        break;
    }
    case 0x300: {
        uint64_t s = (rv->mstatus & ~MSTATUS_W) | (v & MSTATUS_W);
        if (((s >> 11) & 3) == 2) s = (s & ~MS_MPP) | (rv->mstatus & MS_MPP);
        rv->mstatus = s;
        break;
    }
    case 0x301: return 0;
    case 0x302: rv->medeleg = v & MEDELEG_W; return 0;
    case 0x303: rv->mideleg = v & SI_MASK; return 0;
    case 0x304: rv->mie = v & MIE_W; return 0;
    case 0x305: rv->mtvec = tvec_w(rv->mtvec, v); return 0;
    case 0x306: rv->mcounteren = v & 7; return 0;
    case 0x30a: rv->menvcfg = v & STCE; rv_poll(rv); return 0;
    case 0x320: return 0;
    case 0x340: rv->mscratch = v; return 0;
    case 0x341: rv->mepc = v & ~3ULL; return 0;
    case 0x342: rv->mcause = v; return 0;
    case 0x343: rv->mtval = v; return 0;
    case 0x344: {
        uint64_t m = SI_MASK;
        if (rv->menvcfg & STCE) m &= ~(1ULL << IRQ_STI);
        rv->mip_sw = (rv->mip_sw & ~m) | (v & m);
        return 0;
    }
    default:
        if (n >= 0x3a0 && n <= 0x3af) { rv->pmpcfg[n - 0x3a0] = v; return 0; }
        if (n >= 0x3b0 && n <= 0x3ef) { rv->pmpaddr[n - 0x3b0] = v & ((1ULL << 54) - 1); return 0; }
        return 0;                                        /* counters, events, triggers: ignored */
    }
    rv_mode_changed(rv);
    return 0;
}

int rv_csr(RV *rv, uint32_t insn)
{
    int n = (int)(insn >> 20), rd = (insn >> 7) & 31, rs1 = (insn >> 15) & 31, f3 = (insn >> 12) & 7;
    uint64_t src = f3 & 4 ? (uint64_t)rs1 : rv->x[rs1], old = 0;
    int wr = (f3 & 3) == 1 || rs1 != 0;                  /* CSRRW always writes */
    if ((f3 & 3) == 1 && rd == 0) {                      /* CSRRW without a read */
        if ((n >> 8 & 3) > rv->priv || csr_read(rv, n, &old)) goto illegal;
    } else if (csr_read(rv, n, &old)) goto illegal;
    if (wr) {
        /* CSRRS/CSRRC on mip and sip modify the software-writable bits:
         * the value read for the change leaves out what the devices
         * drive (mip_hw), as the privileged spec has it for SEIP. Read
         * whole, a device's SEIP pending at that moment would be
         * latched into mip_sw for good (the firmware sets SSIP with
         * CSRS on every IPI) and hart 0 would take that interrupt
         * forever, its device long acknowledged. */
        uint64_t base = (n == 0x344 || n == 0x144) && (f3 & 3) != 1 ? rv->mip_sw : old;
        uint64_t v = (f3 & 3) == 1 ? src : (f3 & 3) == 2 ? base | src : base & ~src;
        if (csr_write(rv, n, v)) goto illegal;
    }
    if (rd) rv->x[rd] = old;
    return 0;
illegal:
    rv_exception(rv, EXC_ILLEGAL, insn);
    return -1;
}

/* SYSTEM with funct3 0; sets pc itself */
int rv_system(RV *rv, uint32_t insn)
{
    int rd = (insn >> 7) & 31, rs1 = (insn >> 15) & 31;
    if (insn == 0x00000073) {                            /* ECALL */
        if (rv->priv == PRV_M && rv->hostcalls) { rv_hostcall(rv); rv->pc += 4; return 0; }
        rv_exception(rv, rv->priv == PRV_U ? EXC_ECALL_U : rv->priv == PRV_S ? EXC_ECALL_S : EXC_ECALL_M, 0);
        return -1;
    }
    if (insn == 0x00100073) { rv_exception(rv, EXC_BREAK, rv->pc); return -1; }   /* EBREAK */
    if (insn == 0x30200073 && rv->priv == PRV_M) {       /* MRET */
        uint64_t s = rv->mstatus;
        int to = (int)((s >> 11) & 3);
        s = (s & ~(MS_MIE | MS_MPP)) | MS_MPIE | (s & MS_MPIE ? MS_MIE : 0);
        if (to != PRV_M) s &= ~MS_MPRV;
        rv->mstatus = s;
        rv->priv = to;
        rv->pc = rv->mepc;
        rv->resv = 0;
        rv->countdown = 1;
        rv_mode_changed(rv);
        return 0;
    }
    if (insn == 0x10200073 && (rv->priv == PRV_M || (rv->priv == PRV_S && !(rv->mstatus & MS_TSR)))) {
        uint64_t s = rv->mstatus;                        /* SRET */
        int to = s & MS_SPP ? PRV_S : PRV_U;
        s = (s & ~(MS_SIE | MS_SPP | MS_MPRV)) | MS_SPIE | (s & MS_SPIE ? MS_SIE : 0);
        rv->mstatus = s;
        rv->priv = to;
        rv->pc = rv->sepc;
        rv->resv = 0;
        rv->countdown = 1;
        rv_mode_changed(rv);
        return 0;
    }
    if (insn == 0x10500073) {                            /* WFI */
        if (rv->priv == PRV_U || (rv->priv == PRV_S && (rv->mstatus & MS_TW))) goto illegal;
        rv->pc += 4;
        rv_wfi(rv);
        return 0;
    }
    if ((insn >> 25) == 0x09 && rd == 0) {               /* SFENCE.VMA */
        if (rv->priv == PRV_U || (rv->priv == PRV_S && (rv->mstatus & MS_TVM))) goto illegal;
        rv_tlb_flush(rv);
        rv->pc += 4;
        return 0;
    }
    (void)rs1;
illegal:
    rv_exception(rv, EXC_ILLEGAL, insn);
    return -1;
}
