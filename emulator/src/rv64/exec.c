/* exec.c - the RV64 interpreter: fetch, decode and execute RV64I, M, A
 * and Zifencei; F and D are in fpu.c, Zicsr and the system
 * instructions in csr.c. No
 * decode cache, so self-modifying code needs nothing (FENCE.I is a
 * no-op). Every instruction that raises an exception leaves pc to
 * rv_exception and skips the update of pc. */
#include "rv64.h"

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the RV64 core assumes a little-endian host"
#endif

#define RD  ((insn >> 7) & 31)
#define RS1 ((insn >> 15) & 31)
#define RS2 ((insn >> 20) & 31)
#define F3  ((insn >> 12) & 7)
#define F7  (insn >> 25)
#define IMM_I ((int64_t)(int32_t)insn >> 20)
#define IMM_S (((int64_t)(int32_t)(insn & 0xfe000000) >> 20) | ((insn >> 7) & 31))
#define IMM_U ((int64_t)(int32_t)(insn & 0xfffff000))

static inline int64_t imm_b(uint32_t insn)
{
    return ((int64_t)(int32_t)(insn & 0x80000000) >> 19) | ((insn & 0x80) << 4) |
           ((insn >> 20) & 0x7e0) | ((insn >> 7) & 0x1e);
}

static inline int64_t imm_j(uint32_t insn)
{
    return ((int64_t)(int32_t)(insn & 0x80000000) >> 11) | (insn & 0xff000) |
           ((insn >> 9) & 0x800) | ((insn >> 20) & 0x7fe);
}

static inline int64_t sext32(uint64_t v) { return (int64_t)(int32_t)v; }

/* M extension */
static uint64_t muldiv(uint32_t f3, uint64_t a, uint64_t b)
{
    int64_t sa = (int64_t)a, sb = (int64_t)b;
    switch (f3) {
    case 0: return a * b;
    case 1: return (uint64_t)(((__int128)sa * sb) >> 64);
    case 2: return (uint64_t)(((__int128)sa * (unsigned __int128)b) >> 64);
    case 3: return (uint64_t)(((unsigned __int128)a * b) >> 64);
    case 4: return b == 0 ? ~0ULL : (sa == INT64_MIN && sb == -1) ? a : (uint64_t)(sa / sb);
    case 5: return b == 0 ? ~0ULL : a / b;
    case 6: return b == 0 ? a : (sa == INT64_MIN && sb == -1) ? 0 : (uint64_t)(sa % sb);
    default: return b == 0 ? a : a % b;
    }
}

static uint64_t muldivw(uint32_t f3, uint64_t a64, uint64_t b64)
{
    int32_t a = (int32_t)a64, b = (int32_t)b64;
    uint32_t ua = (uint32_t)a64, ub = (uint32_t)b64;
    switch (f3) {
    case 0: return (uint64_t)sext32((uint64_t)(ua * ub));
    case 4: return (uint64_t)sext32(b == 0 ? ~0U : (a == INT32_MIN && b == -1) ? ua : (uint32_t)(a / b));
    case 5: return (uint64_t)sext32(ub == 0 ? ~0U : ua / ub);
    case 6: return (uint64_t)sext32(b == 0 ? ua : (a == INT32_MIN && b == -1) ? 0 : (uint32_t)(a % b));
    case 7: return (uint64_t)sext32(ub == 0 ? ua : ua % ub);
    }
    return 0;
}

/* A extension: LR, SC and the AMOs; 0 ok, -1 trapped, 1 illegal.
 * Harts are host threads, so these are host atomics on the word in
 * RAM: an AMO is one atomic operation, and SC stores only if the word
 * still holds what LR read (a compare-and-swap; a value written back in
 * between is not noticed, which locks and counters do not mind). */
static uint64_t amo_op(uint32_t op, uint64_t old, uint64_t src, int size)
{
    if (size == 4) { old = (uint64_t)sext32(old); src = (uint64_t)sext32(src); }
    switch (op) {
    case 0x10: return (int64_t)old < (int64_t)src ? old : src;          /* MIN */
    case 0x14: return (int64_t)old > (int64_t)src ? old : src;          /* MAX */
    case 0x18: return old < src ? old : src;                            /* MINU */
    default:   return old > src ? old : src;                            /* MAXU (0x1c) */
    }
}

