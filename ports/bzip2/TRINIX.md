# bzip2 on trinix

bzip2 1.0.8 (https://sourceware.org/bzip2, BSD-style license: LICENSE),
sha256 ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
of bzip2-1.0.8.tar.gz. The library and the upstream bzip2 and
bzip2recover programs; bzip2 is also installed as bunzip2 and bzcat.

Like gzip (ports/gzip/TRINIX.md), bzip2 compresses the byte view of a
file (<tbytes.h>), so text interchanges with binary machines and any
trinix file comes back exactly.

## Changes, marked `__trivm__` (the machine) or `__trinix__` (bzip2.c: full buffering of stdout)

- bzlib.h: `#pragma trc byte_char` (UChar is a byte) and `#pragma trc
  int32` (an unsigned 32-bit value stored in an Int32 wraps to
  negative, as bzip2 expects: `k = ptr[j] - 1; if (k < 0) ...`).
- bzlib.c, bzip2.c: no 4/2/1-byte size checks; int and short are one
  27-trit word here, UInt32 and UInt16 wrap as 32 and 16 bits.
- bzlib.c, blocksort.c: arr2 holds the block (a tryte per byte), the
  UInt16 quadrant after it and a word array after that (see Speed); a
  UInt16 is a word (three trytes), so arr2 is larger and the quadrant
  is word aligned.
- bzip2.c: input is read through the byte view, without myfeof() (its
  fgetc cannot tell a tryte -1 from the end of the file); output is
  written back as trytes.

## Speed

The output is the same as upstream's, byte for byte, and the sorts do
the same work (`bzip2 -vvv` prints the same figures). What changed is
how it is computed. C's `& | ^ >>`, `<<` by a variable and any `<<` or
non-constant `*` on a UInt32 are calls into libc's rt.c here, and every
`+`/`++` on a UInt32 or UInt16 pays for a remainder; plain word
arithmetic and the ternary instructions are one instruction each.

- The CRC is kept as trits while it runs (bzlib_private.h
  `BZ_TCRC_UPDATE`, crctable.c). A bit is a trit, +1 for 0 and -1 for
  1, so XOR is TMUL and a shift by 8 bits is a shift by 8 trits. The
  32 bits are two words of 16 trits. Per byte: one TMUL of the top
  trits with the byte's trits gives the table row (rows are kept as
  trits too, three words apart, so the product shifted right 6 trits
  is the row's offset), then two shifts and two TMULs. Converted to a
  UInt32 once a block (`BZ2_tcrcValue`).
- Bit writer (compress.c) and reader (decompress.c): bsBuff is an Int32
  below 2^32. The fields never overlap, so `|` is `+` and the shifts
  are multiplications or divisions by a power of two from a table. The
  reader keeps exactly the unread bits, so taking n bits is one
  division. The Huffman decoder reads a whole code from the buffer when
  it can top it up to 20 bits from input at hand (the state machine
  still does the rest; topping up never reads past the stream: a
  trailer of 80 bits follows any code).
- Main sort (blocksort.c): ptr and ftab are read as Int32 (`BzPos`),
  all positions and counts. mainGtU is inlined into mainSimpleSort (a
  call with its register saves cost more than most comparisons) and
  compares words, not bytes: `bw[i]` holds the 5 bytes at i (40 bits
  fit a word), so the first 12 bytes are 3 compares, and the quadrant
  array holds `block[i] * 65536 + quadrant[i]`, so each later step is
  one compare. mainQSort3 walks ptr with pointers and skips a level
  when all of a range agree in the next 5 bytes (bw): those
  partitions would leave ptr as it is. mainSort's whole-block loops
  are functions of their own, so their variables get registers.
- Fallback sort (repetitive blocks): the bucket-header bits are a
  tryte each, after eclass in arr2, instead of bits in words (each
  SET_BH/ISSET_BH was one or two helper calls); fmap and eclass are
  Int32.
- huffman.c: `& 0xffffff00` and `|` on weights are a remainder and `+`.
- MTF (compress.c), MTF decoding and the T vector (decompress.c), the
  6-table cost sums (three 12-bit costs a word), bsW for 50 codes, the
  input copy with run-length coding (bzlib.c) and the output loop: the
  same code on Int32 and `char` locals, pointers instead of indices,
  in functions small enough that trc keeps their variables in
  registers (trc hands registers out in declaration order, so the hot
  ones are declared first; `&s` keeps a parameter out of one).
- The decoder's tt entry is the next position * 3^6 + the byte - 128:
  the byte is one TEXT, the position one trit shift.
- bzip2.c: ASCII and two-byte characters of the byte view are encoded
  and decoded inline (tb_encode and tb_write do the rest, so the
  mapping is the library's), and stdout is fully buffered when it is
  not a terminal (line-buffered, fwrite went a character at a time).

Guest instructions, before and after (1 MB of text, 16000 lines of
random words some of them Cyrillic; /bin/ls, about 100K trytes, 230K
bytes in the byte view; file to file):

| operation               | before | after |
|-------------------------|--------|-------|
| bzip2 -9, text          | 2216M  | 587M  |
| bzip2 -9, ls            |  542M  | 165M  |
| bunzip2, text           | 1208M  | 257M  |
| bunzip2, ls             |  278M  |  90M  |
| bzip2 -9, 154K of one repeated line (fallback sort) | 1890M | 300M |
| bunzip2 -c, text, into a file through stdout | 1457M | 259M |

Memory: bzip2 -9 takes about 9 million trytes to compress (a UInt32
is three trytes); a process has 3^16 (docs/OS.md).
