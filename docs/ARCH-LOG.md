# ARCH-LOG.md: what the steps of docs/ARCH.md did

One section per finished step: what changed, deviations from the plan,
and the evidence. The plan and the steps still to do are in ARCH.md.
Steps 0, A, B and F are here; step C (libc) is in docs/ARCH-LOG-LIBC.md.

## Step 0.2: the clang syntax check

- **Done (2026-11-27)**, wider than planned: `make archcheck`
  (tests/arch/clang.sh), part of `make test-quick` and of `make test`
  (suite `arch`, about 3 s).
  - **What it parses:** every file trc compiles in the build: kernel,
    modules, the BIOS, libc, programs, ports and the guest toolchain,
    684 files. The list and each file's `-I`/`-D` flags come from
    `make -Bn buildkernel buildworld`, so nothing is listed twice.
  - **How:** `clang -fsyntax-only --target=riscv64-unknown-elf
    -ffreestanding -nostdinc` (the host target when clang lacks
    riscv64), `-D__trinix__` without `__trivm__`, so the OS paths are
    checked and the ternary ones are not. tests/arch/trc-compat.h
    declares the builtins and trc's `__uint8`/`__uint16`. Errors only,
    plus the four warnings newer clang makes errors (implicit function
    declarations, implicit int, int conversions, function pointer
    types), so older clang gives the same answer.
  - **A clang that fails without an error in a file** (a bad flag, a
    crash) fails the check, whatever the allowlist says.
  - **The allowlist:** tests/arch/clang-allow.txt keys an error by its
    file and message (no line numbers, so edits elsewhere do not
    disturb it) and gives the reason and the step that removes it. A
    new error fails; an entry no longer seen is reported.
  - **No arch/null/machine.h yet:** it comes with B2. The check defines
    `__trinix_archcheck__` for it.
  - **Findings: 33 errors, 33 entries.** None is a guard problem.
    - 16 are qsort and bsearch comparators: libc declares
      `int (*)(void *, void *)`, the callers use `const void *` (C5).
    - 5 more are libc prototypes without `const`: libtomcrypt
      redeclares memcmp, memcpy, qsort and strcmp; sbase grep mixes
      `strstr` with its own `strcasestr` (C5).
    - 11 are functions used without their header or before their
      declaration, which trc accepts: fs.c `bmap` (2, B8); glob.c
      `snprintf`, posix.c and stdlib.c `kill`, unix.c `_ioctl` (2)
      (C5); passwd.c `chmod`, tnn.c `uptime` (D1); dropbear's
      `strncasecmp`, which glibc's <string.h> declares and ours does
      not (C5).
    - 1 is scantest.c's `"\x43f"`, a code point in a char (D1).
  - The crypto port's 214 `dbmalloc.h` errors in the first trial run
    were the guard that 0.3 fixed.

## Step 0.3: the OS and the machine in the ports

- **Done (2026-11-27).** trc predefines `__trinix__`. Moved to
  `__trinix__`: pdpmake `-j`; sbase rev.c and tar.c (pipe reads, the
  compressor wait); neatvi cursor keys and no AF_UNIX; deco never
  listing "."; tls `uptime()`; gzip's missing gz* API; bzip2's full
  buffering of stdout (split out of the tbytes block); crypto's
  standalone build (libc's allocator instead of dbmalloc,
  tomcrypt_dropbear.h's SHA-1 and ChaCha20 PRNG, curve25519.c and
  ltc_prng.c without dropbear's includes, zeromem). It is keyed on
  `__trinix__` in the headers, so crypto, tls and dropbear agree.
  A third class showed up: trc's own limits (no anonymous unions in
  tomcrypt_prng.h, the MP_HAS stubs in tommath_private.h) are now
  under `__TRC__`, since a retargeted trc keeps them. tls.h's pragma
  is under `__trivm__`. Everything else stays `__trivm__`: code
  points in `char`, the byte view, trit arithmetic, `#pragma trc`, the
  urandom fold. Not touched (not ports): os/lib/tygc.c (`_data`,
  `_end`, the stack top from argv), tyrt.c and tryton.h (builtins),
  tools/wio.h, tas.c, tld.c (tld's `chmod` of its output is an OS
  matter, `__trinix__` when tools/ is next).
