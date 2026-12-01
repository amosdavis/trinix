# exit: 7
# disk: two 4096-byte sectors, each byte i holds i mod 256
# disk.s - the disk registers: read a sector, write one, read it back;
# a sector past the end fails; POWER stops with its value.
#include "util.h"
        .text
        .globl _start
_start:
        la sp, stack_top
        li s0, BLK_CMD
        ld t0, BLK_SIZE - BLK_CMD(s0)
        SAY("sectors ", t0)
        la s1, buf
        sd s1, BLK_BUF - BLK_CMD(s0)
        li t0, 1
        sd t0, BLK_SECT - BLK_CMD(s0)
        sd t0, 0(s0)                    # read sector 1
        ld t0, BLK_STAT - BLK_CMD(s0)
        SAY("read stat ", t0)
        ld t0, 200(s1)
        SAY("bytes 200-207 ", t0)
        li t0, 0x1122334455667788
        sd t0, 8(s1)
        sd zero, BLK_SECT - BLK_CMD(s0)
        li t0, -1
        sd t0, 0(s0)                    # write sector 0
        ld t0, BLK_STAT - BLK_CMD(s0)
        SAY("write stat ", t0)
        sd zero, 8(s1)
        li t0, 1
        sd t0, 0(s0)                    # read sector 0 again
        ld t0, 8(s1)
        SAY("back ", t0)
        li t0, 2
        sd t0, BLK_SECT - BLK_CMD(s0)
        li t0, 1
        sd t0, 0(s0)                    # sector 2: none
        ld t0, BLK_STAT - BLK_CMD(s0)
        SAY("past the end ", t0)
        EXIT(7)
        j .

UTIL_ROUTINES

        .data
        .align 12
buf:    .zero 4096
stack:  .zero 256
stack_top:
