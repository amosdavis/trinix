# trinix — the operating system

trinix is a small Unix-like kernel for the trivm ternary machine
(`docs/ISA.md`). Processes run in user mode with their own page tables,
are preempted by the timer, and talk to the kernel through `TRAP`.
This file is the contract between the kernel, the C library and the
host tools.

## Boot

Every machine boots the same way: a small firmware of the machine's
own runs one shared boot program (os/boot/boot.c: the slots below,
trial and fallback, checksums, the menu, struct bootinfo) and starts
the kernel from slot A or B (docs/ARCH-PORT.md "The rule for every
port"). On riscv64 the firmware is os/boot/riscv64 (`bios.elf`, an ELF
at 0x84000000 that `trivm -m rv64 -d DISK` starts in M mode): its slots
hold the kernel's ELF file, which it reads into a staging area, checks,
and loads by its segments; it starts the kernel as the emulator would
(M mode, a0 = 0, a1 = the bootinfo). `trivm -m rv64 KERNEL.elf` still
runs a kernel directly (no slot; tests and bare programs). The steps on
trivm:

1. The emulator loads `bios.trx` (os/boot/trivm/bios.c, start.tas; linked
   raw at 3^14 = 4782969, far above any kernel) and starts it.
2. The BIOS probes the machine, reads the boot block (disk sector 0),
   picks a kernel slot (below), loads that kernel to its load address
   (2187), checks its checksum, leaves the boot information at physical
   729 and jumps to the kernel's entry.
3. The kernel copies the boot information, sets up memory, mounts the
   root file system, creates process 1 from `/sbin/init` and starts
   scheduling.
4. The root file system is mounted **read-only**. Word 8 of the
   superblock says whether it was cleanly unmounted.
5. `init` (`os/sbin/init.c`) opens `/dev/console` as fd 0, 1, 2. If the
   disk is not clean it runs `fsck -p`; after a repair it reboots, and
   when fsck cannot repair it stays in single-user mode with `/`
   read-only. Otherwise it remounts `/` read-write (which marks the disk
   not clean) and enters the runlevel.

### The base: trees A and B

