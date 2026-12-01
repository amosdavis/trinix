# Boot, updates and recovery

## Two of everything that an update replaces

The disk holds two kernels, in slots A and B, and two copies of the
base system, the trees /system/A and /system/B. Each kernel slot is
bound to a tree. The machine boots one pair; the other is the spare.

An update writes the spare pair (a new kernel into the idle slot, the
new base into the idle tree) while the system keeps running, and one
write to the disk's boot block switches to it. The new pair boots on
trial: once the system is up, init confirms it, and it stays. If the
new kernel fails its checksum, or does not come up within three boots,
the firmware goes back to the old slot, and the old base comes back
with it. Nothing has to be repaired by hand.

    sysctl kernel.bootslot kernel.basetree     # which pair runs
    cat /proc/bootinfo                         # what the firmware found: slots, tries, fallbacks

## Updating

Today updates are made on the host, with the emulator stopped:

    sh os/install.sh --update out/disk-trivm.img
    MACHINE=riscv64 sh os/install.sh --update out/disk-riscv64.img

It clears the idle tree, writes the whole base into it, puts the kernel
into the other slot bound to it, and the next `./trinix.sh` boots them.
Binary updates from inside trinix (`sysupdate`, from signed mirrors)
are planned.

Inside trinix you can rebuild and install a kernel alone (chapter 7):
`make installkernel` in /usr/src puts it into the other slot, on trial,
on the same base tree.

Your files are not part of an update: /etc (your settings), /home and
/var stay as they are.

## The boot menu

On a terminal the firmware waits a second for Esc:

    Esc: boot menu

The menu shows both slots, their state (good, trial, bad), their build
and whether their checksum is right. `a` or `b` boots that slot for
this boot only, `s` toggles single-user mode, `e` edits the boot
arguments, Enter boots. The boot argument `bootwait=N` waits N seconds
(0: never); with input from a pipe or a file the firmware does not
wait.

## Single-user mode

`./trinix.sh --single`, or `s` in the boot menu: a root shell on the
console, without /etc/rc, services or login. For repairs, and to get in
when a setting in /etc keeps the normal boot from finishing. `init 3`
goes on to the normal multi-user boot.

## After a power loss

Leaving the emulator with Ctrl-] is a power loss. The next boot finds
the disk not clean and runs `fsck -p` before mounting it read-write.
When fsck repaired something, the machine reboots once; when it cannot
repair the disk, it stays in single-user mode with / read-only, and you
run `fsck -y` by hand. Lost files end up in /lost+found.

From the host, with the emulator stopped:

    make fsck                 # check out/disk-trivm.img
    make fsck FIX=-y          # and repair it
    out/tfs fsck out/disk-riscv64.img -y      # the same for riscv64's

## The kernel's messages and settings

    dmesg                     # the kernel's log since boot
    sysctl -a                 # every setting (also as files in /proc/sys)
    sysctl net.core.somaxconn=256

The settings, /proc and the rest are in docs/OS.md.
