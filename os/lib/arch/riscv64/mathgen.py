"""mathgen.py - the constants of riscv64's libm (math.c, mathexp.c,
mathtrig.c), computed with Python's decimal module from our own series
and printed with 17 significant digits: python3 -I mathgen.py."""
from decimal import Decimal as D, getcontext
from fractions import Fraction as F
import struct

getcontext().prec = 120


def exp(x):
    s, t, k = D(1), D(1), 1
    while True:
        t = t * x / k
        if abs(t) < D(10) ** -115:
            return s
        s += t
        k += 1


def ln(x):
    # ln x = 2 atanh((x-1)/(x+1)), after scaling by powers of 2 near 1
    n = 0
    while x > D(1.5):
        x /= 2
        n += 1
    while x < D(0.75):
        x *= 2
        n -= 1
    y = (x - 1) / (x + 1)
    s, t, k = D(0), y, 1
    while abs(t) > D(10) ** -(getcontext().prec - 2):
        s += t / k
        t = t * y * y
        k += 2
    return 2 * s + n * LN2


def atan_small(x):
    s, t, k = D(0), x, 1
    while abs(t) > D(10) ** -(getcontext().prec - 2):
        s += t / k
        t = -t * x * x
        k += 2
    return s


def atan(x):
    # atan x = 2 atan(x / (1 + sqrt(1 + x^2)))
    y = x / (1 + (1 + x * x).sqrt())
    y = y / (1 + (1 + y * y).sqrt())
    return 4 * atan_small(y)


# ln 2 from atanh(1/3)
y = D(1) / 3
s, t, k = D(0), y, 1
while abs(t) > D(10) ** -(getcontext().prec - 2):
    s += t / k
    t = t * y * y
    k += 2
LN2 = 2 * s
PI = 16 * atan_small(D(1) / 5) - 4 * atan_small(D(1) / 239)


def dbl(v):
    return float(v)


def dd(v):
    h = float(v)
    lo = float(v - D(h))
    return h, lo


def lit(x):
    r = "%.17g" % x
    if "e" not in r and "." not in r and "inf" not in r and "nan" not in r:
        r += ".0"
    return r


def trunc_bits(v, bits):
    """v rounded down to `bits` significant bits"""
    m, e = float(v).hex(), 0
    f = F(v)
    import math
    e = math.floor(math.log2(abs(float(v))))
    scale = F(2) ** (bits - 1 - e)
    return float(F(int(f * scale)) / scale)


out = []
# ln2 split: L1 has 36 bits
L1 = trunc_bits(LN2, 36)
L2 = dbl(LN2 - D(L1))
L3 = dbl(LN2 - D(L1) - D(L2))
out.append("ln2: L1 %s L2 %s L3 %s" % (lit(L1), lit(L2), lit(L3)))
h, l = dd(1 / LN2)
out.append("1/ln2 dd: %s %s" % (lit(h), lit(l)))
h, l = dd(1 / ln(D(10)))
out.append("1/ln10 dd: %s %s" % (lit(h), lit(l)))
h, l = dd(LN2)
out.append("ln2 dd: %s %s" % (lit(h), lit(l)))
h, l = dd(32 / LN2)
out.append("32/ln2: %s" % lit(h))
for name, v in (("pi/2", PI / 2), ("pi", PI), ("3pi/4", 3 * PI / 4), ("pi/4", PI / 4)):
    h, l = dd(v)
    out.append("%s dd: %s %s" % (name, lit(h), lit(l)))

# 2^(j/32)
out.append("exp2tab:")
for j in range(32):
    h, l = dd(exp(LN2 * j / 32))
    out.append("    %s, %s," % (lit(h), lit(l)))

# log table: m in [1+j/64, 1+(j+1)/64): inv = round(128 / c) / 128, c the middle
out.append("logtab (inv, -log inv hi, lo):")
for j in range(64):
    c = 1 + (D(j) + D("0.5")) / 64
    inv = D(round(128 / c)) / 128
    if j == 0:
        inv = D(1)
    h, l = dd(-ln(inv))
    out.append("    %s, %s, %s," % (lit(float(inv)), lit(h), lit(l)))

# atan(j/16)
out.append("atantab:")
for j in range(17):
    h, l = dd(atan(D(j) / 16)) if j else (0.0, 0.0)
    out.append("    %s, %s," % (lit(h), lit(l)))

# 2/pi bits as 28-bit chunks
twoopi = 2 / PI
getcontext().prec = 600
PI2 = 16 * atan_small(D(1) / 5) - 4 * atan_small(D(1) / 239)
v = F(2 / PI2)
bits = int(v * (F(2) ** (28 * 50)))
chunks = []
for i in range(50):
    chunks.append((bits >> (28 * (49 - i))) & ((1 << 28) - 1))
out.append("twoopi chunks: " + ", ".join(str(c) for c in chunks))
getcontext().prec = 120

# Taylor coefficients
import math
out.append("1/k!: " + ", ".join(lit(1 / math.factorial(k)) for k in range(2, 22)))
out.append("1/k: " + ", ".join(lit(1.0 / k) for k in range(2, 26)))
print("\n".join(out))
