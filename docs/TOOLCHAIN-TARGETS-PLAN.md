# TOOLCHAIN-TARGETS-PLAN.md: testing, stages, open questions

Part of the multi-target toolchain design. docs/TOOLCHAIN-TARGETS.md has
the overview and the interface (sections 0-2), and docs/TOOLCHAIN-RV64.md
the riscv64 back end and AArch64 notes (sections 3-4). This file is
sections 5 to 7.

## 5. Testing

Decided (2026-11-27): no QEMU and no llvm. The machine
that runs riscv64 code is trivm's own RV64 core; the oracles that keep
it, tas and trc honest are written by other people.

### 5.1 Oracles

| what | oracle | written by |
|---|---|---|
| behaviour of C programs | the host's `cc`, as tests/cc/run.sh does today | the host compiler's authors |
| behaviour of the RV64 core (decided) | riscv-tests (riscv-software-src/riscv-tests, BSD-3-Clause, copyright the Regents of the University of California): the `rv64ui`, `rv64um`, `rv64ua`, `rv64uf`, `rv64ud` user-level suites, and `rv64mi`/`rv64si` for the privileged part | the RISC-V test authors |
| tas's encodings and the core's decoder (recommended, to confirm: Q17) | riscv-opcodes (riscv/riscv-opcodes, BSD-3-Clause, copyright RISC-V International): every instruction's match and mask bits and operand fields, in machine-readable form | RISC-V International |
| the ABI | the psABI document's rules (CC-BY-4.0), as tests written from it (§5.5) | |

- On an arm64 macOS host `char` is signed, so the reference for riscv64
  is built with `-funsigned-char`.
- Tests whose output depends on a size or a wrap that differs from the
  host's get a per-target expectation file (`NAME.want.riscv64`).
- riscv-tests and riscv-opcodes are **fetched by the test that needs
  them, at a pinned revision** (a commit hash in the script), into
  out/, and never committed here. A test skips with a message when it
  cannot fetch (no network), so `make test` stays green offline. Their
  licenses are kept next to the fetched copy.

**Why this answers "the same hands write the encoder and the decoder"**
(with riscv-opcodes; riscv-tests alone check behaviour, so an encoder
and a decoder that misread an encoding the same way would pass them).
The objection of the earlier draft (§5.8 there) was that a misreading
of the specification would pass on both sides. Here neither side is
checked against the other:

- tas's encoder is checked against riscv-opcodes' match/mask table
  (§5.2), and so is the core's decoder;
- the core's behaviour is checked against riscv-tests' expected values
  (§5.3);
- trc's output is checked by running it on the core against the host
  `cc` (§5.4).

What stays ours on both sides is the *program loader* and the test
host-call convention, which are small and exercised by every test.

### 5.2 tas's encodings against riscv-opcodes (suite `rv64enc`)

1. A host script (tests/rv64/enc/opcodes.py, Python, `-I`) reads the fetched
   riscv-opcodes tables for RV64GC minus C and writes, for every
   instruction, a few statements with boundary operands (registers 0,
   1 and 31; immediates at both ends of their range and zero) in tas's
   syntax, with the 32-bit word each must encode to, computed from the
   table's match bits and the operand field positions.
2. tas `--target=riscv64` assembles the file; `tld -r -b 0` lays it out
   flat.
3. Each word must equal the expected one. A mismatch is reported by the
   statement and the field it is in.
4. The same list, run through the core's decoder (a `trivm -m rv64
   --decode` mode, or a unit test of decode.c), must give back the
   instruction name and the operands.

Pseudo-instructions and `LI` with wider constants are checked by
execution (§5.3, §5.4), since their expansion is ours.

### 5.3 The RV64 core against riscv-tests (suite `rv64isa`)

riscv-tests are assembly files for the GNU assembler: each includes
`riscv_test.h` and `test_macros.h`, is passed through the C
preprocessor, and needs riscv-gnu-toolchain to build. We have neither
that toolchain nor GNU syntax in tas, so:

1. **Our own environment header** (tests/rv64/env/riscv_test.h, ours,
   about 60 lines) replaces riscv-test-env: `RVTEST_RV64U`,
   `RVTEST_CODE_BEGIN` (the entry, trap vector setup), `RVTEST_PASS` and
   `RVTEST_FAIL` (a host call with the test number, §5.4's convention),
   `RVTEST_DATA_BEGIN/END`.
2. **The host's C preprocessor** (`cc -E -P -x assembler-with-cpp`,
   which every host compiler has, no RISC-V target needed) expands the
   macros.
3. **A translator** (tests/rv64/gnu2tas.py, a host script) turns the
   small GNU subset the expanded tests use into tas's syntax: lower to
   upper case, `#` comments, numeric local labels (`1:`, `1b`, `1f`),
   `.align`/`.p2align`, `.word`/`.dword`/`.byte`, `.section .data`,
   `la`/`li`. It refuses anything else, so a new construct shows up as
   a translator error, not as a silent difference.
