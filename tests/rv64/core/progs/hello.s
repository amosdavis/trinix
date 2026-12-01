# hello.s - the host calls: write to stdout and stderr, an unknown
# number gives -38, exit.
        .text
        .globl _start
_start:
        li a7, 64               # write(1, msg, len)
        li a0, 1
        la a1, msg
        li a2, msg_end - msg
        ecall
        li t0, msg_end - msg
        bne a0, t0, bad
        li a7, 999              # unknown: -38 (ENOSYS)
        ecall
        li t0, -38
        bne a0, t0, bad
        li a7, 64               # a bad descriptor: -9 (EBADF)
        li a0, 7
        la a1, msg
        li a2, 1
        ecall
        li t0, -9
        bne a0, t0, bad
        li a7, 64               # a buffer outside RAM: -14 (EFAULT)
        li a0, 1
        li a1, 0x1000
        li a2, 4
        ecall
        li t0, -14
        bne a0, t0, bad
        li a7, 64
        li a0, 1
        la a1, ok
        li a2, 3
        ecall
        li a7, 93
        li a0, 0
        ecall
bad:
        li a7, 93
        li a0, 1
        ecall

        .data
msg:    .ascii "hello, rv64\n"
msg_end:
ok:     .ascii "ok\n"
