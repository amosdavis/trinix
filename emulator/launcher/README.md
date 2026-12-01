# trinix

trinix is a small Unix-like operating system for trivm, a
balanced-ternary computer, and for 64-bit RISC-V. This archive holds the
emulator that runs it, the firmware of both machines and `trinix`, the
launcher. The disk images are separate downloads; `trinix init`
fetches the one of this release.

## Start

macOS and Linux:

    ./trinix init            # fetch and check the trivm disk of this release
    ./trinix                 # boot it: 4 harts, the network on

Windows (PowerShell or cmd):

    trinix init
    trinix

The riscv64 machine: `trinix init --machine riscv64`, then
`trinix --machine riscv64` (on Windows `-Machine riscv64`). Inside,
`help` lists what there is; `shutdown` powers off; Ctrl-] leaves the
emulator at once. Your disk is kept between runs: in
`~/Library/Application Support/trinix` on macOS,
`~/.local/share/trinix` on Linux, `%LOCALAPPDATA%\trinix` on Windows.
`trinix where` shows the paths; `trinix help` every option.

## Checking a download

Every release file is listed in SHA256SUMS, signed with the release
key (release.pub here, and on https://trinixos.com):

    minisign -Vm SHA256SUMS -p release.pub
    shasum -a 256 -c SHA256SUMS --ignore-missing

`trinix init` checks the SHA-256 of the image it fetches, and on macOS
and Linux the signature too when minisign is installed.

## More

The handbook: https://trinixos.com/handbook/. The source of this
release: trinix-src-VERSION.tar.gz beside this archive. LICENSE and
NOTICE are the terms of the code here and of the third-party parts.
