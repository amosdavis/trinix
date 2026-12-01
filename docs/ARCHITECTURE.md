# trivm: a balanced-ternary computer and its Unix-like OS

trivm is a "what if" machine: a RISC computer built on balanced ternary
digits (−1, 0, +1) instead of bits. trinix is a small Unix-like OS that runs on
it, and the machine's toolchain can rebuild itself inside it.

| document         | covers                                                  |
|------------------|---------------------------------------------------------|
| `ISA.md`         | the hardware: instructions, privilege, paging, devices  |
| `OS.md`          | trinix: boot, memory, system calls, files, disk layout  |
| `TOOLCHAIN.md`   | tas, tld, trc, cc, tfs, object and executable formats   |

## Why ternary

* **3ⁿ beats 2ⁿ.** e ≈ 2.718 is closer to 3 than to 2, which makes 3 the
  most economical integer radix. A 27-trit word holds ±3.8·10¹².
* **Sign is free.** Each balanced trit is −1, 0 or +1. There is no sign
  bit, no two's complement and no unsigned type, and negation flips
  every digit.
* **One flag.** A comparison yields a single trit (−/0/+). Branches test
  a 3-trit mask over it, so all six comparisons are one instruction.
* **Rounding is truncation.** Dropping low balanced trits rounds to
  nearest. A 27-trit constant splits into `LUI` + `ADDI` with no
  sign-correction trick.
* **Signed addresses.** Negative addresses are device and control
  registers. User mode may never touch them, so the privilege test is
  the sign of the address. A page table entry's sign is its write
  permission.

## The system in one picture

```
 host                                  guest (trivm)
 ────────────────────────────────      ───────────────────────────────────
 emulator/   trivm: CPU, MMU,          os/boot/trivm/     POST, slots, loads kernel
             timer, console, disk      os/kernel/         trinix kernel (C)
 tools/      tas tld trc tfs           os/lib/            libc + crt0 + rt
             (same sources build       os/bin/ os/sbin/   init, sh, cc,
              the guest toolchain)                        utilities
 tests/      isa/  cc/  os/            /usr/src           all of the above,
                                                          rebuildable inside
```

Boot order: the emulator loads the BIOS at 3^14, the BIOS loads the
kernel from slot A or B of the disk to 2187, and the kernel runs `/sbin/init`, which
starts `/bin/sh` on `/dev/console`.

## Design choices worth knowing

* **The kernel is never interrupted.** It runs in supervisor mode with
  IRQs off and a single stack. IRQs arrive as exceptions from user mode,
  or by polling while idle (`WFI`).
* **Blocking system calls restart.** A process that must wait sleeps
  with its pc moved back to the `TRAP`, so the call runs again after it
  is woken. The kernel needs no per-process stacks, no context switch
  inside itself and no locks.
* **Everything is write-through.** Disk buffers are written as soon as
  they change, so there is no dirty cache to lose. Multi-step updates
  (create, unlink, rename) are not atomic, and there is no fsck yet.
* **C keeps binary bit semantics.** Existing C code runs unchanged;
  ternary operations are available as builtins.
* **Self-hosting is a test.** Every `make test` rebuilds the toolchain
  inside trinix and compares it with the host build, byte for byte.

## Build, run, test

`make` with no target prints the menu. The main entries:

```
 make run / ./trinix.sh   build what changed, install it, boot
 make buildworld          libc, programs, the trinix-native toolchain
 make buildkernel         kernel and BIOS
 make install             update the system in out/disk-trivm.img; user files stay
 make fresh               new empty disk image
 make test                everything; make test-quick for the host-side tests
```