4. tas, tld and `trivm -m rv64` run each test; pass means the PASS host
   call with the expected test number before an instruction limit.

The translator is the one part between the oracle and us that is ours.
It changes spelling only, never operands, and the tests' own expected
values do the checking.

**As built (2026-11-27), before tas has RV64:** steps 1 and 2 as above
(tests/rv64/env/riscv_test.h, `cc -E`); instead of steps 3 and 4 a small
RV64 assembler of the test harness (tests/rv64/core/rvasm.py, Python) turns
the expanded GNU subset straight into an ELF64, refusing anything it
does not know, and `trivm -m rv64` runs it. The suite is `rv64`; it runs
rv64ui, rv64um, rv64ua, rv64uf, rv64ud, rv64mi and rv64si
(docs/ISA-RV64.md "Tests").
The translator to tas syntax can join when tas assembles RV64.

**Before the core and tas exist,** the translated test files are
the first big input for tas `--target=riscv64` (stage 2).

### 5.4 Programs on the RV64 core (suite `rv64cc`, the cc suite retargeted)

tests/cc/run.sh takes `TARGET=riscv64`:

1. **Build:** trc, tas and tld with `--target=riscv64`, a crt of about
   40 lines (tests/cc/crt-riscv64.tas) and the riscv64 runtime (none in
   stage 2).
2. **Host calls.** A bare program in M mode reaches the host through
   `ECALL` with a7 = a call number of ours (write a buffer to stdout,
   read the command line, exit with a status; later open, read, write,
   close, lseek, unlink and sbrk for §5.6). The core handles them only
   when started with `--host-calls`, so the kernel never sees them.
   This plays the part QEMU's semihosting played in the earlier draft,
   with a convention we define and document in docs/ISA-RV64.md (new,
   stage 2).
3. **Run:** `timeout 20 out/trivm -m rv64 --host-calls t.elf`.
4. **Compare** stdout with the host reference.

**Which tests run where.** A `/* targets: trivm */` line marks tests
that are about the ternary machine (tern.c, tfconv.c, the ternary parts
of float.c). Everything else runs on every target.

An interpreter starts instantly, so 22 separate programs cost nothing.

### 5.5 ABI tests from the psABI document

Without clang there is no second compiler to call into, so the
psABI's rules are tested from the document:

- **Struct passing and returning.** A host script writes caller and
  callee files from a table of cases (scalars, structs of 1-40 bytes,
  mixed members, variadic calls, struct returns). trc compiles both
  sides; the callee checks each argument's value and the caller each
  result.
- **Where things land.** A test function in hand-written tas (`.tas`
  for riscv64) reads a0..a7 and the stack exactly as the psABI says the
  arguments are placed and prints them; trc calls it. The reverse
  direction calls trc functions from hand-written tas. These pin the
  convention to the document, not to trc's own agreement with itself.

### 5.6 The toolchain runs on riscv64 before the kernel does (suite `rv64self`)

This is the strongest compiler test before stage 4, and the first
self-hosting evidence.

**A host-call libc backend** (lib/arch/riscv64/hostcall.c plus a `.tas`
stub, about 250 lines) gives `open`, `read`, `write`, `close`, `lseek`,
`unlink`, `exit`, `argc`/`argv` and `sbrk`, the calls of §5.4. That is
all trc, tas and tld use.

**The test:**

1. Build trc, tas and tld for riscv64 with the host toolchain.
2. On `trivm -m rv64 --host-calls`, compile with them:
   - trc's own sources with `--target=riscv64`;
   - os/lib's sources with `--target=trivm`.
3. Compare every output with the host toolchain's.

Equal outputs show three things at once:

- the riscv64 back end compiles a 10 000-line program correctly;
- riscv64-hosted trc agrees with host-hosted trc;
- a riscv64 machine builds for trivm byte for byte.

### 5.7 Cross-host equality (the selfhost suite, extended)

