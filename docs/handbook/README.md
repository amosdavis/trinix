# The trinix handbook

How to run trinix and use it. Each chapter stands on its own; read the
first two, then whatever you need.

1. [What trinix is](01-introduction.md)
2. [Getting started](02-getting-started.md): build, boot, log in, leave
3. [The shell and everyday work](03-shell.md)
4. [Files, disks and users](04-files-and-users.md)
5. [Services](05-services.md): rc.conf, `service`, `sysrc`
6. [The network](06-network.md): addresses, wget, httpd, ssh
7. [Programming](07-programming.md): C, Tryton, make
8. [Neural networks](08-neural-networks.md): tnn and TriLM
9. [Boot, updates and recovery](09-boot-and-updates.md): kernel slots,
   base trees, the boot menu, fsck
10. [Machines](10-machines.md): ternary and binary, what differs
11. [Packages](11-packages.md): pkg, the mirror, signed indexes

Inside trinix the handbook is in /usr/share/doc/handbook and the
reference in /usr/share/doc/reference. `mdv` reads them laid out, with
their tables, and deco opens them with it (F3):

    mdv /usr/share/doc/handbook/README.md

The handbook says how to use the system. How a part works inside is in
the reference (the contracts in docs/: OS.md, NET.md, TOOLCHAIN.md,
TRYTON.md and the rest); each chapter points to the parts it rests on.