- **Evidence:** every .tas, .o, .a and .trx under out/os, rebuilt from
  an empty out/os, equals the build before: 1546 files, 5 differ.
  Those are procfs.tas/.o (the dirty flag in version.h; compiled
  against the old version.h, procfs.tas is identical) and the guest
  trc (main.tas/.o, trc.trx: its source gained the predefine).

## Step A1: build plumbing

- **Done (2026-11-27).** What changed:
  - **install.sh** copies os/{kernel,lib,bin,sbin,tests,boot} and
    tools/ as whole trees (sorted `find`, directories made as they
    come) and os/include as /usr/include. It no longer lists a file or
    a subdirectory.
  - **The Makefile** keeps `KERN_C` and `LIBC_C` as names (deviation:
    no paths in them) and derives `LIBC_SRC`, `CRT0_SRC` and
    `KERN_SRC`: source paths in link order, each name found as
    NAME.tas or NAME.c in the first of the listed directories. The
    asm members are `LIBC_ASM`; the guest tools are `SELF_C` plus
    `TRC_SRC`. A name without a source stops make.
  - **gensrcmk.sh** takes those lists in the environment and writes a
    rule per source: the /usr/src path is the repository path without
    `os/`, the object is named by basename (it stops on a duplicate
    basename), and the prerequisites are the `"quoted"` includes the
    source reaches. sys, fpu, crt0, string_s, tlm_s, entry, rt and
    the tools are no longer named in it.
  - **tfconv.c** is built inside from tools/trc/tfconv.c; the copy in
    /usr/src/lib is gone. /usr/src/tools now also holds tfs.c and
    tfsboot.h (the whole tree; nothing builds them inside).
  - **tests:** selfhost.sh finds math.c and stdlib.c under os/lib and
    passes their /usr/src paths in; tests/cc and tests/net find the
    trc runtime (rt.c, rt64.c, fp.c) under os/lib.
- **Evidence:** the same 1546 files as in 0.3, with the same 5
  differences (all from 0.3), and the same objects and generated
  /usr/src/Makefile rules up to their order and header prerequisites.
  A trial move of os/lib/math.c to os/lib/arch/trivm/ needed only a
  Makefile edit (that directory in libc's search list and a pattern
  rule `$(OSO)/lib/%.tas: os/lib/arch/trivm/%.c`). libc.a stayed
  identical, the selfhost suite passed and found
  /usr/src/lib/arch/trivm/math.c, and the arch check passed. The
  trial was reverted.
- **For B1 and C1:** a move adds its directory to the `srcof` list
  and a pattern rule in the Makefile. The scripts stay as they are.

## Step B1: the machine's files move

- **Done (2026-11-27).** `git mv` of os/kernel/entry.tas to
  os/kernel/arch/trivm/, os/modules/tnic.c to os/modules/arch/trivm/,
  os/boot/bios.c and start.tas to os/boot/trivm/; the moved files were
  touched afterwards (ARCH.md B1).
- **The Makefile:** `KERN_SRC` searches os/kernel/arch/trivm after
  os/kernel; pattern rules build `$(OSO)/kernel/%.o` and `%.tas` from
  os/kernel/arch/trivm and `$(OSO)/boot/%` from os/boot/trivm (objects
  stay flat). Modules come from two lists, `MODS` (os/modules) and
  `MODS_MD` (os/modules/arch/trivm), with one static pattern rule each
  and a shared recipe: make 3.81, the one macOS ships, takes the first
  pattern rule that applies rather than the most specific one, so a
  second plain pattern rule for modules would race the generic
  `$(OSO)/%.o` rule.
