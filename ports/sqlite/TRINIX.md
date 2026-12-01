# SQLite on trinix

SQLite 3.54.1, the amalgamation:
https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
(SHA3-256 92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30),
from https://www.sqlite.org/download.html on 2026-11-28. Its first
commit here is upstream's files unmodified.

- sqlite3.c, sqlite3.h, sqlite3ext.h: the library.
- shell.c: the sqlite3 command-line shell, installed as /bin/sqlite3.
- sqlite3t.c, shellt.c: trinix's build of them (`#include` with the
  pragmas below), so upstream's files keep their names.
- tysql.c: Tryton's sqlite3 module (docs/TRYTON-LIB.md "sqlite3"); with
  the library it is libsqlite3.a, installed as /usr/lib/libsqlite3.a
  (install.trinix) for ty.

License: SQLite is in the public domain (https://www.sqlite.org/copyright.html);
the notice is at the top of each file.

## The build (Makefile.trinix)

    -DSQLITE_THREADSAFE=0       one thread (trinix has threads; not needed)
    -DSQLITE_OMIT_WAL           no write-ahead log: it needs shared memory (mmap)
    -DSQLITE_MAX_MMAP_SIZE=0    no memory-mapped I/O
    -DSQLITE_OMIT_LOAD_EXTENSION  no dlopen
    -DSQLITE_OMIT_LOOKASIDE     its slots are 128 bytes apart, not a whole word
    -DSQLITE_HAVE_ISNAN=1       isnan() from libm: a double is not IEEE bits

The unix VFS is SQLite's own: files through open/pread/pwrite/fsync,
locks through fcntl's POSIX record locks (docs/OS.md "Record locks"),
the rollback journal for transactions. The database file is SQLite's
format, one byte per tryte: `tfs getb` gives the host a file its
sqlite3 opens (suite `sqlite`).

On riscv64 it builds like any other program (`make buildworld
TARGET=riscv64`).

## What the ternary machine needs (trivm)

`#pragma trc byte_char` (unsigned char is a byte, 0..255) and
`#pragma trc int32` (unsigned to int wraps as on 32 bits), as zlib
and bzip2. The rest are changes to sqlite3.c under `#ifdef __trivm__`,
each next to the code it replaces; SQLite assumes bytes where the
machine has trytes and words:

- ROUND8, ROUND8P, ROUNDDOWN8 round to 24 (8 and 3), and
  EIGHT_BYTE_ALIGNMENT checks words: a word must be 3-aligned.
- pcache1: the page header after a page's data goes to the next
  multiple of 24 (PCACHE1_HDR): a page size is a power of two.
- A double is ternary (45 trits) and a 64-bit integer two words (6
  trytes, not 8): the memcpy()s between a double and the u64 of its
  IEEE-754 bits are sqlite3TrinixFromBits/ToBits, conversions by exact
  powers of two; other 8- and 4-byte copies between integers
  (sqlite3DecOrHexToI64, sqlite3GetInt32, sqlite3VdbeAddDouble) are
  assignments; chacha_block copies `sizeof x`, not 64.
- ONE/TWO/THREE_BYTE_INT take a byte's sign by hand (a signed char is
  a tryte), and a record's 4-byte integer is `(int)y`, not `*(int*)&y`.
- Two digits written as one u16 are a memcpy of 2.
- The PRNG: its state is built from bytes into words and its output
  block spread into 64 bytes; callers that fill an integer
  (`sqlite3_randomness(sizeof x, &x)`) take sqlite3TrinixRandom()
  instead. The journal's checksum nonce was not a valid u32 before,
  and a rollback then skipped the journal's pages.

## Known limits

- REAL arithmetic is ternary (about 71 bits), each result rounded to
  the nearest IEEE double only when it is stored or printed. Results
  print as SQLite prints them, except where the exact IEEE result is a
  tie between two doubles: 0.1+0.2 prints 0.3 (the host: 0.30000000000000004).
- Text is UTF-8 bytes to SQLite, while a trinix file of text holds a
  code point per tryte: ASCII is the same both ways; non-ASCII text
  passes through as its code points, not UTF-8. The shell's box mode
  draws with UTF-8 lines, which the console shows as bytes; -list,
  -csv and the like are plain.
- No WAL, no mmap, no threads (the flags above).

## Tests

tests/sqlite/run.sh: tables, indexes, joins, group by and having,
aggregates, subqueries, integer edges (2^63-1, overflow to REAL),
text and printf functions, transactions with rollback and savepoints,
a database file reopened by a second process; the output equals the
host's sqlite3 byte for byte, and the host's sqlite3 reads the file
trinix wrote (integrity_check, the same .dump).
