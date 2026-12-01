/* fphost.c - FADD, FSUB, FMUL, FDIV, FSQRT and the fused multiply-adds
 * on the host's IEEE unit, in the rounding mode of the instruction,
 * with the host's exception flags. The Makefile builds this file with
 * -ffp-contract=off -frounding-math, the operands and results are
 * volatile so each operation runs once, as written, between the mode
 * switch and the flag test. fpround.c takes over where the host would
 * differ from RISC-V: RMM (no host mode) and results at or below the
 * smallest normal (RISC-V detects tininess after rounding; arm64, for
 * one, detects it before). NaN results become the canonical NaN. */
#ifdef __clang__
#pragma STDC FENV_ACCESS ON
#endif
#include <fenv.h>
#include <float.h>
#include <math.h>
#include "fpu.h"

/* x87 arithmetic would round twice; the host must compute in the type */
_Static_assert(FLT_EVAL_METHOD == 0, "the RV64 FPU needs FLT_EVAL_METHOD 0 (SSE2, not x87)");

static const int host_rm[4] = { FE_TONEAREST, FE_TOWARDZERO, FE_DOWNWARD, FE_UPWARD };

static unsigned host_flags(void)
{
    int e = fetestexcept(FE_ALL_EXCEPT);
    return (e & FE_INEXACT ? FL_NX : 0) | (e & FE_UNDERFLOW ? FL_UF : 0) |
           (e & FE_OVERFLOW ? FL_OF : 0) | (e & FE_DIVBYZERO ? FL_DZ : 0) |
           (e & FE_INVALID ? FL_NV : 0);
}

static uint64_t host_s(int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl)
{
    union { uint32_t u; float f; } ua = { (uint32_t)a }, ub = { (uint32_t)b }, uc = { (uint32_t)c }, ur;
    volatile float x = ua.f, y = ub.f, z = uc.f, r = 0;
    fesetround(host_rm[rm]);
    feclearexcept(FE_ALL_EXCEPT);
    switch (op) {
    case FOP_ADD:  r = x + y; break;
    case FOP_SUB:  r = x - y; break;
    case FOP_MUL:  r = x * y; break;
    case FOP_DIV:  r = x / y; break;
    case FOP_SQRT: r = sqrtf(x); break;
    default:       r = fmaf(x, y, z); break;
    }
    *fl = host_flags();
    fesetround(FE_TONEAREST);
    ur.f = r;
    return ur.u;
}

static uint64_t host_d(int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl)
{
    union { uint64_t u; double d; } ua = { a }, ub = { b }, uc = { c }, ur;
    volatile double x = ua.d, y = ub.d, z = uc.d, r = 0;
    fesetround(host_rm[rm]);
    feclearexcept(FE_ALL_EXCEPT);
    switch (op) {
    case FOP_ADD:  r = x + y; break;
    case FOP_SUB:  r = x - y; break;
    case FOP_MUL:  r = x * y; break;
    case FOP_DIV:  r = x / y; break;
    case FOP_SQRT: r = sqrt(x); break;
    default:       r = fma(x, y, z); break;
    }
    *fl = host_flags();
    fesetround(FE_TONEAREST);
    ur.d = r;
    return ur.u;
}

/* one operation; flags accrue in *fl */
uint64_t fp_arith(int fmt, int op, uint64_t a, uint64_t b, uint64_t c, int rm, unsigned *fl)
{
    unsigned f;
    uint64_t r;
    if (op == FOP_FMA) {                     /* inf * 0 is invalid even with a quiet NaN addend */
        uint64_t ma = fp_mag(fmt, a), mb = fp_mag(fmt, b), inf = fpf[fmt].inf;
        if ((ma == inf && mb == 0) || (ma == 0 && mb == inf)) {
            *fl |= FL_NV;
            return fpf[fmt].nan;
        }
    }
    int hrm = rm == RM_RMM ? RM_RNE : rm;
    r = fmt == FMT_S ? host_s(op, a, b, c, hrm, &f) : host_d(op, a, b, c, hrm, &f);
    if (fp_isnan(fmt, r)) r = fpf[fmt].nan;
    /* inexact results that may round differently or flag UF differently:
     * the exact integer path decides (sqrt never ties and is never tiny) */
    else if ((f & FL_NX) && op != FOP_SQRT && (rm == RM_RMM || fp_mag(fmt, r) <= fpf[fmt].minnorm)) {
        f = 0;
        r = fp_soft(fmt, op, a, b, c, rm, &f);
    }
    *fl |= f;
    return r;
}