**From stage 2 on,** tests/self/run.sh also builds a fixed set
inside trinix with trivm-hosted trc, tas and tld for
`--target=riscv64`: trc's sources and one program, and libc too from
stage 3 (when ARCH.md step C has given libc its riscv64 parts). It
compares the results, with `cmp`, against the host's builds put into
the image with `tfs putb` (TOOLCHAIN-TARGETS.md §2.7).

It needs no network, so it runs in every `make test`.

### 5.8 The RV64 core in trivm (decided)

trivm gets a second CPU, chosen with `trivm -m rv64`: emulator/src/rv64
(decode, execute, the F/D unit, CSRs and traps, Sv39), sharing
main.c, the monitor and, for the kernel later, the devices.

- **Stage 2: user level.** RV64IMAFD, Zicsr's counters and fcsr,
  Zifencei as a no-op, M mode only, the host calls of §5.4, an ELF64
  loader. About 1300-1600 lines; checked by riscv-tests `rv64u*`.
- **Stage 4: the privileged part.** M, S and U modes, traps and
  delegation, Sv39 paging, the timer and interrupts, `rv64mi`/`rv64si`;
  and the machine around it (Q15).
- **Built (2026-11-27):** RV64IMA with Zicsr and Zifencei, M/S/U,
  Sv39, the CLINT and Sstc, the device window, struct bootinfo and the
  host calls, ahead of stage 2 (F/D come with stage 3). F and D
  followed on 2026-11-28 (rv64uf, rv64ud). The contract is
  docs/ISA-RV64.md.
- **What it gives besides independence from QEMU:** it runs in every
  `make test` on every host, it starts instantly, it counts
  instructions (`-K`/`-P` profiles, crash reports with symbols, as on
  trivm), and trinix for RV64 runs in the same emulator the user
  already has.

### 5.9 What `make test` runs

- **`rv64enc`, `rv64isa`, `rv64cc` and `rv64self`** are new suites in
  tests/run-all.sh. The first two skip without network on a first run
  (they keep the fetched copy in out/ after that).
- **The selfhost extension (§5.7)** always runs.
- **Stage 1's gate is `tests/arch/sameimage.sh`** (not in `make test`),
  plus a green `make test`.

## 6. Stages

Effort follows ARCH-PORT.md's scale: S is about a day, M a few days, L a
week or more, for someone who knows the code. Lines are new code;
"moved" lines change files, not behaviour.

| stage | what | new lines | moved | effort | gate |
|---|---|---|---|---|---|
| 1a | gen.c split below 600 lines; trivm emission out of stmt.c, init.c and main.c behind `be_*`; peep.c split into an engine and a trivm table | 250 | 2300 | M | sameimage |
| 1b | target.h/.c, `--target` (`trivm` only) in trc, tas and tld; tas and tld split into a core and a trivm part | 300 | 450 | M | sameimage |
| 1c | the C type model: distinct C integer types, trivm's aliases, conversion rules in conv.c, signedness on compares | 300 | 150 | M | sameimage, tests/cc |
| 1d | cval.c; limbs from the lexer; `tgt_fold`, `#if` in cval, data images as items; real literals kept as digits, `tgt_fconst` calls tfconv | 450 | 100 | M | sameimage, tests/cc |
| 2 | riscv64 for integer C: data model, rv64 back end (expr, ops, calls, frame), tas_rv64 with relaxation, TOB8/TLIB8, tld_rv64 with ELF64, crt; trivm's RV64 core at user level with host calls (§5.8); the riscv-opcodes and riscv-tests harnesses | 3000 + core 1500 | | L (3 weeks) | rv64enc, rv64isa (`rv64ui`, `rv64um`, `rv64ua`), rv64cc (integer tests), cross-host equality in selfhost |
| 3 | all of trc's C on riscv64: structs by value (psABI), stack arguments, float and double (F/D, and the core's F/D unit), bfconv.c, bit-field packing, peephole table, host-call libc backend, psABI tests | 2000 + core 400 | | L (2 weeks) | rv64cc complete, rv64isa `rv64uf`/`rv64ud`, rv64self, the psABI tests (§5.5) |
| 3b | binary libm and float printing (decision 6), on bfconv.c, tested against the host's libm | 1500-2000 | | M-L | libm tests against the host |
| 4 | kernel in trivm's RV64 machine. Toolchain part: CSR, `SRET`, `WFI` and `SFENCE.VMA` in tas, the kernel link (ELF at the machine's kernel base), TOB8 modules with `-K`. Emulator part: M/S/U, traps, Sv39, timer, interrupts and the machine's devices (Q15). The kernel itself is ARCH-PORT.md's table, about 3000 lines | 150 (toolchain), 1000 (core) | | L+ | rv64isa `rv64mi`/`rv64si`; a suite booting trinix on `trivm -m rv64` and running the os session |
| 5 | self-hosting on riscv64: cc and gensrcmk per target, /usr/src builds riscv64 inside riscv64 trinix | 300 | | M | selfhost on `trivm -m rv64`; three-host equality (host, trivm, riscv64) |
| 6 | AArch64: back end, tas_a64 (bitmask immediates, adrp), tld_a64 (relocations, ELF EM_AARCH64), crt and the way AArch64 programs run (a core in trivm, or a VM: decided then). Then libc and kernel, by their own plan | back end 1800, tas 1000, tld 250 | | L (2-3 weeks for the toolchain) | a64enc, a64cc, a64self, as for riscv64 |

