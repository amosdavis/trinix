# Lua on trinix

Lua 5.4.7 (https://www.lua.org, MIT: LICENSE), the files of src/ from
lua-5.4.7.tar.gz, sha256
9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30.
Built as upstream's `posix` target (LUA_USE_POSIX): the interpreter
`lua`; `luac` is not built. It is a package (pkg/recipes/lua.recipe),
not part of the base: `pkg install lua`.

The pkg suite runs tests/pkg/lua-check.lua (integers, bitwise
operators, strings and patterns, tables, metatables, coroutines, utf8,
io, the collector) on both machines and compares every line with the
same sources built by the host's cc.

## riscv64

The sources compile and run unchanged. libc gained what the posix
target calls: `_setjmp`/`_longjmp`, `flockfile`/`funlockfile`,
`getc_unlocked`, `fseeko`/`ftello`, `localtime_r` (UTC, as localtime),
`difftime` and `strcoll` (the C locale).

## trivm

The changes are under `#if defined(__trivm__)`, most of them in
luaconf.h, which every file includes:

- `#pragma trc byte_char` and `#pragma trc int32`, as bzip2 has them:
  Lua's `lu_byte` (`unsigned char`) holds GC color bits, opcodes and
  type tags that must wrap at 256, and unsigned 32-bit results stored
  in an `int` must read back as two's complement. Without the first,
  `resetbits` left the GC's color bits set and the collector never
  finished.
- Lua sees the `INT_MAX`, `INT_MIN` and `UCHAR_MAX` of a binary
  machine: trivm's `int` has 41 bits, and Lua's hashes and limits
  (`l_hashfloat`, `luaM_limitN(MAX_INT, ...)`) assume 32; with 41 a
  float key hashed to a negative slot and a vector's limit became -1.
- `size_t` is signed on trivm (`long`), so `~(size_t)0` is -1:
  `MAX_SIZET` is `UINT_MAX` (llimits.h, lstrlib.c, lauxlib.c) and
  `lu_mem`/`l_mem` are `unsigned long`/`long` (LUAI_UMEM/LUAI_MEM).
- `sizeof(lua_Integer) * CHAR_BIT` is 6 trytes of 9 trits: the shift
  limit `NBITS` is 64 (lvm.c) and string.pack's byte `NB` is 8 bits.
- `luaO_utf8esc` keeps the low 8 bits of the first byte, as the cast to
  a binary `char` would.
- Text goes through the byte view (`<tbytes.h>`): a script is read as
  UTF-8 (lauxlib.c getF) and print and io.write turn UTF-8 back into
  code points (luai_tbwrite), so `print("привет")` shows Cyrillic.
  io.read still reads a file's trytes as they are, so it is right for
  ASCII and for files written as bytes.

What differs from Lua on a binary machine, by the machine: floats are
ternary doubles (no -0.0; 1e300 * 1e10 is 1e+310, not inf; `%a` is not
supported), and trinix text holds code points up to U+2671 (a tryte),
so `utf8.char(128512)` cannot print as one character.
