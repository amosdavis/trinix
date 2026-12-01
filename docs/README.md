# Documentation

Pick the part for what you want to do.

| You want to | Read |
|---|---|
| run trinix and use it | [The trinix handbook](handbook/README.md) |
| look up how a part works: the machine, the kernel's calls, file formats, the toolchain, the Tryton language | the reference (below) |
| change trinix: build, test, port a program, port to a new machine | [CONTRIBUTING.md](../CONTRIBUTING.md) (the map of the repository and its rules), then the reference |
| see why it is built this way | [ARCHITECTURE.md](ARCHITECTURE.md) |

[SUMMARY.md](SUMMARY.md) lists every page in reading order (mdBook's
table of contents).

## Reference

The contracts: what the code must do. A change to the code changes its
page in the same commit.

- The machines: [ISA.md](ISA.md) (trivm, the ternary machine),
  [ISA-RV64.md](ISA-RV64.md) (trivm's RISC-V core).
- The system: [OS.md](OS.md) (boot, memory, processes, files, disk,
  services, system calls), [NET.md](NET.md) (the network).
- The toolchain: [TOOLCHAIN.md](TOOLCHAIN.md) (tas, tld, trc, cc and
  their formats on trivm), [TOOLCHAIN-RV64.md](TOOLCHAIN-RV64.md) and
  [TOOLCHAIN-TARGETS.md](TOOLCHAIN-TARGETS.md) (riscv64).
- Tryton: [TRYTON.md](TRYTON.md) (the language),
  [TRYTON-LIB.md](TRYTON-LIB.md) (files, os, subprocess, hashlib, json,
  sqlite3), [TRYTON-NET.md](TRYTON-NET.md) (sockets, urllib, ssl),
  [TRYTON-TNN.md](TRYTON-TNN.md) (neural networks),
  [TRYTON-MEMORY.md](TRYTON-MEMORY.md) (the collector).

## Design and history

[ARCH.md](ARCH.md), [ARCH-MAP.md](ARCH-MAP.md) and
[ARCH-PORT.md](ARCH-PORT.md) (other machines), [ARCH-LOG.md](ARCH-LOG.md)
and [ARCH-LOG-LIBC.md](ARCH-LOG-LIBC.md) (what the porting steps did),
[TOOLCHAIN-TARGETS-PLAN.md](TOOLCHAIN-TARGETS-PLAN.md).
