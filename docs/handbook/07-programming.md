# Programming

trinix has a C compiler and its own language, Tryton, and it rebuilds
itself from the sources in /usr/src.

## C

    cc hello.c -o hello && ./hello
    cc -c a.c                        # an object file
    cc -o prog a.o b.o               # link
    make                             # pdpmake, a POSIX make

`cc` runs the three tools in turn: `trc` (the C compiler), `tas` (the
assembler) and `tld` (the linker), against libc in /usr/lib and the
headers in /usr/include. trc compiles real-world C: sqlite, dropbear,
vi and zlib build with it, with small changes where they assumed
bytes (each port's TRINIX.md lists them).

The same sources build for every machine; the compiler predefines
`__trinix__` (the OS) and `__TRC__` (itself) everywhere, and the
machine's macro: `__trivm__` or `__riscv`. Where the ternary and the
binary machines differ:

| | ternary (trivm) | binary (riscv64; chapter 10) |
|---|---|---|
| `char` | a tryte: −9841..9841 (unsigned char 0..19682) | a byte, unsigned (0..255) |
| text | one Unicode code point per `char` | UTF-8: a character may be several `char`s |
| `sizeof(int)`, `sizeof(long)`, pointers | 3, 3, 3 (sizes count trytes; a word is 27 trits) | 4, 8, 8 (LP64) |
| `long long` | 64 bits, exact (two words) | 64 bits |
| `& \| ^` | as in C for values within ±2⁴⁰ (helper calls: no binary logic instructions) | as in C |
| ternary builtins | `__tsum`, `__tdot`, `__tmul`, `__tmin`, `__tmax`, `__tshl`: one instruction each | through `<tern.h>`'s portable names (`t_sum`, `t_dot`, ...), in C |
| `float`, `double` | ternary floating point, `FLT_RADIX` 3, exact decimal conversion | IEEE 754 binary32 and binary64 |
| programs | TRX files | static ELF64 files |

Code written for bytes runs on trivm with `#pragma trc byte_char`
(unsigned char is 0..255) and `#pragma trc int32` (unsigned arithmetic
wraps at 32 bits), as the ports zlib, bzip2 and sqlite do. Code that is
portable C and does not count on the size of a byte or a word builds
for every machine unchanged. The details: docs/TOOLCHAIN.md (trivm),
docs/TOOLCHAIN-RV64.md (riscv64).

## Debugging

A program that crashes writes a core file and prints where it stopped,
with the function name. Then:

    tdb core                 # the signal, registers and a backtrace with symbols
    tdb core x SYMBOL 8      # memory
    tdb core heap            # libc's free list
    tdb core find VALUE      # where a word is held

`MALLOC_CHECK=1` in the environment makes libc's allocator check every
block it hands out and takes back; a violation aborts with a core.

## Tryton

A statically typed subset of Python, compiled to C:

    ty prog.ty [args]        # compile and run
    ty -c prog.ty -o prog    # build a program
    ty -C prog.ty            # show the C it makes

Tryton works the same on both machines. Every Tryton program is valid
Python 3 and prints exactly what CPython prints, so the same file runs with `python3` on the host. What Tryton
cannot do with Python's meaning is a compile-time error that says so.
Functions need type annotations (`def f(n: int) -> int:`); locals take
the type of their first value. It has int, bool, str, bytes, lists,
tuples, dicts, sets, exceptions, classes for exceptions, files, os,
subprocess, json, hashlib, sockets (TCP, UDP, Unix), urllib with HTTPS,
and sqlite3. No floats yet.

Examples to read and run are in /usr/share/doc/examples:

    cd && ty /usr/share/doc/examples/sqlite.ty
    ty /usr/share/doc/examples/sockets.ty

The language is in docs/TRYTON.md, its library in docs/TRYTON-LIB.md
and docs/TRYTON-NET.md.

## Rebuilding the system inside trinix

The base's sources are in /usr/src with a Makefile for this machine:

    cd /usr/src
    make                  # the toolchain: tas, tld, trc, fsck
    make world            # the toolchain, libc, the kernel and every program, into /usr/obj
    make install          # the programs and libc into place (as root)
    make installkernel    # the kernel into the other kernel slot, on trial

The Makefile is the machine's own (trivm or riscv64), and the results
are byte for byte the same as the host's build: the test suites check
that on both machines. A kernel installed this way boots
next time; if it never comes up, the firmware goes back to the old one
(chapter 9).
