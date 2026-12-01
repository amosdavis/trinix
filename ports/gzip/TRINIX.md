# gzip on trinix

zlib 1.3.1 (https://zlib.net, zlib license: LICENSE, README.zlib),
sha256 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
of zlib-1.3.1.tar.gz. Only the deflate/inflate core is built (no gz*
file API). The front end, gzip.c, is written for trinix (GNU gzip needs
gnulib); it is also installed as gunzip and zcat.

## Trytes and bytes

A trinix file is trytes, the gzip format is bytes. gzip compresses the
byte view of a file (<tbytes.h>): a tryte v >= 0 is the UTF-8 of v, a
negative tryte a 4-byte sequence above U+10000. So a text file's .gz is
the one a binary machine makes from the same text, and any trinix file,
binaries too, comes back exactly. A .gz file holds one byte (0..255)
per tryte; `tfs putb`/`tfs getb` move such files to and from the host.
On a byte machine (riscv64) a file is bytes, and gzip reads and writes
it as it is.

## Changes to zlib, marked `__trivm__` (the machine) or `__trinix__` (zutil.c: no gz* file API)

- zconf.h: `#pragma trc byte_char` (unsigned char is a byte, not a
  whole tryte: zlib relies on casts like `(unsigned char)(w >> 8)`),
  and STDC (trc does not define `__STDC__`).
- zutil.h, crc32.c: no 64-bit or braided CRC. A braided CRC reads bytes
  as machine words, and a trinix word is three trytes.
- crc32.c: crc32_z computes in trits. Bit 0 is the trit +1 and bit 1
  the trit -1, so XOR is a tritwise product (TMUL, `__tmul`) instead of
  the software `^`. The CRC is two words of 16 trits (bits 0..15,
  16..31) and goes two bytes a step (slicing by two): one TMUL puts both
  bytes in, two trit-field extracts (`__text`) give the two 8-trit table
  indexes, and three TMULs combine the table entries with the high word;
  the tables are indexed by the 8-trit values directly. The binary CRC is
  converted only on entry and exit, so the API and the results are
  unchanged.
- zutil.c: no gzguts.h.
- zutil.h, zutil.c: zmemcpy is z_tmemcpy. libc's memcpy moves words only
  when both ends are word aligned and otherwise loops a tryte at a time;
  zlib's copies (input into the window, the window slide by 32768, a
  multiple of no word) mostly are not. z_tmemcpy aligns both when their
  distance allows it and then calls memcpy, or copies eight trytes a
  round.
- deflate.c, deflate.h, trees.c: C bit operators are software on
  trinix, so the hot ones are arithmetic: the hash is
  `(h * 2^shift + c) mod hash_size` (it still depends only on the last
  three bytes; the output stays valid deflate but need not match other
  zlib builds byte for byte), and the bit buffer adds the next field
  instead of or-ing it in (the bits do not overlap). prev[] is indexed
  by the position itself (below).
- deflate.c: longest_match is rewritten for trc (the upstream code is
  the #else): signed word locals, since unsigned ones wrap modulo 2^32
  after every step and char locals live in memory; the hottest declared
  first, so trc gives them registers; `window + best_len` kept in a
  register, so rejecting a chain entry costs one load; bytes compared
  through a register at constant offsets; the chain loop unrolled twice.
  Same matches, same output.
- deflate.c: deflate_slow keeps its state (strstart, lookahead, ins_h,
  match and previous lengths) in signed locals, writes it back to the
  state around fill_window, longest_match and the block flushes, and
  spells out the hash insert and the symbol tally with the same
  arithmetic (frequencies counted through word pointers: they stay below
  2^16, so the ush wrap is dropped). The strings inside a match go into
  the hash chains in slow_insert, a small function with registers of its
  own.
- deflate.c: prev[] has 2 * w_size entries indexed by the window
  position itself instead of `pos & w_mask`, so following a chain is one
  load; slide_hash moves the upper half down (and works through word
  pointers). The entry a chain reaches is the same as upstream's: a
  position and the one w_size later never both lie within MAX_DIST.
- trees.c: compress_block keeps the bit buffer in locals and sends a
  field as `value * 2^bi_valid` (a table), writing 16 bits out as soon
  as more than 16 are held: send_bits' rule, so the bytes and the final
  bi_buf/bi_valid are upstream's.
- inffast.c: inflate_fast keeps the bit buffer by arithmetic: `hold &
  mask` is `hold % 2^n`, `hold >>= n` is `hold / 2^n`, `b << bits` is
  `b * 2^bits`, with the powers of two from a table (the helpers in
  rt.c cost a call and a search or a loop each). The op tests are
  ranges, the locals signed words.

Every change keeps the output: gzip makes the same .gz files at every
level as the build before these changes, byte for byte.

## gzip.c

gzip.c does the byte view itself instead of calling tb_read and
tb_write, which convert a tryte at a time through memcpy; stdout is also
line buffered, so `gunzip -c` went through fputc per tryte and a write
per line. Same bytes as <tbytes.h>: a tryte v >= 0 is the UTF-8 of v, a
negative one the 4-byte sequence of 0x10000 - v; a byte that starts no
valid sequence is a tryte of its own value; a sequence cut by the end of
the stream is written byte by byte. It converts 19683-tryte blocks (one,
two, three and four byte sequences inline, ASCII four at a time), reads
and writes them with read(2) and write(2), and writes whole disk blocks
(the kernel then copies words and fills each block once).

gzip options: -c -d -f -h -k -l -n -N -q -t -v -V -1..-9, --fast,
--best and the long names. Not supported: -r, -S.
