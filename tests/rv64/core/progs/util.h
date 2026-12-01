/* util.h - for the rv64 suite's programs: device addresses
 * (docs/ISA-RV64.md "Devices") and console routines that work in M and
 * S mode (through the device window, so the console must be mapped
 * when paging is on). */
#define DEV(k)      (0x10000000 + 8 * (k))
#define CON_OUT     DEV(1)
#define CON_STAT    DEV(2)
#define CON_IN      DEV(3)
#define BLK_CMD     DEV(10)
#define BLK_SECT    DEV(11)
#define BLK_BUF     DEV(12)
#define BLK_STAT    DEV(13)
#define BLK_SIZE    DEV(14)
#define IPEND       DEV(21)
#define IACK        DEV(22)
#define MEMSZ       DEV(30)
#define NHARTS      DEV(53)
#define ENTROPY     DEV(68)
#define POWER       DEV(90)
#define MSIP        0x02000000
#define MTIMECMP    0x02004000
#define MTIME       0x0200bff8

/* puts(a0 = string), puthex(a0 = value), putnl(); they use t0-t4 */
#define UTIL_ROUTINES                                                   \
puts:   li t1, CON_OUT;                                                 \
1:      lbu t0, 0(a0);                                                  \
        beqz t0, 2f;                                                    \
        sd t0, 0(t1);                                                   \
        addi a0, a0, 1;                                                 \
        j 1b;                                                           \
2:      ret;                                                            \
puthex: li t1, CON_OUT;                                                 \
        li t2, 60;                                                      \
        li t3, 0;                                                       \
1:      srl t0, a0, t2;                                                 \
        andi t0, t0, 15;                                                \
        or t3, t3, t0;                                                  \
        bnez t3, 2f;                                                    \
        bnez t2, 4f;                                                    \
2:      li t4, 10;                                                      \
        blt t0, t4, 3f;                                                 \
        addi t0, t0, 'a' - 10 - '0';                                    \
3:      addi t0, t0, '0';                                               \
        sd t0, 0(t1);                                                   \
4:      addi t2, t2, -4;                                                \
        bgez t2, 1b;                                                    \
        ret;                                                            \
putnl:  li t1, CON_OUT;                                                 \
        li t0, 10;                                                      \
        sd t0, 0(t1);                                                   \
        ret

/* print a string literal, then a value in hex, then a newline; uses
 * s11 to keep ra */
#define SAY(str, reg)                                                   \
        .pushsection .data; 9: .asciz str; .popsection;                 \
        mv s10, reg;                                                    \
        mv s11, ra;                                                     \
        la a0, 9b;                                                      \
        call puts;                                                      \
        mv a0, s10;                                                     \
        call puthex;                                                    \
        call putnl;                                                     \
        mv ra, s11

#define EXIT(code)                                                      \
        li t0, POWER;                                                   \
        li t1, code;                                                    \
        sd t1, 0(t0)
