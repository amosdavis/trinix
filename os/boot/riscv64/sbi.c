/* sbi.c - the resident part of riscv64's firmware: the SBI calls the
 * kernel makes (ECALL from S mode) and the CLINT's software interrupt,
 * as OpenSBI answers them on a board (the RISC-V SBI specification,
 * v2.0), so that the kernel needs no change to run there:
 *
 *   base (0x10)        spec and implementation versions, probe_extension
 *   HSM  ("HSM")       hart_start, hart_get_status
 *   IPI  ("sPI")       send_ipi
 *
 * An IPI is the target hart's msip in the CLINT: its M-mode software
 * interrupt comes here, which clears msip and makes the supervisor
 * software interrupt (mip.SSIP) pending, the kernel's IPI. A hart the
 * kernel has not started yet waits in fw_park, woken by the same msip.
 * Everything here runs in M mode on the hart's own trap stack
 * (start.tas), one trap at a time per hart; the harts share only the
 * HSM table, written before the msip that wakes the hart it is for. */
#include <sys/boot.h>

#define MAXHARTS     8                 /* start.tas's trap stacks */
#define REG(k)       (*(volatile long *)(0x10000000L + 8 * (k)))
#define R_CON_OUT    1
#define R_NHARTS     53
#define R_POWER      90
#define MSIP(h)      (*(volatile int *)(0x02000000L + 4 * (h)))

/* SBI: extension ids, error codes */
#define EXT_BASE     0x10
#define EXT_HSM      0x48534D
#define EXT_IPI      0x735049
#define SBI_OK                 0
#define SBI_ERR_NOT_SUPPORTED  (-2)
#define SBI_ERR_INVALID_PARAM  (-3)
#define SBI_ERR_ALREADY_AVAILABLE (-6)
/* HSM hart states */
#define HSM_STARTED       0
#define HSM_STOPPED       1
#define HSM_START_PENDING 2

#define FW_IMPL_ID   0x7472            /* "tr": trinix's firmware (not a registered SBI implementation id) */
#define FW_IMPL_VER  100

void enter_s(long hart, long entry, long arg);   /* start.tas */
void fw_wfi(void);
void fw_fence(void);
void fw_set_ssip(void);

static volatile long hsm_state[MAXHARTS], hsm_addr[MAXHARTS], hsm_arg[MAXHARTS];
static long nharts;

static void say(char *s) { while (*s) REG(R_CON_OUT) = *s++; }

static void sayhex(long v)
{
    char b[17];
    for (int i = 15; i >= 0; i--) {
        int d = (int)(v & 15);
        b[i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v = (long)((unsigned long)v >> 4);
    }
    b[16] = 0;
    say(b);
}

/* hart 0, before the kernel: every other hart is stopped, waiting */
void sbi_init(void)
{
    nharts = REG(R_NHARTS);
    if (nharts > MAXHARTS) nharts = MAXHARTS;
    if (nharts < 1) nharts = 1;
    hsm_state[0] = HSM_STARTED;
    for (long h = 1; h < MAXHARTS; h++) hsm_state[h] = HSM_STOPPED;
    fw_fence();
}

/* a hart other than 0, from reset: wait until hart_start names it, then
 * enter the kernel at the address it gave. MIE is off, so the msip that
 * ends the WFI is not taken as a trap. */
void fw_park(long hart)
{
    while (hart >= MAXHARTS || hsm_state[hart] != HSM_START_PENDING) {
        fw_wfi();
        fw_fence();
    }
    fw_fence();                    /* the state seen, then addr and arg: not older ones */
    MSIP(hart) = 0;
    long addr = hsm_addr[hart], arg = hsm_arg[hart];
    hsm_state[hart] = HSM_STARTED;
    fw_fence();
    enter_s(hart, addr, arg);
}

static long hsm_call(long fid, long *f)
{
    long h = f[10];
    if (fid == 0) {                                 /* hart_start(hartid, start_addr, opaque) */
        if (h < 0 || h >= nharts) return SBI_ERR_INVALID_PARAM;
        if (hsm_state[h] != HSM_STOPPED) return SBI_ERR_ALREADY_AVAILABLE;
        hsm_addr[h] = f[11];
        hsm_arg[h] = f[12];
        fw_fence();
        hsm_state[h] = HSM_START_PENDING;
        fw_fence();
        MSIP(h) = 1;                                /* wakes it in fw_park */
        return SBI_OK;
    }
    if (fid == 2) {                                 /* hart_get_status(hartid) */
        if (h < 0 || h >= nharts) return SBI_ERR_INVALID_PARAM;
        f[11] = hsm_state[h];
        return SBI_OK;
    }
    return SBI_ERR_NOT_SUPPORTED;                   /* hart_stop, hart_suspend */
}

/* send_ipi(hart_mask, hart_mask_base): base -1 means every hart */
static long ipi_call(long *f)
{
    long mask = f[10], base = f[11];
    fw_fence();                                     /* what the sender wrote, before the IPI */
    if (base == -1) {
        for (long h = 0; h < nharts; h++) MSIP(h) = 1;
        return SBI_OK;
    }
    if (base < 0 || base >= nharts) return SBI_ERR_INVALID_PARAM;
    for (long i = 0; i < 64 && base + i < nharts; i++) {
        if ((mask >> i) & 1) MSIP(base + i) = 1;
    }
    return SBI_OK;
}

static long base_call(long fid, long *f)
{
    switch (fid) {
    case 0: f[11] = 2L << 24; return SBI_OK;                   /* spec version 2.0 */
    case 1: f[11] = FW_IMPL_ID; return SBI_OK;
    case 2: f[11] = FW_IMPL_VER; return SBI_OK;
    case 3: {                                                  /* probe_extension */
        long e = f[10];
        f[11] = e == EXT_BASE || e == EXT_HSM || e == EXT_IPI;
        return SBI_OK;
    }
    case 4: case 5: case 6: f[11] = 0; return SBI_OK;          /* mvendorid, marchid, mimpid */
    }
    return SBI_ERR_NOT_SUPPORTED;
}

/* every trap into M mode (start.tas): 1 when mepc is to move past an
 * ECALL. f is the trapped registers by number; a7 the extension, a6
 * the function, a0..a5 the arguments; the error goes back in a0, the
 * value in a1. */
long fw_trap(long *f, long cause, long hart)
{
    if (cause < 0) {                                         /* an interrupt: the low bits name it */
        if ((cause & 63) == 3) {                                      /* machine software: an IPI */
            MSIP(hart) = 0;
            fw_fence();
            fw_set_ssip();                                   /* the kernel's supervisor software interrupt */
            return 0;
        }
    } else if (cause == 9) {                                 /* ECALL from S: an SBI call */
        long ext = f[17], fid = f[16], err;
        if (ext == EXT_BASE) err = base_call(fid, f);
        else if (ext == EXT_HSM) err = hsm_call(fid, f);
        else if (ext == EXT_IPI && fid == 0) err = ipi_call(f);
        else err = SBI_ERR_NOT_SUPPORTED;
        f[10] = err;
        return 1;
    }
    say("\r\nfirmware: unexpected trap in M mode, mcause ");
    sayhex(cause);
    say(" hart ");
    sayhex(hart);
    say("\r\n");
    REG(R_POWER) = 97;
    for (;;) ;
}