The base system (programs, libraries, headers, sources, the services'
scripts: everything an update replaces) lives in a tree, /system/A or
/system/B, paired with the kernel slots. The boot block records which
tree each slot uses (`BB_TREE`, <sys/boot.h>), and the kernel puts the
tree of the slot it booted from under /usr (the active slot's when it
was loaded directly): a lookup of `usr` in the root gives the tree, and
`..` from the tree gives the root (fs.c). /bin, /sbin and /lib are links
to /usr/bin, /usr/sbin and /usr/lib (merged /usr), and /etc/rc.d and
/etc/defaults are links into /usr/etc. Outside the pair: /etc (the
local settings), /home, /var (the networks' weights in /var/db/nn),
/boot, /tmp. The programs that run the networks (trilm.ty, serve.ty in
/usr/share/nn) are the base's and live in the tree.
`sysctl kernel.basetree` says which tree runs.

- **An update** (`os/install.sh --update IMG` from the host today; a
  `sysupdate` later) clears the idle tree, writes the
  whole base into it, and puts the kernel into the other slot bound to
  that tree, on trial: one write of the boot block switches both. If
  the new kernel never reaches a good start, the firmware's fallback
  (below) brings the old kernel back and with it the old tree.
- **A kernel alone** (`kinstall`, `make installkernel`, `tfs kernel`)
  keeps the running tree: the new slot is bound to it.
- **The host's tfs** resolves paths as the kernel does (links followed,
  /usr the active slot's tree; `$TFS_TREE=A|B` picks one), so
  install.sh, the ports' install.trinix and the suites name /bin, /usr
  and the rest as usual. `tfs cleartree IMG A|B` empties a tree;
  `tfs boot` shows each slot's tree.
- **/usr/obj** (builds inside trinix) is in the tree: a cache, gone
  from the idle tree when an update writes it.
- The suite baseab checks an update that switches both and a failed one
  that falls back to both. A disk from before the trees (a real /bin)
  is set aside by trinix.sh and made anew.

### Kernel slots A and B

The disk holds two kernels, slots A and B (the layout: "Disk layout"
below; the words: `<sys/boot.h>`). Each slot has its kernel's size,
load address, entry, a checksum, a state (empty, good, trial, bad), an
install generation and the build id (`#812 7f26fd0`, taken from the
kernel's version string). The boot block names the active slot and
keeps a tries counter.

- **Installing** (`kinstall KERNEL [MAP]` inside trinix, `tfs kernel IMG
  KERNEL [MAP]` on the host): the kernel goes into the slot that is not
  running (kinstall reads `kernel.bootslot`; tfs takes the slot that is
  not active, or the active one when that is itself an unconfirmed
  trial, so the last good kernel stays). Its blocks are written first;
  then one write of the boot block makes it the active slot, state
  *trial*, tries 0. MAP goes to `/boot/kernel.<slot>.map`, which
  insmod links modules against (the running kernel's own symbols).
  `tfs kernel` writes nothing when the active slot holds that kernel.
- **Checksum.** Fletcher's sum over the kernel's words, each reduced
  modulo the prime 1594301 (< 3^13), so it is the same on trivm and on
  a 64-bit host. The BIOS loads the slot and sums it; a mismatch marks
  the slot bad, makes the other one active, and boots the other one.
- **Tries.** Before booting a *trial* slot the BIOS adds one to the
  counter. Once the system is up, init writes `kernel.bootok = 1`, and
  the kernel marks the slot good and clears the counter. When the
  counter has reached the boot block's limit (3; `tfs boot IMG tries N`)
  the BIOS marks the slot bad and boots the other one. Both fallbacks
  are said on the console by the BIOS and in the kernel log
  (`boot: slot B failed (...); running slot A`), and show in
  /proc/bootinfo.
- **The moment of a good start** is init's, just before its first
  session begins: after /etc/rc.net and /etc/rc in level 3, at once in
  level 1. A kernel that panics or hangs while mounting, checking or
  starting the system (fsck, modules, the network) never gets there.
  Remounting / read-write would be too early (rc loads modules); waiting
  for a login would be too late (nobody may log in). An fsck repair
  reboots before that point, so it costs a try: hence 3.
- **The boot menu.** On a terminal the BIOS prints `Esc: boot menu` and
  waits a second; Esc opens the menu, any other key boots at once. It
  does not wait when the console is a pipe or a file (CON_TTY,
  docs/ISA.md), nor when input is already waiting (that input belongs to
  the system). The boot argument `bootwait=N` waits N seconds anyway
  (the boot suite uses it), `bootwait=0` never. In the menu: `a`, `b`
  boot that slot this time only (the active slot stays), `s` toggles
  `single`, `e` edits the boot arguments (Backspace, ^U clears), Enter
  boots. Each slot is shown with its state, generation, build id, size,
  tries and whether its checksum is right.
- **Old disks.** The first format (version word 0: one kernel in blocks
  1..243) still boots, without slots. `tfs upgrade IMG` makes slots in
  place: the superblock, inodes and bitmap move up, the data blocks in
  the way move to free space (as `tfs grow` does), and the kernel
  stays as slot A. trinix.sh does this for out/disk-trivm.img (keeping the
  disk as it was in out/disk-trivm.img.v1). Words 1..5 of a new boot block
  always describe the active kernel, so a BIOS of the first format
  boots it too.

### Boot information

The BIOS leaves `struct bootinfo` (`<sys/boot.h>`) at physical 729, in
page 0, which is never a page frame: magic, version, size; memory,
harts, devices present (console and whether it is a terminal, disk and
its size, NIC and MAC, RTC, timer, ENTROPY); the boot argument line
(from `trivm -B`, as the menu left it); the slot booted, the active
slot, a fallback and its reason, whether the menu picked it, the try
number, the generation, size, checksum and build id of the kernel. The
kernel copies it first thing (bootinfo.c), before the harts are
counted and memory is handed out, and takes the size of memory, the
number of harts and the boot arguments (`kernel.bootargs`) from it;
without one (an older BIOS) bootinfo.c alone asks the machine (MEMSZ,
NHARTS, BOOTARGS). It shows it in the boot log, `/proc/bootinfo`,
`kernel.bootslot` (A, B, or - for an old disk) and `kernel.bootok` (1
once init confirmed the start).

### Runlevels and shutdown

| level | meaning |
|-------|---------|
| 1 | single-user: a root shell on the console, no login, no /etc/rc |
| 3 | multi-user (default): `/etc/rc.net`, the enabled services, `/etc/rc` once (it sources `/etc/rc.local`), then `login` |
| 0 | halt |
| 6 | reboot |

Boot arguments choose the start: `trivm -B single` (`./trinix.sh
--single`, or `s` in the boot menu) starts in level 1;
`kernel.bootargs` shows them. `init N`
(also installed as `telinit`) switches; `runlevel` prints the current
one. Leaving a level ends its session.

`halt`, `poweroff`, `reboot` and `shutdown [-r] [code]` ask init. Init
stops the services (`service -A stop`), runs `/etc/rc.shutdown`, sends SIGTERM to every process, waits up to 3
seconds, sends SIGKILL to what is left, and powers off (the code
becomes the emulator's exit status). The kernel's shutdown marks the
disk clean: the buffer cache is write-through and every system call
completes, so the disk is consistent there. Quitting the emulator
(Ctrl-]) is a power loss: the next boot runs fsck.

### Services

As in the BSDs: a service is a script in `/etc/rc.d` built on
`/etc/rc.subr`, and `/etc/rc.conf` says which run. Every service is off
by default (`/etc/defaults/rc.conf`, replaced by an install); your
`/etc/rc.conf` overrides it and is kept.

| file or command | what |
|---|---|
| `/etc/defaults/rc.conf` | `NAME_enable="NO"` and `NAME_flags` for each service |
| `/etc/rc.conf` | your values (`httpd_enable="YES"`) |
| `/etc/rc.d/NAME` | sets `name`, `command`, `command_args`, maybe `start_precmd` (runs first) and `start_postcmd` (gets the new pid; failing, it stops the service); then `load_rc_config; run_rc_command "$1"` |
| `/etc/rc.subr` | start (when enabled), onestart (anyway), stop, restart, status, enabled, rcvar |
| `service NAME CMD` | runs `/etc/rc.d/NAME CMD`; `enable`/`disable` set `NAME_enable`; `-l` lists, `-e` the enabled ones |
| `sysrc NAME[=VALUE]` | reads or sets a value in `/etc/rc.conf`; `-x NAME` removes it |

A service runs in the foreground of a background job: its pid is in
`/var/run/NAME.pid`, its output in `/var/log/NAME.log`. Stopping sends
SIGTERM, waits up to 5 seconds, then SIGKILL. At boot init runs
`service -A start` after `/etc/rc.net`; at shutdown `service -A stop`
(the running services, in reverse order) before `/etc/rc.shutdown`.
When enabled, `syslogd` starts before other services and stops after
them. It waits for its socket at startup. The `cron` service runs
the sbase scheduler in the foreground with the root-owned
`/etc/crontab`. Its format is five time fields followed by the command.
Send SIGHUP to the pid in `/var/run/cron.pid` to reload the table.

The other services shipped: `httpd` (port 80, /var/www) and `dropbear` (ssh,
its host key made on the first start). httpd starts as root, binds its
port (below 1024 only root may) and then runs as the system account
httpd (uid and gid 80, home /var/www, shell /sbin/nologin: `httpd -u
httpd`, in httpd_flags); an install adds that account to a kept
/etc/passwd and /etc/group. httpd serves only what lies under its
directory once links are followed (libc's `realpath`, which follows
every symbolic link as POSIX asks): a link to /etc answers 404. In sh, `cmd &` runs a simple command in the
forked child itself, so `$!` (and a service's pid file) is the
program's pid:

    sysrc dropbear_enable=YES       # or: service dropbear enable
    service dropbear start

### Mounts

There is one disk file system, on `/`, and proc on `/proc`. `mount`
lists them; `mount -o remount,ro /` and `mount -o remount,rw /` (or
`umount /`, which remounts read-only) use syscall 60 `mount(path, ro)`.
A read-only remount waits for no file open for writing (EBUSY
otherwise) and marks the disk clean. On a read-only root every change
fails with EROFS: creating, writing, truncating, removing, renaming,
linking, chmod, chown, utime. Devices stay writable.

### fsck

`/sbin/fsck [-n|-y|-p] [-f] [device]` checks `/dev/disk` with the same
code as `tfs fsck` on the host (`tools/tfsck.h` over
`tools/tfscore.h`): inodes and block pointers (a block claimed twice
stays with the first claim, every later one gets a copy), the directory
tree, the block bitmap, orphans (to /lost+found), link counts. A clean disk is
skipped unless `-f`; repairs need `/` read-only; a successful repair
marks the disk clean. The same source checks trivm's TFS on trivm and
the binary TFS on riscv64 (tfscore.h's layout is chosen when it is
compiled: `TFS8` on a binary machine), and init's boot-time check
works the same on both.

## Physical memory

```
 0            page 0: struct bootinfo at 729 (from the BIOS)
 2187         kernel image (text, data, bss), linked raw at 2187
 ...          kernel stack (16 pages, allocated at boot)
 page frames  everything above the kernel: user pages, page tables,
              disk buffers' are inside the kernel's bss
 MEMSZ        top (3^17 trytes = 59049 frames by default, the most
              the kernel's frame table takes; trivm -m sets it)
```

The kernel runs in supervisor mode with physical addressing and IRQs
disabled. It is never interrupted: IRQs reach it only as exceptions
from user mode, or through polling while idle (`WFI`, then `IPEND`).

## User address space

```
 page 0                unmapped: catches null pointers
 2187                  text  (read-only pages)
 next page             data, bss
 brk                   heap, grows up with sbrk()
 ...                   gap
 USTACK_TOP-…          stack, grows down on demand (page faults)
 USTACK_TOP = 43046721 (3^16; PTLEN = 19683 pages, page table = 27 frames)
```

3^16 is as far as a 17-trit MOVI immediate reaches, so every user
address can be loaded in one instruction. fork, exit and the page
counts walk only the pages below the break and in the stack.

Text pages are mapped read-only. A store there, an access to page 0 or
to the gap kills the process with a fault message on the console.

Initial stack at process start (`exec`):

```
 sp+0   argc
 sp+3   argv  (pointer to a NULL-terminated array of string pointers)
 above  the argv array and the strings
```

## Exceptions and the trap frame

Every exception enters `trap_entry` (os/kernel/arch/trivm/entry.tas). It saves the
interrupted context into the current process's trap frame:

```
 tf[1..26]   r1..r26
 tf[27]      EPC
 tf[28]      ESTAT
```

Only os/kernel/arch/trivm/mtrap.c and machine.h's system call macros
(`arch_sysarg`, `arch_sysret`, `arch_restart`) touch the frame; they
name the slots (os/kernel/arch/trivm/machine.h):
`TF_A1`..`TF_A4` (r1..r4: arguments, r1 the result), `TF_SP`, `TF_FP`,
`TF_LR`, `TF_PC` (EPC), `TF_ST` (ESTAT); the frame is `TF_WORDS` (29)
words.

then switches to the kernel stack and calls `trap()` in C. When `trap()`
returns, `trap_return` restores whatever process is now current and
executes `RFE`.

Blocking system calls use restart semantics: when a call must wait, the
kernel marks the process sleeping and moves its EPC back to the `TRAP`
instruction. When the process is woken it simply executes the call again.
A call therefore only blocks before it has changed any state.

### Floating point

On trivm the FPU works on the integer registers, so the frame above is
all of a process's state. On riscv64 the f registers are separate
(os/kernel/arch/riscv64/entry.tas, mtrap.c); the frame there is x0..x31,
sepc, sstatus, fcsr and f0..f31 (`TF_WORDS` 67, `TF_FCSR`, `TF_F0`).
The contract, for any machine with its own floating-point registers:

- A process runs with them on (riscv64: sstatus.FS Initial at exec),
  all zero, rounding to nearest.
- They belong to the thread: saved on every entry where the thread
  changed them since they were loaded (FS Dirty), loaded on the way
  back unless the hart still holds that thread's values. The kernel
  itself never uses them; it runs with FS Off, so a floating-point
  instruction in the kernel traps.
- fork and a new thread start with a copy of their creator's; exec
  zeroes them.
- A signal handler starts with fresh ones (zero, FS Initial); the
  interrupted values are part of the frame pushed on the user stack,
  and sigreturn takes them back from there.
- A core dump has them after the integer registers (riscv64:
  `CORE_NREGS` 65, x0..x31, f0..f31, fcsr).

## SMP

trinix runs on every hart of the machine, up to NCPU = 8 (trivm -c N,
trivm -m rv64 -c N; ./trinix.sh starts 4).

- **Booting.** Hart 0 boots. When init is ready (smp_start), it gives
  every other hart 16 frames of kernel stack and starts it at ap_entry
  (trivm: HART_PC, HART_START; riscv64: SBI hart_start through the
  resident firmware, docs/ARCH-PORT.md "SBI"). The hart sets its trap
  vector and its timer, takes the lock and looks for work.
- **One big kernel lock** (os/kernel/smp.c), taken with CAS when a hart
  enters the kernel and dropped with CAS on the way back to user mode.
  - User code runs on all harts at once; the kernel on one at a time,
    so its data needs no other locks.
  - trap_entry touches no kernel data before the lock: on trivm the
    trap frame address is in the hart's SCRATCH1 and its stack comes
    from kstack_tops[HARTID]; on riscv64 the frame is in sscratch and
    its x0 slot points to the hart's struct (stack, id).
- **Per hart** (struct cpu): the current process and trap frame (the
  globals cur and curtf are loaded from it on entry and saved on
  exit), need_resched and the tick counts.
- **Scheduling.**
  - The run queue is shared; a process runs on one hart at a time, and
    any hart picks any RUNNABLE process.
  - A hart with nothing to run drops the lock and waits in WFI. A hart
    that leaves a process runnable sends an IPI to an idle one (trivm:
    the IPI register; riscv64: SBI send_ipi, a supervisor software
    interrupt).
  - Writing PTBR flushes the TLB, so moving a thread between harts
    needs no shootdown; removing mappings of a process whose threads run
    on other harts does (see Threads).
- **Timers.** Every hart's timer accounts its ticks and asks for a
  reschedule. Hart 0 also keeps time for everyone: load average,
  alarms, timeouts. The console IRQ (and the NIC's) goes to hart 0.
- **Seen from user space.** /proc/cpuinfo has a `processor` entry per
  hart and a `harts` line, /proc/stat has a cpuN line per hart, and
  `nproc` prints the count.

- **Work without the lock.** Zeroing and copying whole pages runs with
  the big lock let go (smp.c `unlocked_begin`/`unlocked_end`): the frame
  is already taken, the buffer pinned, the pages the process's own. It
  happens only where a call site says no kernel scratch buffer is in use
  (`UNLOCK_OK`): fork's copy, sbrk, stack growth on a fault, and loading
  a program in exec (whose argument buffer is per call for that reason).
  Not for a process with several threads: another thread could change
  the page table while the lock is let go, so its page work keeps the
  lock (`UNLOCK_OK` checks `nthreads`).
  Measured on `make -j4 toolchain` at 4 harts: kernel steps -45%, time
  spinning on the lock 47% -> 22% of them; the build's wall time is set
  by its own serial steps (links), so it stays at ~2.5 s.
- **Lock checks.** `BKL_HELD` in frame_alloc, bread, iget, sleep_on and
  wakeup panics when a hart gets there without the lock.
- **Kernel profile.** `trivm -K FILE` samples "hart pc lr" every 997
  supervisor steps; map the pcs with out/os/kernel.map.
- **vmcheck.** `trivm -B vmcheck` turns on a debug mode (mem.c and
  arch/trivm/pmap.c): every
  free frame holds a poison value, taking a frame checks it was not
  written while free, and a page table from the pool must be all zero;
  a violation panics with the frame. Slow; for hunting races.

## Threads

A process has one or more threads (os/kernel/thread.c, libc
`<pthread.h>`). A thread is a slot of the process table; the threads of
a process point to one `struct tgroup`: the address space (page table,
heap and stack bounds), the open files and close-on-exec flags, the
limit on them (RLIMIT_NOFILE, "Limits"), the working directory and the
signal handlers. Each thread has its own trap
frame, tid, pending signals and sleep state (the kernel stack is the
hart's, as for any process). NPROC (64) counts threads.

- **Ids.** `pid` is the process id, the same for all its threads;
  `tid` is the thread's own (the first thread, the leader, has tid =
  pid). getpid() gives the pid, gettid() the tid. Ids, process group,
  session, terminal and umask are per process: a change by one thread
  is copied to the others.
- **thread_create(pc, sp, ctid)** (71) starts a thread at pc with stack
  sp; its other registers are the caller's, r1 is 0, fp and lr are 0.
  The tid is stored at ctid (if not 0) before the thread runs; when the
  thread ends that word is set to 0 and woken as a futex (join).
- **thread_exit()** (72) ends the calling thread. The last thread to end
  ends the process with status 0. A leader that ends before the others
  stays a zombie that wait() does not take until the process has ended.
- **exit() and fatal signals** end the whole process: the status is that
  of the first, the other threads are marked, woken and sent an IPI, and
  leave at their next way through the kernel. Memory and files go with
  the last thread, so no thread runs on a freed address space and exit
  needs no TLB shootdown.
- **exec** in a process with threads first checks that the file exists,
  then marks the other threads and sleeps (by restart) until they have
  left; the caller becomes the leader (tid = pid). A failure after that
  point leaves the process with one thread.
- **fork** copies the calling thread only (POSIX).
- **Signals** sent to a process go to one thread: the leader while it
  runs, else the first remaining thread; signals pending on a thread
  that ends move to another. Handlers are shared. A fault kills the
  process.
- **wait()** belongs to the process: any thread may wait for its
  children (it sleeps on the group).
- **futex(addr, op, val, timeout_ms)** (73), keyed by the physical
  address of the word, an int (a word on trivm, 4 bytes on riscv64).
  WAIT (op 0) compares the word with val (on trivm with CAS: a word is
  three tryte stores to the other harts) and sleeps, all
  under the big lock, so a WAKE after a store to the word is never
  lost; -EAGAIN when it differs. A woken waiter is flagged and returns
  0 on its restarted TRAP without comparing again; -ETIMEDOUT after
  timeout_ms (0: none); -EINTR after a signal. WAKE (op 1) wakes up to
  val waiters and returns how many.
- **gettid()** (74). **guard(va, on)** (75) unmaps (on) or maps again,
  zeroed (off), the heap page at va: libc's stack guard pages.
- **TLB shootdown.** Removing mappings (sbrk shrinking, a guard page)
  while threads of the process run on other harts: the caller asks each
  such hart (a word per hart, by CAS) and sends it an IPI. The hart
  enters the kernel and, while it waits for the big lock, rewrites PTBR
  (a flush) and answers; the caller holds the lock until every answer
  is in, so the freed frames are not handed out before. Adding mappings
  needs none (a TLB holds no empty entries).
- **Page faults** of a thread on a page another thread mapped meanwhile
  just return.

libc's side (os/lib/pthread.c, stdlib.c):

- **Stacks and errno.** A thread's stack is a region of 3^11 = 177147
  trytes aligned to its size, from sbrk (reused after join, never given
  back); its lowest page is a guard page and its top holds the thread's
  block (`struct __pthread`: tid, errno, start routine, keys). So
  `__self()` is sp rounded down to the region plus a constant, and
  `errno` is `*__errno()`, a word in that block. The main thread runs on
  the process stack (sp at or above 3^16 - 256 pages) and has a static
  block. sysret (sys.tas) stores errno through `__errno`.
- **Locks** are words changed only by `__cas` (sys.tas, the CAS
  instruction): 0 free, 1 taken, 2 taken with sleepers (futex), after
  Drepper. malloc/free and stdio (one recursive lock for all streams;
  the getc/putc macros' fast counters stay 0) take them once a second
  thread was made, not before. fork takes both around the call.
- POSIX: pthread_create/join/exit/detach/self/equal, attributes
  (detach state, stack size up to the fixed one), mutexes (normal,
  recursive, error-checking), conditions (with timedwait), barriers,
  once, keys, pthread_atfork; `sysconf(_SC_NPROCESSORS_ONLN)` = the harts.

## Modules

Loadable kernel modules (os/kernel/module.c; examples in os/modules,
installed in /lib/modules):

- **Writing one.** A module is an object compiled against kernel.h. It
  defines `long mod_init(void)` (a negative result refuses the load)
  and may define `long mod_exit(void)` (a negative result refuses the
  unload, e.g. -EBUSY while it is in use). It calls the kernel by name:
  kprintf, frames_alloc, irq_register and the rest.
- **Linking happens in user space**, as Linux 2.4 did it:
  1. `insmod NAME` asks the kernel for memory (modalloc, 61);
  2. it links /lib/modules/NAME.o there with
     `tld -r -b BASE -K /boot/kernel.map -e mod_init`, against the
     running kernel's own symbols;
  3. it hands over the image (modload, 62).

  The kernel copies the image in and calls mod_init. `rmmod NAME`
  (modunload, 63) calls mod_exit and frees the memory. `lsmod` and
  /proc/modules list what is loaded. All three are for root only.
- **The kernel map.** /boot/kernel.map is installed with the kernel;
  `make installkernel` in /usr/src writes it too, so modules always
  link against the kernel that runs.
- **Device IRQs.** `irq_register(n, fn)` gives IRQ n (4 and up: the
  network is 4) to a module's handler. It runs with the kernel lock
  held.
- **Big tables** belong in frames from frames_alloc in mod_init, not in
  the module's bss: insmod links and copies the whole image, bss
  included (inet4.ko keeps its TCP and UDP tables that way).
- **The network** uses tnic.ko (the NIC driver) and inet4.ko (IPv4)
  on top of the core in os/kernel/net.c, on both machines. See
  docs/NET.md.
- **Machines.** On trivm the image is a TRX file; on riscv64 tld -r
  writes the raw bytes from BASE (the first link, which measures the
  image, is made at RAM_BASE: a module's calls into the kernel reach
  2 GiB either way), and the kernel runs FENCE.I before mod_init.

## System calls

`TRAP n` with arguments in r1..r4; the result comes back in r1. A
negative result is `-errno`. The C library wraps each call and sets
`errno`.

| n  | call                         | n  | call                          |
|----|------------------------------|----|-------------------------------|
| 1  | exit(code)                   | 16 | unlink(path)                  |
| 2  | fork()                       | 17 | fstat(fd, st)                 |
| 3  | read(fd, buf, n)             | 18 | kill(pid)                     |
| 4  | write(fd, buf, n)            | 19 | uptime() → ms                 |
| 5  | open(path, flags)            | 20 | poweroff(code)                |
| 6  | close(fd)                    | 21 | lseek(fd, off, whence)        |
| 7  | wait(&status) → pid          | 22 | getcwd(buf, n)                |
| 8  | exec(path, argv)             | 23 | procinfo(slot, info)          |
| 9  | getpid()                     | 24 | setpgid(pid, pgid)            |
| 10 | sbrk(n) → old break          | 25 | tcsetpgrp(pgid)               |
| 11 | sleep(ms)                    | 26 | dup2(old, new)                |
| 12 | dup(fd)                      | 27 | getppid()                     |
| 13 | pipe(fds)                    | 28 | rename(old, new)              |
| 14 | chdir(path)                  | 29 | ioctl(fd, req, arg)           |
| 15 | mkdir(path)                  |    |                               |

Open flags are binary, as in POSIX: `O_RDONLY 0, O_WRONLY 1, O_RDWR 2,
O_CREAT 64, O_TRUNC 512, O_APPEND 1024`.

`struct stat` is nine words: `dev, ino, type, nlink, size, mtime, mode,
uid, gid` (size in trytes, mtime in seconds since 1970). Types: 1 directory, 2 file,
3 device, 4 pipe, 5 symlink, 6 socket.

## Users and permissions

- **Ownership.** Every inode has POSIX permission bits (`rwxrwxrwx`,
  setuid 04000, setgid 02000), an owner uid and a gid.
- **Ids.** A process has real and effective ids. Executing a setuid file
  sets the effective uid. Root (euid 0) passes every check, but still
  needs an x bit to exec.
- **Checks.**

  | operation                          | needs                       |
  |------------------------------------|-----------------------------|
  | open                               | r or w on the file          |
  | exec                               | x on the file               |
  | path lookup                        | x on every directory        |
  | create, unlink, link, rename       | w and x on the parent       |
  | chdir                              | x on the directory          |
  | chmod                              | owner or root               |
  | chown, shutdown, writing /dev/disk | root                        |
  | kill                               | the target's real uid, or root |

- **New files** get `mode & ~umask` (umask 022 by default). `access`
  checks with the real ids.
- **System calls.**

  | n  | call         | n  | call                    |
  |----|--------------|----|-------------------------|
  | 40 | getuid       | 45 | setgid                  |
  | 41 | geteuid      | 46 | chmod(path, mode)       |
  | 42 | getgid       | 47 | chown(path, uid, gid)   |
  | 43 | getegid      | 48 | umask(mask)             |
  | 44 | setuid       | 49 | access(path, mode)      |

  File times and sizes, process groups and *at calls:

  | n  | call                    | n  | call                         |
  |----|-------------------------|----|------------------------------|
  | 50 | ftruncate(fd, len)      | 54 | fchmod(fd, mode)             |
  | 51 | truncate(path, len)     | 55 | wait4-style wait(&st, nohang)|
  | 52 | utime(path, mtime)      | 56 | getpgid(pid)                 |
  | 53 | futimens(fd, mtime)     | 57 | atbase(fd): the next path lookup starts at fd's directory (for the *at calls) |

  `open` takes a third argument, `mode`.
- **Accounts.**
  - `/etc/passwd` has the fields `name:x:uid:gid:gecos:home:shell`;
    the hash lives in `/etc/shadow` (mode 600, the Linux line
    `name:hash:lastchg:min:max:warn:inactive:expire:flag`, aging fields
    empty). An empty hash means no password. libc's `getpwent` hands a
    caller who can read the shadow file (root) the real hash and
    everyone else `x`; `getspnam` (`<shadow.h>`) reads the shadow
    fields directly. A passwd field that is not `x` (an old inline
    hash, `*`, `!`) is used as it is. Hashes come from the libc `crypt`
    (os/lib/crypt.c; on riscv64 a native 64-bit SHA-512):
    SHA-512-crypt (`$6$salt$...`, 5000 rounds, about two seconds on
    trivm), the format glibc systems use; the old `tri1$` hashes
    still verify, and `passwd` replaces them.
  - `/etc/group` is `name:x:gid:members`.
  - A login shell (`login` starts it as `-sh`) reads `/etc/profile`,
    then `~/.profile`. The default profile sets a coloured `PS1`
    (`\u@\h:\w\$`, bash escapes). Interactive `sh` edits lines in raw
    mode: Tab completion of commands, paths and `$variables` (Tab Tab
    lists), Up/Down history saved in `~/.sh_history`, and emacs keys;
    `help` lists them.
- **Logging in.** init runs `/sbin/login`. Writing a user name to
  `/etc/autologin` skips the prompt; the tests use this.
- **Commands.** `su` and `passwd` are setuid root. Also available: `id`,
  `whoami`, `chmod`, `chown`, `chgrp`, `adduser`, `uname`, `hostname`.

Exit status from `wait`: `code` for a normal exit, `-signal` style
negative values for a killed process (`-9` kill, `-11` fault).

## Files

Files hold trytes. A text file stores one character (Unicode codepoint)
per tryte; binary files (executables) store words as three trytes, low
tryte first. Reading a directory returns its raw 27-tryte entries.

Devices: `/dev/console` (major 1) is the terminal. In canonical mode it
has a line discipline: echo, backspace, `^U` kills the line, `^D` ends
input, and `^C` interrupts the foreground process group (set with
`tcsetpgrp`).

`ioctl` supports `TCGETS`, `TCSETS`, `TCSETSW`, `TCSETSF`,
`TIOCGWINSZ`, `TIOCSWINSZ`, `TIOCSCTTY`, `TIOCNOTTY`, `TIOCGPGRP`,
`TIOCSPGRP` and `FIONREAD` on terminals, with Linux numbering and flag
values (`<termios.h>`, `<sys/ioctl.h>`), and `FIONBIO` on any file.
The kernel honours `ISIG`, `ICANON`, `ECHO`, `ICRNL`, `VMIN`/`VTIME`
and, on ptys, `OPOST`/`ONLCR`. A `VTIME` read times out through the
process's sleep deadline. `/dev/null` is major 2. `/dev/log` is not a
device but syslogd's AF_UNIX datagram socket (mode 666), there only
while syslogd runs ("Kernel log, sysctl, statfs").

`more [FILE...]` pages files, or standard input with no arguments; keys
come from `/dev/tty`, so `ls -l /bin | more` works. The window size is
read with `TIOCGWINSZ`, with one row reserved for a reverse-video prompt
showing the name, percentage for regular files, and `(END)` at EOF.
Space/f advances a page, Enter/j a line, b/k goes back a page, g/G goes
to the start/end, /text searches forward, n repeats, :n/:p changes files,
h shows keys and q quits. Lines wrap, tabs use eight-column stops,
control characters are displayed as caret notation, and code points that
could break the terminal (bidi and zero-width characters, U+2028/2029,
U+FEFF, negative trytes) are shown as dim `<U+XXXX>`. Search matches
literal displayed text. Input is cached in memory as needed for backward
movement; G and an unsuccessful search read to EOF. Redirected output is
copied unchanged, without paging. Exit and ^C restore the terminal modes.

The same program is also installed as `less`, which adds the usual
options and keys when run under that name: -N shows line numbers, -S
chops long lines (Left/Right scroll sideways), -i makes search
case-insensitive, +/text starts at the first match and +N at line N.
Up/Down/Left/Right, PgUp/PgDn and Home/End move, ?text searches
backward, n/N repeat the search in the same or the opposite direction
with matches in reverse video, and F follows a growing file like
`tail -f` until ^C. less does not quit at the end of the last file;
q quits.

### Record locks

`fcntl(fd, F_GETLK | F_SETLK | F_SETLKW, struct flock *)` (os/kernel/flock.c),
POSIX's advisory record locks, with Linux's values: `F_GETLK` 5,
`F_SETLK` 6, `F_SETLKW` 7; `l_type` `F_RDLCK` 0, `F_WRLCK` 1, `F_UNLCK`
2; `struct flock { short l_type, l_whence; off_t l_start, l_len; pid_t
l_pid; }` (`<fcntl.h>`).

- A lock belongs to a process and a file (its inode, whatever
  descriptor set it) and covers the units `[l_start, l_start + l_len)`
  from `l_whence` (`SEEK_SET`, `SEEK_CUR`: the descriptor's offset,
  `SEEK_END`: the size); `l_len` 0 runs to the end and beyond, a
  negative `l_len` ends at `l_start`. The units are the file's: trytes
  on trivm, bytes on binary machines. Locks may lie past the end.
- Shared (`F_RDLCK`, the descriptor must be readable) locks of several
  processes may overlap; an exclusive one (`F_WRLCK`, writable) conflicts
  with any other process's lock on the same units. A process has one
  lock on a unit: a new lock or `F_UNLCK` replaces what it covers of
  the process's own, so ranges split and touching ranges of a type
  merge.
- `F_SETLK` fails with EAGAIN on a conflict; `F_SETLKW` sleeps until
  the conflicting lock goes and the call restarts ("Blocking =
  restart": a signal does not end the wait, the call restarts after
  the handler), or fails with EDEADLK when the holder is itself waiting
  for a lock the caller holds. `F_GETLK` reports the first conflicting
  lock (`l_whence` `SEEK_SET`, the holder in `l_pid`), or sets `l_type`
  to `F_UNLCK`.
- Closing any descriptor of the file releases all the process's locks
  on it (POSIX's rule, even when another descriptor stays open); exit
  and exec's `FD_CLOEXEC` closes do the same. A child does not inherit
  its parent's locks.
- The locks are a table growing in chunks (ktab.c), up to
  `kernel.maxlocks` (sysctl, default 4096; ENOLCK beyond);
  `kernel.nlocks` counts them.
- Not done: mandatory locks, `flock()`, open file description locks
  (`F_OFD_*`), a timeout for `F_SETLKW`.

### Pseudo-terminals

On binary machines, both ends pass UTF-8 bytes through the line
discipline. On trivm the slave uses trytes and the master uses the
UTF-8 byte view.

os/kernel/pty.c. `/dev/pty0..7` are the masters (major 6), `/dev/pts/0..7`
their slaves (major 7); libc's `openpty` finds a free pair (opening a
master in use gives EBUSY). The slave is a terminal like the console,
with the same line discipline (tty.c). The master is the other end:

- What the master writes is the slave's input (echo, ^C, lines); what
  the slave writes, after OPOST/ONLCR, and the echo are what it reads.
- **On trivm**, the master side is bytes and the slave side is
  characters, in the byte view of `<tbytes.h>`: the master reads the UTF-8 of each character
  (a tryte v >= 0 is U+v; v < 0 the 4-byte UTF-8 of U+10000-v) and its
  UTF-8 becomes characters. A sequence split between two calls is kept
  for the next one; a byte that starts no valid sequence is a character
  of its own value. So an sshd or a terminal emulator passes bytes and
  programs on the slave see characters, as on the console.
- Closing the master hangs the slave up: its reads return 0, its writes
  EIO, and the session's leader and foreground group get SIGHUP. When
  every slave file is closed the master reads 0.
- `TIOCSWINSZ` on either side sets the window size and sends SIGWINCH
  to the foreground group; termios calls on the master work on the
  slave's modes, as on Linux.

### Sessions and controlling terminals

Every process starts in session 0 with the console as its controlling
terminal. `setsid()` (66) makes the caller the leader of a new session
and process group with no terminal (EPERM for a group leader). A
session leader without a terminal that opens a pty slave (without
`O_NOCTTY`) or calls `TIOCSCTTY` on one takes it as its controlling
terminal; `/dev/tty` (major 8) is the caller's controlling terminal
(ENXIO without one). The foreground process group belongs to each
terminal: `tcsetpgrp(fd, pgid)` (25, with the fd) sets it for the
terminal of fd, which must be the caller's. When a session leader with
a pty exits, the terminal's foreground group gets SIGHUP and the
session loses the terminal.

## Disk layout (TFS)

One block = one sector = 729 words = 2187 trytes.

```
 block 0        boot block (<sys/boot.h>): magic 4782969; words 1..5
                the active kernel (start block, slot blocks, words,
                load address, entry); 6 the superblock's block;
                7 format (2); 8 active slot; 9 tries; 10 tries limit;
                11 generation; from 27 two slot records of 27 words
 1 .. 486       kernel slot A (raw words)
 487 .. 972     kernel slot B
 superblock     magic 1594324, total blocks, inodes, inode start,
                inode blocks, bitmap start, bitmap blocks, data start
 inode blocks   27 inodes of 27 words each per block
 bitmap         one tryte per block: 0 free, 1 used
 data blocks
```

Inode (27 words): `type, nlink, size, mode, uid, gid, mtime, rdev,
direct[16], indirect, double indirect, triple indirect`. `rdev` is a
device's `major * 81 + minor`. Types on disk: 1 directory, 2 file, 3
device, 5 symlink, 6 socket (a unix-domain socket's name, no blocks;
docs/NET.md). An indirect block holds 729 pointers, so
a file has 16 + 729 + 729^2 + 729^3 blocks at most (about 8.5 * 10^11
trytes; the disk is the real limit). One walk in fs.c (and tfscore.h)
serves every level: finding a block, freeing a tree, cutting a file
short. Inode 1 is the root directory. A directory entry is
27 trytes: inode number (one word) and a NUL-padded name of up to 23
characters. Every directory has `.` and `..`.

The host tool `tfs` creates and fills images (`docs/TOOLCHAIN.md`);
`tfs grow IMG N` enlarges one, and `./trinix.sh --disk N` does it for
out/disk-trivm.img. Magic 1594323 was the first layout (17 direct blocks and
one indirect, 1.6M trytes a file); trinix.sh moves such an image aside
as out/disk-trivm.img.old and makes a new one.

**The binary TFS** (trinix on riscv64, docs/ARCH-PORT.md): the same
logical layout in bytes and 8-byte little-endian words, with its own
magic. A block is 4096 bytes (one constant: machine.h's `BWORDS` 512,
tools/tfscore.h's `BW` under `TFS8`), one sector of trivm's RV64 disk. Block 0 is
the same boot block as trivm's (<sys/boot.h>, in 8-byte words): kernel
slots A and B of 128 blocks each from block 1, holding the kernel's
ELF file in words, with their checksums, the active slot and the
tries; the superblock follows the slots (block 257; magic
`0x38534654`, "TFS8" on disk, then the same eight words and the clean
flag); inodes are the same 27 words (216 bytes, 18 to a block);
the bitmap is a byte per block; an indirect block holds 512 pointers;
a directory entry is 32 bytes (an inode number, 24 bytes of name).
fs.c reads it unchanged through `WORD`, `BWORDS` and `BSIZE`. `tfs
mkfs8 IMG BLOCKS INODES [KERNEL.elf]` makes one (the kernel in slot A);
tfs recognises such an image by its first word and then does kernel
and boot (tools/tfsboot.h, as on trivm), mkdir, mknod, put (bytes as
they are), chmod, chown, cat, getb, ls, fsck and grow on it (tools/tfs8.c: the code of
tfscore.h, tfsck.h and tfsgrow.h compiled with `TFS8`, linked into tfs
beside the same headers compiled for trivm's TFS). /sbin/fsck on
riscv64 is tools/fsck.c built with the same layout.

## Limits

No small fixed limits on descriptors and connections: each process has
RLIMIT_NOFILE, the system has tunables (sysctl), and the tables behind
them grow when they are needed.

- **RLIMIT_NOFILE** (os/kernel/fd.c), per process and shared by its
  threads: soft 256, hard 4096 by default, inherited by fork and kept
  by exec. `getrlimit`/`setrlimit` (`<sys/resource.h>`; system call 76,
  `rlimit(res, new, old)`, where new and old point to `{cur, max}` or
  are 0). The soft limit is at most the hard one (EINVAL); anyone may
  lower the hard limit, only root raise it, and never above `fs.nr_open`
  (EPERM; RLIM_INFINITY is above it). The soft limit is checked where a
  descriptor is handed out: open, dup, pipe, socket and accept fail with
  EMFILE beyond it, dup2 to a descriptor at or above it with EBADF,
  `fcntl(F_DUPFD)` from one with EINVAL. Descriptors already open above
  a lowered soft limit stay usable. `sysconf(_SC_OPEN_MAX)` and
  `getdtablesize()` give the soft limit, and poll() takes at most that
  many descriptors (EINVAL, as on Linux). `<sys/param.h>`'s NOFILE is
  the default, 256; `<sys/select.h>`'s FD_SETSIZE is 1024.
- **RLIMIT_CORE** is on or off: a soft limit of 0 turns the process's
  core dumps off, anything else on; the hard limit reads as unlimited.
  The other resources read as unlimited and setting them does nothing.
- **The descriptor table.** Its first 32 slots are inside the process's
  `struct tgroup`; a descriptor beyond them moves the table to frames
  (546 slots a frame: a word for the file, a tryte for FD_CLOEXEC),
  which grow the same way and are freed when the process ends.
- **The kernel's tables** of open files, in-core inodes, pipes and
  sockets grow in chunks of frames (os/kernel/ktab.c) and never shrink
  or move, so pointers into them stay valid. `kernel.maxfiles` (default
  8192, at most 65536) caps the open files: beyond it open, pipe,
  socket and accept fail with ENFILE, except for root (as on Linux, so
  root can still raise it). Lowering it below `kernel.openfiles` only
  refuses new files. Inodes, pipes and sockets have no limit of their
  own (each is held by an open file); a pipe's buffer is a frame of its
  own, taken when the pipe is made.
- **TCP:** `net.inet4.tcp.max_conns` (default 256) and
  `net.core.somaxconn` (128), see docs/NET.md.
- `ulimit` in sh shows and sets them: `ulimit -n [N]`, `-Hn`, `-Sn`,
  `-c`, `-a` (as bash: without -H or -S a new value sets both).
- `/proc/<pid>/limits` shows them as Linux does.

## Kernel log, sysctl, statfs

- **Kernel log.** Everything the kernel prints (boot, crashes, core
  dumps, sysctl changes) also goes into a ring of the last 13122
  characters, each line stamped with the uptime. `/proc/kmsg` reads it,
  and so does `dmesg` (`-c` also clears it, `-C` only clears; root).
- **System log.** Enable it with `service syslogd enable` and start it
  with `service syslogd start`. The foreground daemon receives local
  datagrams at `/dev/log` from any user. It appends UTC timestamps,
  numeric syslog priorities and messages to `/var/log/messages` (mode
  0600 on creation). Embedded control characters are replaced by spaces.
  The caller supplies the tag and priority. They do not authenticate a
  sender. Set `syslogd_flags="-o /path/to/log"` to change the destination.
  Put it in a directory controlled by the service administrator.
  The default threshold is `notice`. Set `-l info` to include HTTP
  access records or `-l warning` to keep warnings and more severe
  events. HTTP server errors use `err`; access records omit the query.
  The log rotates before a record would take it over 1000000 file
  units (trytes on trivm, bytes on riscv64), keeping four numbered
  archives, newest first. `-s SIZE` changes the limit (0 disables
  automatic rotation), and `-n COUNT` sets the retained generations
  from 1 to 9. Lowering the count leaves any older files for the
  administrator to remove. A single record may exceed the size limit.
  Send SIGUSR1 to the pid in `/var/run/syslogd.pid` to rotate on
  demand using the same archives. The sample `/etc/crontab` uses
  this for daily rotation. To use an external rotation tool, rename
  the active log and signal SIGHUP to reopen it. A failure leaves the
  old log open. SIGTERM stops the daemon: it removes its socket, then
  writes what was queued. At start it removes what a rotation cut
  short left behind (a `.syslog.XXXXXX` directory, an archive `.1`
  that is still the live log).
  `syslogd -c` checks whether the local socket accepts connections.
- libc sends one datagram per `syslog()` call; a full queue (at most
  64 datagrams) gets a few tries over 50 ms. Any user may send, so
  one who floods the queue can crowd out others' records (root's then
  go to the kernel log, below) or fill the archives. `openlog()` sets the
  ident and facility. `LOG_PID` adds the pid, `LOG_PERROR` copies
  to stderr and `LOG_CONS` attempts console output if delivery
  fails. `setlogmask()` filters at the caller by severity. A record
  from root (`login`, `su`) that syslogd does not take (it is not
  enabled, or not started yet) goes into the kernel log instead, so
  `dmesg` shows it. Other users' records never enter the kernel ring,
  where they could push out the kernel's own messages.
- **sysctl.** `/proc/sys/<group>/<name>`, where groups nest
  (`net.core.somaxconn` is `/proc/sys/net/core/somaxconn`), and the
  `sysctl` command (`sysctl -a`, `sysctl name`, `sysctl name=value`;
  os/kernel/sysctl.c has the table). A number out of range is EINVAL.
  Writable by root:

  | name | meaning |
  |------|---------|
  | `kernel.hostname` | the host name (`hostname`, `sethostname`; set from /etc/hostname at boot) |
  | `kernel.core_dumps` | 0 turns core dumps off |
  | `kernel.core_pattern` | the core file name: `%p` pid, `%e` program, `%u` uid |
  | `kernel.printk_console` | 0 keeps kernel messages off the console (still logged) |
  | `kernel.bootok` | 1: the system is up (init writes it); a kernel slot on trial becomes good |
  | `kernel.maxfiles` | open files in the system at most (8192; 1..65536; "Limits") |
  | `fs.nr_open` | the most a hard RLIMIT_NOFILE may be (4096; 1..65536) |
  | `net.core.somaxconn` | listen()'s backlog at most (128; 1..65535) |
  | `net.inet4.tcp.max_conns` | TCP connections at most (256; 1..2187; docs/NET.md) |

  Read-only: `kernel.ostype/osrelease/version/pid_max/hz/bootargs`,
  `kernel.bootslot` (the kernel slot booted: A, B, or - on an old disk),
  `kernel.openfiles` (open files now), `net.inet4.tcp.conns` (TCP
  connections now),
  `vm.page_size/pages/free_pages`, `fs.block_size/blocks/free_blocks/
  inodes/free_inodes`.
- **System calls.** 58 `klog(op, buf, n)`: 1 clears the log (root), 2
  appends a line. 59 `statfs(path, st)`: five words, block size in
  trytes, data blocks, free blocks, inodes, free inodes; libc wraps it
  as `statvfs`, which `df` uses.

## Crashes and core dumps

A process killed by a fault, or by SIGQUIT, SIGILL, SIGABRT, SIGFPE or
SIGSEGV with the default action, leaves a core file named by
`kernel.core_pattern` (`core` in its working directory), or
`/tmp/core.<pid>` when that is not writable. The
console message names the file. The format is described in
`os/kernel/core.c`: registers, cause, fault value, the machine (header
word 37, 3^9 for trivm; word 75 on riscv64, whose registers include
f0..f31 and fcsr), program path and all writable pages.

`tdb` reads it (and refuses a core whose machine word is neither 0, as
in cores from before that word, nor trivm's):

| command | shows |
|---------|-------|
| `tdb [core [program]]` | signal, registers, a backtrace with symbols |
| `tdb core x ADDR\|SYMBOL [N]` | N words of memory |
| `tdb core sym ADDR\|SYMBOL` | the symbol at an address, or the reverse |
| `tdb core heap` | libc's free list |
| `tdb core find VALUE` | the addresses holding a word |

Symbols come from the table tld appends to every program (see
TOOLCHAIN.md). With `MALLOC_CHECK=1` in the environment, libc's
allocator checks itself: canaries after each block, freed blocks
poisoned and never reused, and the free list walked on every call. A
violation aborts, so it too leaves a core.

## /dev and /proc

`/dev` holds the following devices:

| device              | major | notes                                    |
|---------------------|-------|------------------------------------------|
| console, tty        | 1     |                                          |
| null                | 2     |                                          |
| zero                | 3     |                                          |
| random, urandom     | 4     | ChaCha20, rekeyed from the host's entropy (ENTROPY register) on every read; bytes 0..255 (random.c) |
| disk                | 5     | raw trytes, so block b starts at b·2187; only root may write |
| pty0..pty7          | 6     | pseudo-terminal masters (bytes)          |
| pts/0..pts/7        | 7     | their slaves (terminals)                 |
| tty                 | 8     | the caller's controlling terminal        |

`kinstall` uses `/dev/disk` to write a new kernel into a kernel slot
(see "Kernel slots A and B").

`/proc` is a directory on disk whose contents the kernel generates (see
`procfs.c`):

- in the style of Linux:
  - `cpuinfo` (word size, page size, FPU, measured MIPS, the boot
    BogoMIPS, the host CPU the emulator runs on; the machine's lines
    come from arch/trivm/mdev.c);
  - `meminfo` (in trytes);
  - `loadavg`, a 5-second exponential average as in Linux;
  - `stat`, where busy ticks are split into user and system by the
    CPU's instruction counters, because the kernel runs with IRQs off;
  - `interrupts`, `uptime`, `mounts`, `partitions`, `filesystems`,
    `devices`;
- `version` holds the release and the build id `#<commits> <hash>
  <date>` from `os/kernel/version.h`, which `make` generates from git
  (`+` marks uncommitted changes); libc `uname()` reads it;
- `self`, a symlink to the caller's pid;
- `bootinfo`, what the firmware handed over (see "Boot information");
- `<pid>/status`, `<pid>/cmdline`, `<pid>/limits` (as Linux's, for
  RLIMIT_CORE and RLIMIT_NOFILE), the `<pid>/cwd` symlink and
  `<pid>/fd/<n>` symlinks.

Virtual inode numbers start at 3¹³ and never touch the disk: 3¹³ +
pid·3¹¹ + kind, where kinds from 729 on are the descriptors (729 + n),
so every descriptor up to fs.nr_open's cap has one. A directory is read
from the entry at the offset asked for, so a long `fd/` lists whole.

## More system calls

| n  | call                         | n  | call                          |
|----|------------------------------|----|-------------------------------|
| 30 | link(old, new)               | 35 | sigaction(sig, handler, tramp)|
| 31 | symlink(target, path)        | 36 | sigreturn()                   |
| 32 | readlink(path, buf, n)       | 37 | alarm(sec)                    |
| 33 | lstat(path, st)              | 38 | pause()                       |
| 34 | time() → seconds since 1970  | 39 | poll(fds, n, timeout_ms)      |
| 61 | modalloc(trytes)             | 64 | socketcall(n, args)           |
| 62 | modload(&req)                | 63 | modunload(name)               |
| 71 | thread_create(pc, sp, ctid)  | 72 | thread_exit()                 |
| 73 | futex(addr, op, val, ms)     | 74 | gettid()                      |
| 75 | guard(va, on)                |    |                               |

The power-off call (20) is `poweroff(code)` in libc: `shutdown` is the
socket call. socketcall carries every socket call, as on Linux/i386:
n = 1 socket, 2 bind, 3 connect, 4 listen, 5 accept, 6 getsockname,
7 getpeername, 11 sendto, 12 recvfrom, 13 shutdown, 14 setsockopt, with
up to six words of arguments at args (docs/NET.md).

`exec` takes up to 256 arguments and 64 environment strings, 19683
trytes of strings in all (`ARG_MAX`). It takes `envp` as its third argument and starts the program with
argc, argv and envp on the stack. Files beginning with `#!` run their
interpreter.

Signals:

- A handler runs on the user stack. Its frame is the saved trap frame,
  with the signal number as the argument, and `lr` points to the libc
  trampoline (`TRAP 36`).
- Blocking calls restart after a handler returns.
- Default actions terminate the process, except for SIGCHLD, SIGCONT and
  SIGWINCH, which are ignored.

Descriptors, sessions and ids (os/kernel/sysproc.c):

| n  | call                         | n  | call                          |
|----|------------------------------|----|-------------------------------|
| 65 | fcntl(fd, cmd, arg)          | 68 | setresuid(r, e, s)            |
| 66 | setsid()                     | 69 | setresgid(r, e, s)            |
| 67 | getsid(pid)                  | 70 | corelimit(on): RLIMIT_CORE on/off, -1 asks |
|    |                              | 76 | rlimit(res, new, old): getrlimit/setrlimit ("Limits") |

- fcntl: `F_DUPFD`, `F_GETFD`/`F_SETFD` (`FD_CLOEXEC`: closed by exec;
  `O_CLOEXEC` at open), `F_GETFL`/`F_SETFL` (`O_NONBLOCK`, `O_APPEND`).
  `O_NONBLOCK` makes a read or write that would wait return EAGAIN, on
  pipes, terminals, ptys and sockets. `F_GETLK`/`F_SETLK`/`F_SETLKW`:
  record locks ("Record locks").
- Every process has saved set-user and set-group ids (set by exec);
  `-1` leaves an id as it is, and a process that is not root may take
  only its real, effective or saved id. seteuid, setreuid and friends
  are libc over these. The kernel checks permissions with the effective
  gid alone; libc's getgroups reads /etc/group, and initgroups has
  nothing to set.
- libc's `select()` is poll() underneath (a hangup counts as readable).
- init ignores signals it has no handler for.
