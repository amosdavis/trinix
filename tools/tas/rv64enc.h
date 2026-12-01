/* rv64enc.h - riscv64 instruction fields, shared by tas (tas_rv64.c) and
 * tld (tld_rv64.c): where each format keeps its immediate (the RISC-V
 * ISA manual, volume I, "Base instruction formats" and "Immediate
 * encoding variants"), and the relocation kinds of TOB8
 * (docs/TOOLCHAIN-RV64.md §3.7).
 *
 * An instruction word is below 2^32, so a host long holds it on every
 * host, a trivm-hosted one included. Fields are put in and taken out by
 * multiplication, division and remainder only (the trc subset): no bit
 * operators, no unsigned arithmetic.
 */
#ifndef RV64ENC_H
#define RV64ENC_H

/* TOB8's relocation kinds on riscv64 */
enum { RV_ABS64 = 1, RV_ABS32, RV_CALL, RV_HI20, RV_LO12_I, RV_LO12_S, RV_BRANCH, RV_JAL };

#define RV_P7  128L
#define RV_P12 4096L
#define RV_P20 1048576L
#define RV_P25 33554432L
#define RV_P32 4294967296L

/* x mod m in 0..m-1 */
static long rv_mod(long x, long m)
{
    x = x % m;
    return x < 0 ? x + m : x;
}

/* floor(x / m) */
static long rv_fdiv(long x, long m)
{
    long q = x / m;
    if (q * m > x) q--;
    return q;
}

/* bits pos..pos+n-1 of a word (0 <= w < 2^32) */
static long rv_bits(long w, long pos, long n)
{
    long p = 1, q = 1;
    while (pos-- > 0) p = p * 2;
    while (n-- > 0) q = q * 2;
    return w / p % q;
}

/* the word with bits pos..pos+n-1 replaced by v (0 <= v < 2^n) */
static long rv_setbits(long w, long pos, long n, long v)
{
    long p = 1, q = 1;
    while (pos-- > 0) p = p * 2;
    while (n-- > 0) q = q * 2;
    return w - w / p % q * p + v * p;
}

/* a PC-relative value split for an auipc pair: hi20 is what auipc
 * adds (times 4096), lo12 what the instruction after it adds */
static long rv_hi20(long v) { return rv_fdiv(v + 2048, RV_P12); }
static long rv_lo12(long v) { return v - rv_hi20(v) * RV_P12; }

/* the immediate of each format, put into a word (imm already in range) */
static long rv_set_i(long w, long imm) { return rv_setbits(w, 20, 12, rv_mod(imm, RV_P12)); }

static long rv_set_s(long w, long imm)
{
    long u = rv_mod(imm, RV_P12);
    return rv_setbits(rv_setbits(w, 7, 5, u % 32), 25, 7, u / 32);
}

static long rv_set_b(long w, long imm)
{
    long u = rv_mod(imm, 8192);
    w = rv_setbits(w, 31, 1, u / 4096);
    w = rv_setbits(w, 7, 1, u / 2048 % 2);
    w = rv_setbits(w, 25, 6, u / 32 % 64);
    return rv_setbits(w, 8, 4, u / 2 % 16);
}

static long rv_set_u(long w, long imm20) { return rv_setbits(w, 12, 20, rv_mod(imm20, RV_P20)); }

static long rv_set_j(long w, long imm)
{
    long u = rv_mod(imm, 2 * RV_P20);
    w = rv_setbits(w, 31, 1, u / RV_P20);
    w = rv_setbits(w, 21, 10, u / 2 % 1024);
    w = rv_setbits(w, 20, 1, u / 2048 % 2);
    return rv_setbits(w, 12, 8, u / 4096 % 256);
}

static int rv_fits(long v, long lo, long hi) { return v >= lo && v <= hi; }
#endif
