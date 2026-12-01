# exit: 42
# stdin: hello there
# read.s - the read host call until end of input, each chunk written
# back; then exit with 42.
        .text
        .globl _start
_start:
1:      li a7, 63
        li a0, 0
        la a1, buf
        li a2, 100
        ecall
        blez a0, 2f
        mv a2, a0
        li a7, 64
        li a0, 1
        la a1, buf
        ecall
        j 1b
2:      li a7, 93
        li a0, 42
        ecall

        .data
buf:    .zero 100