### 6.1 Stage 1 as built (2026-11-27)

Four commits, each gated by `tests/arch/sameimage.sh 1e5fc2b` (only
out/os/usr/{tas,tld,trc}* and src.mk differ: libc, crt0, the kernel and
its map, the BIOS, the modules, the programs and the ports are byte for
byte the same), `make archcheck` with the same 33 allowlist entries,
and a green `make test` (selfhost included).

- **1a:** gen.c is tools/trc/trivm/expr.c, tools/trc/trivm/ops.c and tools/trc/trivm/assign.c;
  gen64.c is tools/trc/trivm/wide.c; the trivm text of stmt.c, init.c, main.c,
  out.c, decl.c, parse.c and regs.c is behind `be_*` in tools/trc/trivm/frame.c;
  peep.c is an engine with tools/trc/trivm/peep.c's table.
- **1b:** target.h/target.c (facts, data model, dispatch), `--target`
  in trc, tas and tld; tas.c + tas/trivm.c, tld.c + tldar.h +
  tld/trivm.c; the Makefile and os/gensrcmk.sh build tas and tld from
  several files.
- **1c:** type objects with `ct`, `rank`, `uns`, `prec`; `tgt_ctype`
  with trivm's aliases; conv.c with C11's promotions and usual
  conversions; `node->uns` on comparisons.
- **1d:** cval.c (and tests/cc/cval.c); the lexer's limbs and `##`
  literals by cval; `#if` in 64-bit intmax/uintmax (cppif.c);
  constant expressions, casts and literal types through `tgt_fold`,
  `tgt_convert` and `tgt_lit_type`; data items carry cvals; real
  literals keep their digits and `tgt_fconst` converts them; string
  units through `tgt_str_units`.

**The interface as built** (tools/trc/trc.h, target.h, peep.h) differs
from TOOLCHAIN-TARGETS.md §2.4 in these details:

- `be_switch_value(v)` keeps the value and returns its slot;
  `be_switch(slot, vals, labels, n, deflabel)` writes the dispatch.
- `be_goto(name)` and `be_jump_line(buf, size, l)` write a jump to a
  goto label and out.c's held-back jump; labels (`.Ln:`, `name:`) are
  the same on every target in tas's own syntax.
