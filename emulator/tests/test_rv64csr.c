/* test_rv64csr.c - the RV64 core's CSR instructions on mip: CSRRS and
 * CSRRC change the software-writable bits and leave a device's SEIP
 * line out, so an IPI that sets SSIP while a device interrupt is
 * pending does not make that interrupt pending for good (the riscv64
 * 4-hart interrupt storm). Built with the emulator's sources. */
#include <stdio.h>
#include <string.h>
#include "rv64.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL %s\n", what); fails++; } } while (0)

/* csrrs x0, CSR, rs1 / csrrc x0, CSR, rs1 */
static uint32_t csr_insn(int csr, int f3, int rs1) { return (uint32_t)csr << 20 | rs1 << 15 | f3 << 12 | 0x73; }

int main(void)
{
    static RV rv;
    memset(&rv, 0, sizeof rv);
    rv.priv = PRV_M;
    rv.x[5] = 1ULL << IRQ_SSI;                         /* t0 = SSIP */
    rv.mip_hw = 1ULL << IRQ_SEI;                       /* a device's interrupt is pending */
    CHECK(rv_csr(&rv, csr_insn(0x344, 2, 5)) == 0, "csrs mip");
    CHECK(rv.mip_sw == 1ULL << IRQ_SSI, "csrs mip sets SSIP only, not the device's SEIP");
    rv.mip_hw = 0;                                     /* the device acknowledged */
    CHECK(!(rv_mip(&rv) & (1ULL << IRQ_SEI)), "SEIP goes with the device");
    rv.mip_hw = 1ULL << IRQ_SEI;
    CHECK(rv_csr(&rv, csr_insn(0x344, 3, 5)) == 0, "csrc mip");
    CHECK(rv.mip_sw == 0, "csrc mip clears SSIP and leaves no SEIP");
    rv.x[6] = 1ULL << IRQ_SEI;                         /* software may still raise SEIP itself */
    rv.mip_hw = 0;
    CHECK(rv_csr(&rv, csr_insn(0x344, 2, 6)) == 0 && (rv.mip_sw & (1ULL << IRQ_SEI)), "csrs mip, SEIP by software");
    printf(fails ? "test_rv64csr: %d failed\n" : "test_rv64csr: ok\n", fails);
    return fails != 0;
}
