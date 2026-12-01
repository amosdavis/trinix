#!/usr/bin/env python3
"""tests/boot/flip.py IMG BLOCK WORD - change one trit of one word of a
disk image (words are little-endian u64 of BCT trits, 2 bits a trit:
00 = 0, 01 = +1, 10 = -1), to damage a kernel slot on purpose."""
import struct, sys

img, block, word = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
off = (block * 729 + word) * 8
with open(img, "r+b") as f:
    f.seek(off)
    v = struct.unpack("<Q", f.read(8))[0]
    v = v & ~3 if v & 3 else v | 1          # the lowest trit: 0 <-> +1, or -1 -> 0
    f.seek(off)
    f.write(struct.pack("<Q", v))