- **Nothing else needed a change:** install.sh copies the trees and
  out/os/modules/*.o; gensrcmk.sh writes
  `$(O)/kernel/entry.o: kernel/arch/trivm/entry.tas`; the arch check
  takes its file list from `make -Bn`.
- **Evidence (tests/arch/sameimage.sh, new in this step):** 1559 files
  compared, 3 differ, none on one side only. bios.tas and tnic.tas
  differ only in their first line, the comment
  `; generated by trc from os/boot/trivm/bios.c`; src.mk in the
  entry.o rule above. Every object, libc.a, every .trx, kernel.trx,
  bios.trx and kernel.map are identical.

## Step B2: machine.h, the frame's names, WORD

Three commits, each the same image.

- **machine.h (done 2026-11-27).** os/kernel/arch/trivm/machine.h has
  the MMIO map and `MMIO()`, the EXC_* and IRQ_* numbers, PAGE, NPAGES,
  PTFRAMES, USTACK_TOP, USTACK_MAX, UTEXT, ESTAT_USER, NCPU and
  KSTACK_PAGES, moved out of kernel.h unchanged. kernel.h picks it by
  `__trivm__`, or os/kernel/arch/null/machine.h under
  `__trinix_archcheck__`, else `#error`. The null header gives the
  same names with an LP64 machine's values (PAGE 4096 and so on) and
  placeholder register numbers, which go with B3. The prototypes of
  entry.tas (cas, wfi, halt_machine, ap_entry, kstack_tops) stay in
  kernel.h until B6 renames them.
  - **Deviation:** the archcheck line comes before any binary machine
    in the dispatch (clang defines `__riscv` in the check), and there
    is no riscv64 line yet.
  - The Makefile adds os/kernel/arch/*/*.h to the headers of the kernel
    and the modules.
  - **Evidence:** 1559 files compared, only src.mk differs: every
    kernel object's prerequisites now list the two machine.h files
    (gensrcmk.sh follows quoted includes without evaluating `#if`).
- **The frame's names (done 2026-11-27).** machine.h names the slots
  of `struct proc`'s `tf[]`: `TF_WORDS` 29, `TF_NREGS` 27 (r0..r26),
  `TF_A1`..`TF_A4`, `TF_SP`, `TF_FP`, `TF_LR`, `TF_PC` (EPC), `TF_ST`
  (ESTAT), and `TRAP_LEN` 3, the TRAP instruction that a restart steps
  back over (proc.c sleep_on) and msleep and pause step past (trap.c).
  core.c, exec.c, proc.c, signal.c, thread.c and trap.c use them; no
  `tf[` with a number is left. sigreturn's `saved[28] - 12` is
  `saved[TF_ST] - ESTAT_USER`.
  - **Evidence:** 1559 files compared, none differs. A first try wrote
    sigreturn's loop as `i <= TF_PC`; that is the same loop but trc
    compiles it as `CMPI 27, B le` instead of `CMPI 28, B lt`, and the
    check caught it. It is `i < TF_PC + 1` now.