- `be_data(label, type, items, n, isstatic)` takes items already
  evaluated by init.c (`struct ditem`: a string, an integer as a cval,
  a float's words, or a symbol plus addend); `be_local_init(off, type,
  items, n, reg)` takes init.c's unevaluated items.
- `be_func_begin(fn)`, `be_param_home(type)` (every parameter in order)
  and `be_func_end(fn, ret_label, pregs, npregs)`, which writes the
  prologue, the peephole'd body and the epilogue.
- `be_nregs()`, `be_regnum(i)`, `be_reg_ok(type)` for regs.c.
- The peephole table is `pk_kind`, `pk_acc_use`, `pk_writes_first`,
  `pk_is_move`, `pk_is_acc`, `pk_plain_reg` (peep.h).
- Constants: `tgt_fold(op, a, b, type, r)` and `tgt_convert(v, from,
  to)` on cvals (in place of `tgt_wrap`), `tgt_lit_type(node, uns,
  longs)`, `tgt_str_units(s, n, cap)` (in place), and for floats
  `tgt_fconst`, `tgt_farith`, `tgt_fconv`, `tgt_fto_long`, `tgt_fneg`,
  `tgt_fiszero` on the raw words of an `N_FNUM`.
- Types: `tgt_ctype(CT_*)` gives the target's object for each C
  integer type; each object carries `ct`, `rank`, `uns` and `prec`
  (value bits), and conv.c's rules use only those.

**Sizes after stage 1** (lines): trc's front end 3797 (cpp 484, cppif
183, lex 486, parse 564, conv 291, decl 315, types 234, init 373, stmt
314, regs 212, out 118, peep 156, main 67; plus trc.h 327 and peep.h 33), the trivm
back end 1946 (trivm/*.c and trivm.h), target.c/h 453, the libraries
tfconv.c 635 and cval.c/h 277. tas 863 (core 500, trivm 363), tld 798
(core and libraries 656, trivm 142).

By §1.3's rule the front end has 2769 generic lines, 340 with target
facts and no emitting function left (stmt.c's `outf("%s:")` is a goto
label, the same on every target). What still knows trivm in it, all of
it named in the list below: lex.c's "big" test (a 27-trit word, the
host-long limit, kept on purpose), conv.c's `fnum_fits`, parse.c's
prototype test on `umod` and the ternary builtins' 27-trit check.

### 6.2 What stage 2 needs

**trc (riscv64 back end).**

1. A `riscv64` entry in target.c: `unit_trytes` 0, word 8, pointer 8,
   the predefines of TOOLCHAIN-RV64.md §3.3; `tgt_ctype` with distinct
   objects for `short` (2), `int` (4), `long`/`long long` (8), `char`
   unsigned (`char` and `unsigned char` one object), `_Bool` (rank 1),
   their `prec` (7, 8, 15, 16, 31, 32, 63, 64) and `umod` 0; natural
   alignment in `tgt_array_size` and `tgt_layout` (the struct alignment
   is its largest member's; needs an alignment per type, which trivm
   does not have yet: add `struct type.align`).
2. Constants on cvals for riscv64: `tgt_fold` with C's rules modulo the
   type's width (cv_wrap after each op, signed or unsigned division and
   shift by `t->uns`), `tgt_convert` as `cv_wrap(bits, uns)`,
   `tgt_lit_type` with C's list (`int`, `long`, ...). The front end
   still keeps an `N_NUM`'s value in a host long when it is not big:
   on a trivm host a 64-bit result beyond a word must stay a cval, so
   `fold`, `wrap_const`, `mk_cast` and `eval_const` (conv.c) switch to
   cval results (`eval_cv` is there already) and `N_NUM` gets its cval
   whenever `cv_get` fails.
3. `tgt_str_units` encoding UTF-8; `tgt_fconst` and friends on
   bfconv.c (stage 3; integer-only C first).
4. The back end: tools/trc/rv64/expr.c, tools/trc/rv64/ops.c, tools/trc/rv64/call.c, tools/trc/rv64/frame.c,
   rv64_peep.c behind the same `be_*`/`pk_*` names, a case per hook in
   target.c. `be_reg_ok` gives 8-byte-or-smaller integers and pointers;
   `be_param_home` becomes the save area or a frame slot;
   `be_switch_value` a frame slot; the expression generator owns
   spills by depth (sp fixed after the prologue).
5. Front-end residue: parse.c's `sizeof` is typed `int` (should be
   `size_t` from the target), and so is pointer arithmetic: conv.c's
   `index_int` casts an index to `int`, the scale multiply and a
   pointer difference are `int`, as is the `++` step of a pointer (on
   trivm `int` is pointer-wide; riscv64 needs `ptrdiff_t`/`size_t` from
   the target); `be_frame_slot(size)` needs an alignment argument; call_args' prototype test compares
   `umod` (compare the type objects); `fnum_fits` uses the word;
   `__text`/`__tins` and the other ternary builtins are an error on a
   binary target (Q14); `is_wide`/`wide` is trivm's two-word notion
   and must be 0 on riscv64.
6. tests/cc/run.sh with `TARGET=riscv64`, and the `/* targets: */` line.

**tas and tld.**

7. tas/rv64.c: the opcode table from the ISA manual's names, the
   R/I/S/B/U/J encoders by arithmetic, the pseudo-instructions of
   TOOLCHAIN-RV64.md §3.6, `.byte .half .word .dword .zero .asciz
   .align`, branch relaxation (a per-statement long-form flag in pass
   1, iterated), byte units in the section buffers (`put_unit` already
   takes units), TOB8's LEB128 numbers (`tv_put_num` etc. get an rv64
   twin). The core still writes TOB3's record layout itself
   (`write_obj`: three sizes, the fixed relocation record): TOB8's
   target id, per-section alignment and LO12 anchor need a format hook
   for the header and the record (and `struct rel` an anchor field), and
   `number()`/`expr()` hold values in a host `long` (64-bit data goes
   through cval).
8. tld/rv64.c: TOB8/TLIB8 readers (the `in_*`/`out_*` dispatch in
   tld.c; `read_obj` has TOB3's record layout as tas's writer does),
   the eight relocation kinds with the anchor record, layout
   with alignment (TOB3 only aligns to words), the ELF64 writer, `-r`.
9. tas and tld take `--target=riscv64`; the Makefile, cc and gensrcmk
   then pass `--target` explicitly (TOOLCHAIN-TARGETS.md §2.1);
   tests/arch/clang.sh must strip `--target=` from trc's arguments
   before handing them to clang.
10. cval.c moves to tools/ (or tas and tld link tools/trc/cval.c) for
    64-bit data and `LI` constants.

**The emulator's RV64 core and the harness (§5).**

11. emulator/src/rv64/: decode (checked against riscv-opcodes),
    execute RV64IMA (F/D in stage 3), CSRs for counters, M mode only,
    the host calls of §5.4, an ELF64 loader; `trivm -m rv64
    --host-calls`.
12. tests/rv64/: the riscv-opcodes fetch at a pinned commit and the
    encoding check (suite `rv64enc`), the riscv-tests fetch, our
    `riscv_test.h`, the `cc -E` + gnu2tas.py translation and the
    runner (suite `rv64isa`, `rv64ui`/`rv64um`/`rv64ua` first), the crt
    for `rv64cc`; each skips without network.
13. selfhost's cross-host check (§5.7) for `--target=riscv64`.

**The size of the toolchain afterwards:** trc grows from 6424 to about
10 500 lines; tas, tld, tldar.h and wio.h from 1598 to about 3000. All of it
still compiles with trc, so selfhost on trivm keeps covering it.

**The gate of stage 1, exactly.** `tests/arch/sameimage.sh` builds HEAD
and the working tree.

- **Expected to differ:** the toolchain's own outputs, because its
  sources changed:
  - `out/os/usr/trc.trx`, `tas.trx` and `tld.trx` (and fsck's, if wio.h
    changes);
  - their `.tas` and `.o` files under out/os/usr;
  - files sameimage lists as "only in base" (gen.c's) or "only in new"
    (tools/trc/trivm/expr.c's and the other new sources);
  - `src.mk`, which lists the new source files.
- **Must be identical:** every other `.tas`, `.o`, `.a` and `.trx` under
  out/os: libc, crt0, the kernel and kernel.map, the BIOS, the modules,
  the programs and the ports.

The trivm output of the *new* trc for the *old* trc's sources is no
help here, because those sources changed too. What proves the new trc
equivalent is the identical libc, kernel and ports.

**Dependencies outside the toolchain:**

- **Stage 2** needs nothing else.
- **Stage 3's host-call libc** needs ARCH.md steps C1-C2 (libc's arch
  directories and data-model headers) and C4 (float formatting behind
  `__fp_digits`).
- **Stage 4** needs ARCH.md B8-B9 and C, and D1 for userland.
- **Stage 5** needs stage 4 and ARCH.md D2 (the text model) for sh and
  Tryton.

**Order of work.** Stages 1a-1d and 2 can start now. They touch only
tools/ and tests, and don't collide with the kernel and libc steps of
ARCH.md, which may be in progress at the same time.

### 6.3 Stage 2 as built (2026-11-27), integer C

Items 1-10 of §6.2 for integer C, and the toolchain half of 12. What
each part does is in TOOLCHAIN-RV64.md (§3.5's, §3.6's and §3.9's "As
built" notes); here is what is checked and what is left.

- **Checked:**
  - suite `rv64enc`: every RV64IMA, Zicsr, Zifencei and privileged
    instruction tas has, and the table's pseudo-instructions it has,
    against riscv-opcodes at a pinned commit (1749 statements); LI by
    evaluation; relaxation at the boundary; out-of-range refusals;
  - suite `rv64cc`: the 17 integer tests of tests/cc and
    tests/rv64/cc/abi.c (struct size classes, a7/stack splits, variadic
    calls past a7, frames beyond 4 KiB, a relaxed loop, conversions,
    unsigned compares, switches) build for riscv64, run on trivm's RV64
    core (`trivm -m rv64`, docs/ISA-RV64.md) and print what the host
    cc's builds print (`-funsigned-char`): 18 of 18 (`RV64RUN` names
    another runner); tests/rv64/cc/link links two hand-written objects,
    one through a TLIB8 library, with CALL, TAIL, BRANCH and JAL into
    the other object, HI20/LO12_S to its data and an ABS32 word, `-s`,
    and checks `-r`'s image against its map; and trc must refuse
    floating point and the ternary builtins on riscv64;
  - tas's words for the rv64enc statements without labels also equal
    those of tests/rv64/core/rvenc.py, the RV64 core's own encoder for its
    harness, written independently (1165 statements, checked once by
    hand, not a suite);
  - the same image: `tests/arch/sameimage.sh 3139a97` lists only tas,
    tld, trc and src.mk; `make archcheck` passes with the new files.
- **Interface details as built:** `tgt_lit_type` takes `dec` (decimal
  literal); `tgt_align`; `struct type.align`; `mk_numcv`, `eval_cval`
  and `arith_conv` for the binary targets' exact constants; the
  peephole table answers "not understood" on riscv64.
- **trinix's own C on riscv64** (every file the Makefile compiles, built
  with `--target=riscv64`, compile and assemble only, after libc's
  steps C1-C5): 511 of 722 go through, with os/include/arch/riscv64's
  stdarg, stddef, stdint, limits, setjmp and float headers. The rest:
  libtomcrypt's configuration `#error` (it needs a riscv64 entry, which
  also stops dropbear's files), the kernel's "unknown machine" (32: no
  arch/riscv64 yet), and floating point (55: libc's printf, strtod and
  math, bzip2, some programs).