static int amo(RV *rv, uint32_t insn)
{
    int size = F3 == 2 ? 4 : F3 == 3 ? 8 : 0;
    uint32_t op = insn >> 27;
    if (!size) return 1;
    uint64_t a = rv->x[RS1], old = 0, src = rv->x[RS2];
    uint8_t *p;
    if (op != 0 && op != 1 && op != 2 && op != 3 && op != 4 && op != 8 && op != 0xc &&
        op != 0x10 && op != 0x14 && op != 0x18 && op != 0x1c) return 1;
    if (op == 2) {                                   /* LR */
        if (RS2) return 1;
        if (rv_amo_addr(rv, a, -size, &p)) return -1;
        old = size == 4 ? __atomic_load_n((uint32_t *)p, __ATOMIC_SEQ_CST)
                        : __atomic_load_n((uint64_t *)p, __ATOMIC_SEQ_CST);
        rv->resv = a + 1;
        rv->resv_val = old;
    } else if (op == 3) {                            /* SC */
        if (rv_amo_addr(rv, a, size, &p)) return -1;
        int ok = 0;
        if (rv->resv == a + 1) {
            if (size == 4) {
                uint32_t e = (uint32_t)rv->resv_val;
                ok = __atomic_compare_exchange_n((uint32_t *)p, &e, (uint32_t)src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            } else {
                uint64_t e = rv->resv_val;
                ok = __atomic_compare_exchange_n((uint64_t *)p, &e, src, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            }
        }
        rv->resv = 0;
        if (RD) rv->x[RD] = !ok;
        return 0;
    } else {
        if (rv_amo_addr(rv, a, size, &p)) return -1;
        if (size == 4) {
            uint32_t *w = (uint32_t *)p, s32 = (uint32_t)src, o;
            switch (op) {
            case 0x00: o = __atomic_fetch_add(w, s32, __ATOMIC_SEQ_CST); break;
            case 0x01: o = __atomic_exchange_n(w, s32, __ATOMIC_SEQ_CST); break;
            case 0x04: o = __atomic_fetch_xor(w, s32, __ATOMIC_SEQ_CST); break;
            case 0x08: o = __atomic_fetch_or(w, s32, __ATOMIC_SEQ_CST); break;
            case 0x0c: o = __atomic_fetch_and(w, s32, __ATOMIC_SEQ_CST); break;
            default:
                o = __atomic_load_n(w, __ATOMIC_SEQ_CST);
                while (!__atomic_compare_exchange_n(w, &o, (uint32_t)amo_op(op, o, src, 4), 0,
                                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) ;
            }
            old = o;
        } else {
            uint64_t *w = (uint64_t *)p;
            switch (op) {
            case 0x00: old = __atomic_fetch_add(w, src, __ATOMIC_SEQ_CST); break;
            case 0x01: old = __atomic_exchange_n(w, src, __ATOMIC_SEQ_CST); break;
            case 0x04: old = __atomic_fetch_xor(w, src, __ATOMIC_SEQ_CST); break;
            case 0x08: old = __atomic_fetch_or(w, src, __ATOMIC_SEQ_CST); break;
            case 0x0c: old = __atomic_fetch_and(w, src, __ATOMIC_SEQ_CST); break;
            default:
                old = __atomic_load_n(w, __ATOMIC_SEQ_CST);
                while (!__atomic_compare_exchange_n(w, &old, amo_op(op, old, src, 8), 0,
                                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) ;
            }
        }
    }
    if (size == 4) old = (uint64_t)sext32(old);
    if (RD) rv->x[RD] = old;
    return 0;
}

/* one instruction; returns with rv->pc updated or a trap taken */
static inline void step(RV *rv)
{
    uint32_t insn;
    uint64_t pc = rv->pc, npc = pc + 4, *x = rv->x, v;
    if ((pc & ~4095ULL) == rv->fpage) memcpy(&insn, rv->fhost + (pc & 4095), 4);
    else if (rv_fetch_slow(rv, &insn)) return;
    if (rv->trace) fprintf(stderr, "[%d] %08llx: %08x\n", rv->priv, (unsigned long long)pc, insn);
    rv->steps++;
    switch (insn & 0x7f) {
    case 0x37: if (RD) x[RD] = (uint64_t)IMM_U; break;                 /* LUI */
    case 0x17: if (RD) x[RD] = pc + (uint64_t)IMM_U; break;            /* AUIPC */
    case 0x6f: {                                                       /* JAL */
        uint64_t t = pc + (uint64_t)imm_j(insn);
        if (t & 3) { rv_exception(rv, EXC_IMISALIGN, t); return; }
        if (RD) x[RD] = npc;
        npc = t;
        break;
    }
    case 0x67: {                                                       /* JALR */
        uint64_t t = (x[RS1] + (uint64_t)IMM_I) & ~1ULL;
        if (F3) goto illegal;
        if (t & 3) { rv_exception(rv, EXC_IMISALIGN, t); return; }
        if (RD) x[RD] = npc;
        npc = t;
        break;
    }
    case 0x63: {                                                       /* branches */
        uint64_t a = x[RS1], b = x[RS2];
        int take;
        switch (F3) {
        case 0: take = a == b; break;
        case 1: take = a != b; break;
        case 4: take = (int64_t)a < (int64_t)b; break;
        case 5: take = (int64_t)a >= (int64_t)b; break;
        case 6: take = a < b; break;
        case 7: take = a >= b; break;
        default: goto illegal;
        }
        if (take) {
            uint64_t t = pc + (uint64_t)imm_b(insn);
            if (t & 3) { rv_exception(rv, EXC_IMISALIGN, t); return; }
            npc = t;
        }
        break;
    }
    case 0x03: {                                                       /* loads */
        uint64_t a = x[RS1] + (uint64_t)IMM_I;
        static const int8_t sz[8] = { 1, 2, 4, 8, 1, 2, 4, 0 };
        int n = sz[F3];
        if (!n) goto illegal;
        if (rv_load(rv, a, n, &v)) return;
        switch (F3) {
        case 0: v = (uint64_t)(int64_t)(int8_t)v; break;
        case 1: v = (uint64_t)(int64_t)(int16_t)v; break;
        case 2: v = (uint64_t)sext32(v); break;
        }
        if (RD) x[RD] = v;
        break;
    }
    case 0x23: {                                                       /* stores */
        if (F3 > 3) goto illegal;
        if (rv_store(rv, x[RS1] + (uint64_t)IMM_S, 1 << F3, x[RS2])) return;
        break;
    }
    case 0x13: {                                                       /* OP-IMM */
        uint64_t a = x[RS1], i = (uint64_t)IMM_I;
        unsigned sh = (insn >> 20) & 63;
        switch (F3) {
        case 0: v = a + i; break;
        case 1: if (insn >> 26) goto illegal; v = a << sh; break;
        case 2: v = (int64_t)a < (int64_t)i; break;
        case 3: v = a < i; break;
        case 4: v = a ^ i; break;
        case 5:
            if ((insn >> 26) == 0) v = a >> sh;
            else if ((insn >> 26) == 0x10) v = (uint64_t)((int64_t)a >> sh);
            else goto illegal;
            break;
        case 6: v = a | i; break;
        default: v = a & i; break;
        }
        if (RD) x[RD] = v;
        break;
    }
    case 0x1b: {                                                       /* OP-IMM-32 */
        uint32_t a = (uint32_t)x[RS1];
        unsigned sh = (insn >> 20) & 31;
        switch (F3) {
        case 0: v = (uint64_t)sext32(a + (uint32_t)IMM_I); break;
        case 1: if (F7) goto illegal; v = (uint64_t)sext32(a << sh); break;
        case 5:
            if (F7 == 0) v = (uint64_t)sext32(a >> sh);
            else if (F7 == 0x20) v = (uint64_t)(int64_t)((int32_t)a >> sh);
            else goto illegal;
            break;
        default: goto illegal;
        }
        if (RD) x[RD] = v;
        break;
    }
    case 0x33: {                                                       /* OP */
        uint64_t a = x[RS1], b = x[RS2];
        if (F7 == 1) v = muldiv(F3, a, b);
        else if (F7 == 0) {
            switch (F3) {
            case 0: v = a + b; break;
            case 1: v = a << (b & 63); break;
            case 2: v = (int64_t)a < (int64_t)b; break;
            case 3: v = a < b; break;
            case 4: v = a ^ b; break;
            case 5: v = a >> (b & 63); break;
            case 6: v = a | b; break;
            default: v = a & b; break;
            }
        } else if (F7 == 0x20 && F3 == 0) v = a - b;
        else if (F7 == 0x20 && F3 == 5) v = (uint64_t)((int64_t)a >> (b & 63));
        else goto illegal;
        if (RD) x[RD] = v;
        break;
    }
    case 0x3b: {                                                       /* OP-32 */
        uint64_t a = x[RS1], b = x[RS2];
        uint32_t a32 = (uint32_t)a;
        if (F7 == 1) {
            if (F3 >= 1 && F3 <= 3) goto illegal;
            v = muldivw(F3, a, b);
        } else if (F7 == 0 && F3 == 0) v = (uint64_t)sext32(a32 + (uint32_t)b);
        else if (F7 == 0x20 && F3 == 0) v = (uint64_t)sext32(a32 - (uint32_t)b);
        else if (F7 == 0 && F3 == 1) v = (uint64_t)sext32(a32 << (b & 31));
        else if (F7 == 0 && F3 == 5) v = (uint64_t)sext32(a32 >> (b & 31));
        else if (F7 == 0x20 && F3 == 5) v = (uint64_t)(int64_t)((int32_t)a32 >> (b & 31));
        else goto illegal;
        if (RD) x[RD] = v;
        break;
    }
    case 0x2f: {                                                       /* AMO */
        int r = amo(rv, insn);
        if (r < 0) return;
        if (r) goto illegal;
        break;
    }
    case 0x07: case 0x27: case 0x43: case 0x47: case 0x4b: case 0x4f: case 0x53: {
        int r = rv_fp(rv, insn);                                       /* F, D */
        if (r < 0) return;
        if (r) goto illegal;
        break;
    }
    case 0x0f:                                                         /* FENCE, FENCE.I */
        if (F3 > 1) goto illegal;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);                       /* the other harts are host threads */
        break;
    case 0x73:                                                         /* SYSTEM */
        if (F3 == 0) { rv_system(rv, insn); return; }                  /* sets pc itself */
        if (F3 == 4) goto illegal;
        if (rv_csr(rv, insn)) return;
        break;
    default:
        goto illegal;
    }
    rv->pc = npc;
    return;
illegal:
    rv_exception(rv, EXC_ILLEGAL, insn);
}

void rv_run(RV *rv)
{
    while (rv_running(rv)) {
        if (--rv->countdown <= 0) {
            rv->countdown = 1024;
            rv_poll(rv);
            if (!rv_running(rv)) break;
            rv_check_irq(rv);
        }
        step(rv);
    }
}
