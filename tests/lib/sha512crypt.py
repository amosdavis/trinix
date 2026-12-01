#!/usr/bin/env python3
"""tests/lib/sha512crypt.py - SHA-512-crypt ($6$, Drepper's specification)
on the host, from hashlib, to check trinix's libc crypt() against.

    python3 -I tests/lib/sha512crypt.py PASSWORD SALT [ROUNDS]
    python3 -I tests/lib/sha512crypt.py --selftest
"""
import hashlib, sys

B64 = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"


def sha512_crypt(p, s, rounds=None):
    p, s = p.encode(), s.encode()[:16]
    r = 5000 if rounds is None else min(max(rounds, 1000), 999999999)
    b = hashlib.sha512(p + s + p).digest()
    a = hashlib.sha512(p + s)
    n = len(p)
    while n > 64:
        a.update(b)
        n -= 64
    a.update(b[:n])
    n = len(p)
    while n:
        a.update(b if n & 1 else p)
        n >>= 1
    a = a.digest()
    dp = hashlib.sha512(p * len(p)).digest()
    pp = (dp * (len(p) // 64 + 1))[:len(p)]
    ds = hashlib.sha512(s * (16 + a[0])).digest()
    ss = ds[:len(s)]
    for i in range(r):
        c = hashlib.sha512()
        c.update(pp if i & 1 else a)
        if i % 3:
            c.update(ss)
        if i % 7:
            c.update(pp)
        c.update(a if i & 1 else pp)
        a = c.digest()
    out = ""
    for k in range(21):
        t = [(k, k + 21, k + 42), (k + 21, k + 42, k), (k + 42, k, k + 21)][k % 3]
        w = a[t[0]] << 16 | a[t[1]] << 8 | a[t[2]]
        for _ in range(4):
            out += B64[w & 63]
            w >>= 6
    w = a[63]
    for _ in range(2):
        out += B64[w & 63]
        w >>= 6
    head = "$6$" + ("rounds=%d$" % r if rounds is not None else "")
    return head + s.decode() + "$" + out


def selftest():
    # the first two examples of Drepper's specification
    assert sha512_crypt("Hello world!", "saltstring") == \
        "$6$saltstring$svn8UoSVapNtMuq1ukKS4tPQd8iKwSMHWjl/O817G3uBnIFNjnQJuesI68u4OTLiBFdcbYEdFCoEOfaS35inz1"
    assert sha512_crypt("Hello world!", "saltstringsaltstring", 10000) == \
        "$6$rounds=10000$saltstringsaltst$OW1/O6BYHV6BcXZu8QVeXbDWra3Oeqh0sbHbbMCVNSnCM/UrjmM0Dp8vOuZeHBy/YTBmSK6H9qs/y3RnOaw5v."
    print("sha512crypt: selftest ok")


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        selftest()
    else:
        print(sha512_crypt(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else None))
