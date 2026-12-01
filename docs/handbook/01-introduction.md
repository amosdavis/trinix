# What trinix is

trinix is a small Unix-like operating system. It runs on trivm, an
emulated computer that counts in balanced ternary: its digits (trits)
are −1, 0 and +1 instead of 0 and 1. A tryte is 9 trits
(−9841..9841), a word is 27 trits, and a negative number needs no sign
bit: flip every trit and it is negated. The emulator runs on an
ordinary Mac or Linux machine.

Everything in it was written for this machine or ported to it and
compiled by its own toolchain:

- a kernel with processes, threads on up to 8 harts (CPUs), virtual
  memory, signals, pipes, pseudo-terminals, users and permissions,
  /proc, loadable modules;
- its own file system (TFS) with fsck, and a disk with two kernel slots
  and two system trees, so an update can be undone (chapter 9);
- a C compiler, assembler and linker (trc, tas, tld) that rebuild
  themselves, libc and the kernel inside trinix, byte for byte the same
  as the host's build;
- the network: IPv4, TCP, UDP, ICMP, DNS, an ssh server and client,
  HTTP and HTTPS (TLS 1.3);
- a shell, the usual commands (sbase), vi, an mc-like file manager
  (deco), sqlite3, gzip, bzip2, tar;
- Tryton, a statically typed subset of Python compiled to C: a Tryton
  program prints exactly what CPython prints;
- ternary neural networks: the machine's TDOT instruction multiplies
  and adds 27 trit pairs at once, and TriLM 99M, a language model with
  ternary weights, writes text inside trinix.

trinix is not tied to the ternary machine: the same sources build it
for binary machines too, riscv64 first (chapter 10).

## Why

To find out what a computer would look like if it were ternary all the
way down: not on paper but running, with an instruction set, a
compiler, an operating system and programs people use. The current
goal is language models whose weights are natively ternary, run by the
machine's own instructions with exact integer arithmetic.

## What it is not

A replacement for your desktop system. trinix has no graphics, the
emulated machine is much slower than the computer it runs on, and many
programs you know are not there yet. It is a working system
to explore, use and extend.

trinix is Apache 2.0, Copyright 2026 IPSupport LLC. Third-party code
keeps its own licenses (NOTICE, ports/README.md).
