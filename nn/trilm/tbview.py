"""tbview.py MODEL.tlm OUT - the byte view (<tbytes.h>) of a converted
model as trinix stores it: each 8-byte word of the TLM1 file (27 trits
in BCT, two bits a trit: tools/wio.h) becomes three trytes, low first,
as tfs put stores it, and each tryte its UTF-8-like encoding
(tb_encode). This is the file trilm.ty offers to download: wget
--tbytes decodes it back into the trytes of /var/db/nn/trilm99m.tlm."""
import sys
import numpy as np

def trytes(words):
    """the three trytes of each word, low first (tools/wio.h get_word)"""
    w = words.view(np.uint64)
    t = np.zeros((len(w), 3), dtype=np.int64)
    for i in range(27):
        code = ((w >> np.uint64(2 * i)) & np.uint64(3)).astype(np.int64)
        t[:, i // 9] += ((code == 1).astype(np.int64) - (code == 2)) * 3 ** (i % 9)
    return t.reshape(-1)


def encode(t):
    c = np.where(t < 0, 0x10000 - t, t)
    n = np.where(c < 0x80, 1, np.where(c < 0x800, 2, np.where(c < 0x10000, 3, 4)))
    out = np.zeros((len(c), 4), dtype=np.uint8)
    one, two, three, four = n == 1, n == 2, n == 3, n == 4
    out[one, 0] = c[one]
    out[two, 0] = 0xC0 + c[two] // 64
    out[two, 1] = 0x80 + c[two] % 64
    out[three, 0] = 0xE0 + c[three] // 4096
    out[three, 1] = 0x80 + c[three] // 64 % 64
    out[three, 2] = 0x80 + c[three] % 64
    out[four, 0] = 0xF0 + c[four] // 262144
    out[four, 1] = 0x80 + c[four] // 4096 % 64
    out[four, 2] = 0x80 + c[four] // 64 % 64
    out[four, 3] = 0x80 + c[four] % 64
    keep = np.arange(4)[None, :] < n[:, None]
    return out[keep].tobytes()


def main():
    words = np.fromfile(sys.argv[1], dtype="<i8")
    with open(sys.argv[2], "wb") as f:
        step = 1 << 20
        for i in range(0, len(words), step):
            f.write(encode(trytes(words[i:i + step])))


if __name__ == "__main__":
    main()