- **Left for stage 3 and the kernel:** floating point (F/D, bfconv.c);
  the psABI tests from the document (§5.5); the peephole table; the
  host-call libc (§5.6); riscv-tests through tas (the core's suite `rv64` runs
  them with its own assembler); the cross-host check in selfhost (§5.7: inside trinix,
  trivm-hosted trc, tas and tld must write the riscv64 outputs the host
  writes: nothing has run a trivm-hosted tas, tld or trc for riscv64
  yet); cc and gensrcmk passing `--target` (they would change cc.trx
  and src.mk); a riscv64 crt0, sys.tas and setjmp (the headers of
  os/include/arch/riscv64 only declare jmp_buf and float.h's values);
  the code is large without a peephole (about 24 instructions for the
  four statements of abi.c's `STEP`), which matters for the kernel's
  size;
  a switch keeps its type for at most 64 switches per function (a
  later one compares as long); libc's and the kernel's riscv64 parts (ARCH.md C
  and B); `-K` module links and CSR-heavy kernel code are untested.

## 7. Open questions

Decided on 2026-11-27: Q1 the psABI, Q3 TOB8/TLIB8, Q4
ELF64 for executables and the kernel, Q5 tas's own syntax, Q7 our own
RV64 core (in trivm) instead of QEMU, Q13 no QEMU and no llvm. The
others keep their recommendation until decided otherwise.

1. **The calling convention on riscv64.** Decided: the standard psABI
   (a0..a7, s0..s11, the varargs save area, struct rules;
   TOOLCHAIN-RV64.md §3.2).
2. **Floating point on riscv64.** F/D instructions with the `lp64`
   calling convention (values in integer registers), `lp64d` (FP
   argument registers), or soft-float first?
   - **Recommended: F/D with `lp64`.**
   - Soft-float would need an IEEE library in C, which costs more than
     the kernel saving f0..f31 and fcsr in the trap frame (about 70
     lines of `.tas`).
   - `lp64d` would give trc a second accumulator class for speed
     trinix does not need.
3. **The object format.** Decided: TOB8 and TLIB8 (TOOLCHAIN-RV64.md
   §3.7).
4. **The executable and kernel format.** Decided: ELF64 where a loader
   needs it; a flat `-r` image stays available.
5. **The assembler's syntax.** Decided: tas's own (TOOLCHAIN-RV64.md
   §3.6). Assembly sources keep the `.tas` extension on every target:
   gensrcmk.sh, cc and the Makefile find `NAME.tas`, and the
   instructions inside are the target's.
6. **Text or an IR between trc and tas?**
   - **Recommended: text.** trc has no statement tree; trivm must stay
     byte-identical; a back end is 1500-2500 lines
     (TOOLCHAIN-TARGETS.md §2.5).
   - A per-function IR stays possible later if an optimizer is wanted.
7. **Our own RV64 interpreter.** Decided: yes, a core in trivm (§5.8),
   checked by riscv-tests (§5.1); riscv-opcodes for the encodings is
   Q17.
8. **The compressed (C) extension?**
   - **Recommended: later,** as an opt-in tas flag (and the core's
     decoder), if code size ever matters. It enlarges tas's relaxation
     problem.
9. **`long double`.**
   - **Recommended: `double` on every target.** The psABI's binary128
     would need a soft-float library; only the layout of structs that
     hold one differs from the psABI's.
10. **Bit-fields on binary targets.**
    - **Recommended: the psABI's packing, in stage 3.** On a binary
      machine it is natural (shifts and masks are native), and it makes
      structure layouts follow the psABI in ported code.
    - trivm keeps one word per bit-field.
11. **Names and the default target.**
    - **Recommended:** the tools keep their names (trc, tas, tld) with
      `--target=trivm|riscv64|aarch64`.
    - The built-in default stays `trivm` until a riscv64 trinix runs;
      after that it is the machine the tool was built for.
    - Every Makefile rule, cc and the package builder pass the target
      explicitly.
12. **Variadic functions on AArch64.**
    - **Recommended: Apple's arm64 rule** (variadic arguments on the
      stack, 8-byte slots), not AAPCS64's structured `va_list`.
      `<stdarg.h>` stays pointer arithmetic on every target.
13. **Host tools for the new suites.** Decided: no QEMU and no llvm.
    Proposed: nothing beyond the host `cc` (its preprocessor runs
    riscv-tests through §5.3's translator) and Python; the suites that
    fetch riscv-tests (and riscv-opcodes, Q17) skip without network.
14. **Ternary builtins on binary targets.**
    - **Recommended: a compile error** that names `<tern.h>`. A silent
      emulation would hide trivm-only code. tern.h already gives the
      portable versions (ARCH.md C3).
15. **The RV64 machine in trivm (new).** Not decided, needed by stage 4
    (stage 2 needs only §5.4's host calls):
    - the memory map: where RAM starts and where the kernel is linked;
    - the devices: trivm's own (console, disk, timer, IRQ controller,
      NIC, harts) at an MMIO window, so trinix's drivers stay the same
      logic, or standard ones (a 16550 UART, virtio, CLINT, PLIC);
    - what starts the kernel and in which mode: trinix's BIOS for
      riscv64 in M mode handing over in S mode, or the kernel in M mode;
      and how boot information reaches it (trivm's `struct bootinfo`,
      or a device tree);
    - whether `trivm -m rv64` runs N harts as host threads, as trivm
      does.
    - Built so far (docs/ISA-RV64.md): RAM at 0x80000000, the CLINT
      at 0x02000000 with Sstc, trivm's devices at 0x10000000 (register
      -k at +8k) with SEIP as the device interrupt, struct bootinfo at
      the last page of RAM (a1), the program entered in M mode, one
      hart.
    - Decided by the kernel port (2026-11-27, docs/ARCH-PORT.md "The
      RV64 port"): no BIOS; the kernel's first instructions in M mode
      drop it into S mode, where it runs with Sv39 and Sstc; trivm's own
      devices. Still open: the NIC and more harts.
16. **riscv-tests through a translator (new).** riscv-tests are GNU
    assembler sources, and tas has no GNU syntax. §5.3 proposes the
    host preprocessor plus a small translator script of ours
    (tests/rv64/gnu2tas.py). The alternative is accepting a few GNU
    forms in tas only for these files, which the decision on syntax
    rules out. To confirm. Meanwhile (docs/ISA-RV64.md "Tests") a
    Python assembler of the harness, tests/rv64/core/rvasm.py, assembles the
    expanded tests straight to ELF64.
17. **riscv-opcodes as the encoding oracle (new).** Recommended, not
    decided: riscv-tests check behaviour only. The machine-readable
    opcode table (BSD-3-Clause, fetched at a pinned revision like
    riscv-tests) gives tas's encoder and the core's decoder a reference
    neither of them wrote (§5.2). Also proposals of this design, not
    decisions: the host calls (`ECALL` with a7, `trivm -m rv64
    --host-calls`, docs/ISA-RV64.md, §5.4) and the riscv64 data
    directive sizes (`.word` 4 bytes, TOOLCHAIN-RV64.md §3.6).
