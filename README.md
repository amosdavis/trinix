# trivm and trinix

trivm is an emulator of a balanced-ternary RISC machine (27-trit words,
9-trit trytes); trinix is the Unix-like OS that runs on it, with a C toolchain
(tas, tld, trc) that rebuilds itself inside trinix.

To use it, read [the trinix handbook](docs/handbook/README.md). The
rest of the documentation (the machine, the system, the toolchain,
Tryton, the plan) starts at [docs/README.md](docs/README.md).

## Running it

    ./trinix.sh                  # build what changed, boot trinix
    ./trinix.sh --fresh          # start over with a new disk image
    ./trinix.sh --disk 59049     # a bigger disk (blocks of 2187 trytes)
    ./trinix.sh -N 2222:22       # forward 127.0.0.1:2222 on the host to port 22
    ./trinix.sh --cpus 1         # one hart (4 by default)
    ./trinix.sh --nonet          # without the network card
    ./trinix.sh --verbose        # show every build step (also -v)

Ctrl-] leaves the emulator; `shutdown` inside powers off. Your files
live in out/disk-trivm.img (out/disk-riscv64.img for
`./trinix.sh --arch riscv64`) and are kept across runs.

## Hosts

macOS (Apple Silicon or Intel) and Linux (x86_64 and aarch64; tested on
Debian with gcc 14) build and run it the same way.

- **macOS:** `xcode-select --install` (clang, make, git) builds and
  runs it; for `make test` also `brew install python openssl`, and
  `brew install coreutils` where `timeout` is missing (older macOS).
- **Debian/Ubuntu:** `apt install build-essential git` builds and runs
  it; for `make test` also `apt install python3 openssl sqlite3`.
- The `arch` suite (a syntax check for other machines) uses clang when
  there is one and is skipped otherwise. More in the handbook's
  [Getting started](docs/handbook/02-getting-started.md).
- **The network** (`trivm -n`, on by default in trinix.sh) needs no
  root. Pings from trinix to the outside go through the host's
  unprivileged ICMP sockets: on Linux your group must be in
  `net.ipv4.ping_group_range` (`sysctl net.ipv4.ping_group_range`;
  many distributions allow everyone). Without it, ping still reaches
  the gateway 10.0.2.2, and TCP, UDP and DNS work as usual.

## Where things are

`emulator/` (the emulator, a directory per machine), `tools/` (the
assembler, linker, C compiler and disk tool), `os/` (trinix: kernel,
libc, programs), `ports/` (third-party programs), `nn/` (the neural
network side), `tests/` (a directory per suite), `docs/` (the
contracts and plans). CONTRIBUTING.md has the full map and the layout
rules for new files.

## Building and testing

    make toolchain buildkernel buildworld    # build everything
    make test                                # all suites (a few minutes)

`make all` also installs into out/disk-trivm.img, which is what trinix.sh
does before it boots.

## License

Apache License 2.0, Copyright 2026 IPSupport LLC (LICENSE). Third-party
code under ports/ keeps its own licenses; NOTICE lists them.