- **WORD (done 2026-11-27).** machine.h defines `WORD` 3 (a bare
  literal, not `sizeof(long)`, so it folds like the 3 it replaces). 46
  lines in 14 files use it: the word copy of kmemcpy and kmemset; the
  alignment checks of fetchword, futex and thread_create; pt_get and
  pt_set; poison; ktab's chunk directory (`PAGE / WORD`); a directory
  entry's name at `de + WORD` (fs.c, sysfile.c, procfs.c); the copies
  of one `long` to and from user space (wait status, the thread id,
  ctid, FIONBIO, TIOCGPTN, the tty's foreground group); the exec
  stack; the TRX header (`TRX_HDR`, 8 words, in exec.c) and segment
  sizes; the core header; the signal frame; poll's three-word pollfd.
  - **Classified by hand:** the other 3s are not word sizes (pollfd's
    field indices, the ESTAT trit, the logo, `{ sizeof(struct file), 3
    }` = frames a ktab chunk, the restart's `TRAP_LEN`).
  - **Folding:** trc folds a constant only when it stands alone, so
    composite sizes are parenthesized: `(x->used + (WORD - 1)) / WORD`,
    `at * (3 * WORD)`. Written left to right (`at * 3 * WORD`) they
    would compile to two multiplications.
  - **Evidence:** 1559 files compared, none differs.
  - **Two more, found after B7** by a sweep for 6, 12 and 18 as byte
    counts: pipe()'s two descriptors (sysfile.c) and a core segment's
    two-word header (core.c) are `2 * WORD` now, again the same image.

## Step B3: devices behind names, bootinfo for memory and harts

- **The accessors (done 2026-11-27).** The 53 lines with `MMIO()` in
  the generic kernel (52 in .c files and kernel.h's `BKL_HELD`) became
  `arch_*` calls, macros in os/kernel/arch/trivm/machine.h:
  - devices: `arch_cons_putc`, `_getc`, `_rows`, `_cols`;
    `arch_clock_ms`, `arch_epoch`, `arch_timer_start`;
    `arch_irq_pending`, `arch_irq_ack`; `arch_disk_io(cmd, blk, buf)`
    (sector, buffer, command, then the status: one comma expression)
    and `arch_disk_blocks`; `arch_entropy`; `arch_instret`,
    `arch_uinstret`, `arch_idle_ms`; `arch_mon_hint(nproc, nfree)`;
    `arch_hostinfo_rewind`/`_getc`, `arch_bootargs_rewind`/`_getc`,
    `arch_memsize`;
  - wider than planned (the names B4-B6 will own): `arch_trap_cause`,
    `_value`, `_status`; `arch_pt_load`, `arch_pt_switch` (PTLEN and
    PTBR), `arch_pt_current`, `arch_tlb_flush`; `arch_hartid`,
    `arch_nharts`, `arch_ipi`, `arch_start_hart(h, pc)`,
    `arch_set_frame`.
  - **Deviations from the interface sketch in ARCH.md:** finer names
    where the trivm code reads one register at a time (`arch_irq_pending`
    plus `arch_irq_ack` instead of `arch_irq_next`; rows and columns
    instead of `arch_cons_winsize`; rewind/getc for the host info and
    the boot arguments). `arch_disk_io` returns the status instead of
    `arch_disk_rw`'s write flag. The page-table and hart names stand in
    for `pmap_activate` and the mcpu.c functions until B5 and B6.
  - arch/null/machine.h declares them all as functions and no longer
    defines `MMIO` or any `R_*`, so a generic file that names a
    register fails the clang check.
  - tnic.c (trivm's own driver) got a local `NIC()` for its registers,
    which the null machine no longer gives it.
  - **Evidence:** 1559 files compared, none differs, the two-register
    comma expressions included. archcheck: 688 files, the 33 known
    errors, no new one.
- **bootinfo for memory, harts and boot arguments (done 2026-11-27;
  not the same image).** bootinfo.c gets `bootinfo_memsz` and
  `bootinfo_nharts`; `bootinfo_args` always fills (it returned 0
  without a structure). Without a valid structure, bootinfo_init fills
  memsz, nharts and args from `arch_memsize`, `arch_nharts` and the
  BOOTARGS register, the probes mem.c, smp.c and procfs.c made before;
  they are now the only ones. The structure's address is
  `arch_bootinfo()` (machine.h: `BOOTINFO_PA`). kmain calls
  bootinfo_init before smp_init, which needs the harts (it ran after).
  - **Changed objects:** bootinfo, main, mem, procfs and smp, so
    kernel.trx and kernel.map. Nothing else.
  - **Tested by** the suites: boot (slots, /proc/bootinfo, the boot
    arguments from the menu), smp and threads (4 harts), os
    (`/proc/meminfo`, `/proc/cpuinfo`). The path without a structure
    has no test: the emulator always runs the BIOS.

## Step B4: the trap frame and the system call ABI (mtrap.c)

- **Done (2026-11-27).** os/kernel/arch/trivm/mtrap.c (92 lines, in
  `KERN_C` after trap) has `arch_irq_from_user` (the ESTAT trit
  decoding, from trap()), `arch_fork_frame`, `arch_exec_frame`,
  `arch_thread_frame`, `arch_sig_push` and `arch_sig_pop` (the signal
  frame and sigreturn, from signal.c) and `arch_core_regs`; kernel.h
  declares them as the interface every machine implements. machine.h
  has the call itself as macros: `arch_sysno(val)` (the TRAP operand),
  `arch_sysarg(tf, n)`, `arch_sysret(tf, r)`, `arch_restart(tf)`,
  `arch_unrestart(tf)`, `arch_user_pc(tf)`. No generic file indexes
  `tf[]` now; arch/null/machine.h keeps only `TF_WORDS` (the size of
  `struct proc`'s frame) and no longer defines the slots,
  `TRAP_LEN` or `ESTAT_USER`.
  - **Deviations:** no `struct trapinfo` and `arch_trapinfo`: trap()
    keeps the three accessors of B3 (`arch_trap_cause`, `_value`,
    `_status`) and asks `arch_irq_from_user`. The core registers come
    as `(pc, status, regs[])` rather than `(r, max)`, which is what the
    core header holds. `arch_exec_stack` is not separate: exec's stack
    building was already generic with `WORD`.
  - mtrap.c includes `"../../kernel.h"` (no -I, here or inside
    trinix) and its body is under `#ifdef __trivm__`: the clang check
    reads it with the null machine, which has no frame slots.
  - **Evidence:** not the same image by design. The changed objects
    are core, exec, proc, signal, thread and trap plus the new mtrap;
    in proc.tas only the fork copy changed (sleep_on's restart is the
    same code), in trap.tas only the IRQ decoding (now a call), so
    syscall() compiles exactly as before.
  - **Not benchmarked** (`make -j4` inside trinix): the system call
    path is unchanged instruction for instruction; the added calls are
    one per interrupt, fork, exec, thread, signal and core dump.

## Step B6: harts

- **Done (2026-11-27), no mcpu.c.** B3 already put the hart registers
  behind machine.h macros; this step adds `arch_cas`, `arch_wfi` and
  `arch_halt` over entry.tas's `cas`, `wfi` and `halt_machine`, and
  `arch_start_hart(h, stack_top)` takes the stack top, so smp.c no
  longer knows `kstack_tops` or `ap_entry` (the macro stores the top
  and starts the hart at ap_entry). The entry.tas prototypes and
  `kstack_tops` moved from kernel.h to machine.h. On trivm there is
  nothing for a C file to do; a machine whose harts need code (SBI's
  HSM calls on riscv64) adds arch/<machine>/mcpu.c behind the same
  names.
  - **Evidence:** 1561 files compared, every object, archive, program,
    kernel.trx and kernel.map identical. Five .tas files (main, proc,
    smp, thread, trap) list their `.extern` lines in another order,
    since trc emits them in the order of declaration and the
    prototypes now come first, from machine.h.

## Step B5: the page tables (pmap.c)

- **Done (2026-11-27).** os/kernel/arch/trivm/pmap.c (61 lines, in
  `KERN_C` after mem) has the flat table and its encoding (0 unmapped,
  f read-write, -f read-only), the pool of clean tables and its
  vmcheck test, moved out of mem.c:
  - `long pmap_create(void)`, `void pmap_destroy(long pt)` (were
    pt_alloc, pt_free);
  - `long pmap_lookup(long pt, long pg, int *prot)`: the frame, 0 if
    unmapped, and `PROT_NONE`, `PROT_R` or `PROT_RW`;
  - `void pmap_enter(long pt, long pg, long f, int prot)`,
    `void pmap_remove(long pt, long pg)`.
  pt_get and pt_set are gone from the kernel's interface. mem.c's
  uvm_map_zero, uvm_unmap, uvm_free, uvm_copy and va2pa, exec's
  read-only text, core.c's writable segments, trap.c's fault check and
  the page counts of /proc and procinfo use them.
- **Deviations:**
  - The handle stays `long pt` in struct tgroup (the table's physical
    address on trivm) instead of a `struct pmap *`; a machine with a
    multi-level table can keep its root's address there the same way.
  - Protections are three levels, not `PROT_R|W|X` bits: trc has no
    binary `&` (it calls a helper), and trivm has no execute bit.
  - Loading a table and flushing the TLB stay machine.h's `arch_pt_load`,
    `arch_pt_switch`, `arch_tlb_flush` from B3 (`pmap_activate` by
    another name), and tlb_shootdown's protocol stays in smp.c.
  - trap.c's "fault on a mapped page" message prints the frame and the
    protection instead of the raw PTE.
- **Tests:** the suites (os, self, smp: os and self at 4 harts,
  threads: shared address spaces, guard pages, TLB shootdown). No
  separate fork/exec stress loop.

## Step B7: executables and core files

- **Done (2026-11-27).** os/kernel/arch/trivm/binfmt.c (57 lines, in
  `KERN_C` after exec) has `int binfmt_load(struct proc *p, struct
  inode *ip, long *entry)`: the TRX header check, mapping and loading
  text and data, the bss, the break, read-only text, the entry point
  (with load_seg, pageup and `TRX_HDR` from exec.c). exec.c keeps `#!`,
  the arguments, the stack, the commit, and maps the stack itself after
  binfmt_load; it also gives the page table back when the file is no
  TRX (it used to check the header before taking one). It returns
  binfmt_load's -ENOEXEC or -ENOMEM as before.
- **The core file's machine:** core.c writes machine.h's
  `CORE_MACHINE` (3^9 on trivm; the null machine has 243, riscv's ELF
  number) into header word 37, which was 0. tdb refuses a core whose
  word 37 is neither 0 (cores written before) nor 3^9.
- **Tests:** the suites (every program start is a binfmt_load; the os
  suite reads a core with tdb).

## Step B9: the kernel passes the clang check

- **Done (2026-11-27).** The kernel's only entries were fs.c's two
  `bmap` errors (called in itrunc_to before its static definition);
  a static prototype above the first use removes both. The allowlist
  has 31 entries, none in os/kernel or os/modules.
  - **Evidence:** 1585 files compared, none differs.

## Step B8: the kernel's data model

- **TFS in the machine's units (done 2026-11-27).** kernel.h derives
  the geometry from `WORD`: `BSIZE` is `BWORDS * WORD`, `NINDIRECT` is
  `BWORDS`, `IPB` is `BWORDS / DINODE_WORDS`, `DIRENT` is
  `WORD + DIRSIZ`; fs.c finds an inode at `(DINODE_WORDS * WORD)` per
  slot (was 81), writes `MAXFILEBLOCKS` as powers of `NINDIRECT` and
  names the superblock's clean word (`SB_STATE`) and the boot block's
  superblock word (`BOOT_SUPER`). binfmt.c has its own `TRX_MAGIC`
  (it borrowed `BOOT_MAGIC`, the same 3^14). tools/tfscore.h, which
  the host tfs and fsck share, describes trivm's disk and is not
  changed: the kernel's values on trivm are the ones it has.
  - **Not done:** including `<sys/boot.h>` in fs.c for `BB_MAGIC` and
    `BB_SUPER` pulled the header's boot checksum functions into fs.o;
    kernel.h keeps its two boot block names with a pointer to them.
  - **Evidence:** 1585 files compared, none differs (trc folds every
    derived constant). The fsck suite checks the kernel's disk against
    the host tool's.
- **Disk commands and the core header by name (done 2026-11-27).**
  bio.c asks `arch_disk_io(DISK_READ or DISK_WRITE, blk, buf)`;
  machine.h gives the names trivm's command codes (1, -1), the null
  machine its own. core.c's header holds `CORE_NREGS` registers from
  word 10 (machine.h: 27 on trivm, 32 on the null machine), the machine
  word follows them and the header is `CORE_NREGS + 13` words: word 37
  and 40 words on trivm, as before. A reader tells machines apart by
  word 0 first (the magic, in the machine's own word encoding), then
  by the machine word.
  - **Evidence:** 1585 files compared, none differs.
- **P2V and V2P (done 2026-11-27).** machine.h has `P2V(pa)` (the
  kernel's pointer to a physical address) and `V2P(va)`, the identity
  on trivm, whose kernel runs on physical addresses; the null machine
  declares them as functions, so the clang check catches a missing
  one. Physical are: frame numbers times `PAGE`, `va2pa`'s result (the
  futex key too), page-table handles, the kernel's end for mem_init.
  Kernel addresses are what `frames_alloc` returns now (a `char *`; it
  returned the physical address as a `long`), a module's base (what
  modalloc hands insmod, where the module runs) and the kernel stacks.
  `frames_release` takes the pointer. mem.c's frame zeroing and
  copying, copyin/copyout, fetchword, the pipe frame, exec's argument
  frames, core.c's page writes, binfmt.c's loads and pmap.c's table
  words go through them.
  - **Evidence:** 1585 files compared, none differs (the casts emit no
    code).
- **Walking an address space (done 2026-11-27; not the same image).**
  `pmap_next(pt, pg, end)` is the machine's iteration primitive: the
  first mapped page in [pg, end), or end (pmap.c: a scan of the flat
  table's words; a multi-level table skips empty subtrees). mem.c's
  `uvm_next(p, pg)` walks a process's mapped pages through it, below
  the break and in the stack, without looking at the hole between
  (pg_next's rule, now the iterator's), from -1 to -1; `uvm_pages(p)`
  counts them. uvm_free, uvm_copy, core.c's segments, /proc's VmPages
  and procinfo use them, uvm_unmap calls pmap_next over its range. No
  generic loop is bounded by `NPAGES` any more; the user space ends at
  `USTACK_TOP / PAGE`.
  - **Cost:** 300 runs of /bin/true from sh (fork, exec, exit) took
    279.6M instructions before and 283.1M after (each run twice, the
    same to 0.1M): +1.25%, about 12k instructions a run, the calls of
    the iterator per mapped page (trc does not inline). A boot with
    `-B vmcheck` (pooled tables must come back all zero) ran the same
    loop without a complaint.
  - **Tests:** the suites (os: core dumps read by tdb, /proc; smp and
    threads: fork, exec, guard pages, sbrk at 4 harts).
- **kprintf's formats (done 2026-11-27; not the same image).**
  `%d` and `%x` read an `int`, `%ld` and `%lx` a `long` (main.c); on
  trivm both are a word, on LP64 they are not. kernel.h gives kprintf
  a `format(printf, 1, 2)` attribute outside trc, and
  tests/arch/clang.sh adds `-Werror=format` for os/kernel and
  os/modules files. It found 21 calls: `long` values printed with
  `%d` now say `%ld` (bio, bootinfo, fs, main, mem, module, smp, trap,
  hello, and pmap.c's vmcheck line, which the check does not read); `int` values that were cast to `long` for `%d` lost the cast
  (proc, signal, smp, trap, main, mem); `%c` of `'A' + slot` (a
  `long`) casts to `int`.
  - **Evidence:** sameimage lists kernel.trx, kernel.map and 10
    objects (bio, bootinfo, fs, main, mem, module, pmap, smp, trap,
    hello). Outside main.o (kprintf's two `va_arg` branches) the .tas
    files differ only in `.tryte` lines, the format strings; proc.o
    and signal.o, whose changes were dropped casts, are identical. The
    boot log reads as before.
- **The frame reference count (done 2026-11-27).** mem.c's `fref[]`
  is `refcnt_t`, which machine.h defines: `char` on trivm, where a
  tryte counts to 9841, and `short` on the null machine, where a
  `char` would overflow at 127. ARCH.md planned a plain `short`; trc
  makes a `short` a word, three times the table (59049 entries). The
  other `char` arrays of the kernel that are not text hold flags (0 or
  1: `sigpend`, `cloexec`, the TFS bitmap) and stay `char`.
  - **Evidence:** 1585 files compared, none differs.
- **Bytes on the wire as `u8` (done 2026-11-27; not the same image).**
  net.h has `typedef unsigned char u8`. Frames (net_rx, net_xmit,
  net_send_eth, the ethertype callbacks, a netdev's `xmit` and `mac`),
  socket data (sockops `send` and `recv`, the core's buffer, lo's
  queue), get16/get32/put16/put32 and net_csum are `u8`, and so are
  inet4's packet buffers, ARP table, datagram queue and TCP rings, and
  tnic.c's receive buffer. Socket addresses (sockaddr_in as words,
  ifreq) stay `char`. On a machine where `char` is signed (x86_64),
  get16 and net_csum would have added negative bytes; trc's `unsigned
  char` keeps a whole tryte, so on trivm the values are the same.
  sock_send still reduces what the user wrote mod 256 by hand: a tryte
  holds more than a byte, and `u8` does not wrap at 256 there.
  kmemcpy and kmemset take `void *` now, so byte buffers need no casts.
  - **Changed objects:** main (kmemcpy's two locals), net, inet4 and
    tnic. A store into a `u8` under trc normalises mod 3^9 (three
    instructions where a `char` store had one).
  - **Cost:** a loopback TCP transfer of 406 KB (nc to nc, the
    kernel's sources twice) took 182.5 instructions a byte before and
    183.7 after (+0.6%; two runs each, within 0.01M of each other): the
    byte copies into and out of the TCP rings.
  - **Checked:** clang with `-Werror=pointer-sign` over the kernel and
    the modules finds no `char *` passed for a `u8 *` (not part of the
    arch check, whose warnings are the four it lists). The inet, tynet
    and ssh suites move data both ways.
- **The machine's texts (done 2026-11-27).** os/kernel/arch/trivm/
  mdev.c (in `KERN_C` after procfs) writes /proc/cpuinfo's lines about
  the machine (`arch_cpuinfo(0)`: vendor to fpu; `arch_cpuinfo(1)`:
  flags and the emulator's host CPU, which only it reads) and
  /proc/meminfo's last line (`arch_meminfo`), through procfs.c's new
  `procfs_put`, `procfs_putn` and `procfs_key`. machine.h names the
  rest as strings: `MACHINE_NAME` ("trivm": /proc/interrupts, the
  firmware line of /proc/bootinfo), `CPU_MODEL` (each hart's model
  name), `FIRMWARE` ("bios"), `UNITS` ("trytes": the boot log, the
  memory line of /proc/bootinfo, /proc/partitions' note, now built from
  `BWORDS` and `BSIZE`) and `UNIT_ABBR` (meminfo's "T"). The null
  machine has its own and no longer declares the host info registers.
  - **Not moved:** the boot logo and "a ternary Unix-like OS" (trinix's
    own name for itself), `VmTrytes` in /proc/PID/status (a key that
    programs read).
  - **Evidence:** /proc/cpuinfo, meminfo, interrupts, partitions,
    bootinfo and dmesg of a 2-hart boot read the same before and after
    (numbers masked; only the build id differs). sameimage: procfs.o,
    kernel.trx, kernel.map and src.mk differ and mdev.o is new;
    bootinfo.o and main.o are identical (trc joins the strings).
- **sockaddr_in's size (done 2026-11-27).** inet4's `SIN_LEN` is
  `3 * WORD` (was 9), the three words libc's `struct sockaddr_in` has.
  - **Evidence:** the same image.
- **Afterwards (done 2026-11-27).** The null machine no longer defines
  `NPAGES` or `PTFRAMES`, so a generic loop over the flat table fails
  the clang check. The boot logo's and the first log line's words for
  trinix ("a balanced-ternary Unix-like OS", "a ternary Unix-like OS")
  are machine.h's `OS_KIND` and `OS_BANNER`. The os suite boots once
  with `-B vmcheck` and runs 40 programs: freed frames are checked for
  writes and pooled page tables for leftover pages, which is what
  uvm_free's walk through uvm_next must leave clean.
  - **Evidence:** the same image (main.o included: trc joins the
    strings).
  - **P2V was checked by a grep** (`* PAGE)`, `/ PAGE + k`, `(char
    *)pa`): neither sameimage nor clang can see a missing conversion,
    since it is the identity. What is left are sizes and pmap.c's
    physical table handle.

## Step F: trinix on trivm's RV64 core (done 2026-11-27)

The minimum of the second-machine plan, in four commits; the design and the
as-built details are in docs/ARCH-PORT.md "The RV64 port (as built)".

- **The kernel to its banner:** os/kernel/arch/riscv64 (entry.tas,
  machine.h, mtrap.c, pmap.c, binfmt.c, mdev.c), `make rv64kernel`
  (os/rv64.mk). The generic kernel compiled for riscv64 as it was;
  kernel.h takes `BWORDS` and `FS_MAGIC` from machine.h when it has
  them. The banner and the bootinfo line came up on the first run.
- **libc and programs:** os/lib/arch/riscv64 (crt0, sys.tas generated
  from trivm's stub list, rt.c), `make rv64world`; trc's
  `__TRC_NO_FLOAT__` keeps libc's floating point out.
- **The binary TFS:** tools/tfs8.h, `tfs mkfs8`; fs.c unchanged.
- **sh:** init, sh, ps, shutdown and sbase's programs run a session.
  What broke on the way was the ABI where the kernel wrote a word into
  an `int` (pipe, wait, the thread tid, poll's copy-back, readdir,
  tcgetpgrp); no compiler bug showed. One kernel bug of the port:
  pmap.c's arch_pt_current took satp's page number with a signed
  remainder (satp is negative, mode 8 in bit 63), so pmap_destroy never
  saw that the table being freed was in satp; `-B vmcheck` (poisoned
  free frames) hung at the first exec. The session boots with vmcheck
  since.
- **Evidence:** sameimage after each step: only trc's target.o (and
  the guest trc.trx) and src.mk's header lists (the new machine.h)
  differ; the kernel and libc changes of the last step compile to the
  same code on trivm (checked per file). `make test` (with `rv64os`)
  and `make archcheck` pass.
