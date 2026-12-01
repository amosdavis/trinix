"""ulpcmp.py - compare tests/rv64/cc/libm.c's output on riscv64 with the
host's.

    python3 -I tests/rv64/cc/ulpcmp.py GOT WANT

Each line is "NAME ARG... = RESULT", the values as bits in hex (16
digits a double, 8 a float; frexp_e, lround and lrint print integers).
The lines must name the same calls in the same order. A result must be
bit-identical for the exact functions (rounding, remainders, scaling,
sign, min/max, sqrt, fma); the others may differ by one ulp from the
host's. Two NaNs are equal whatever their sign and payload; +0 and -0
are not.

tan, acosh and atanh may differ by more: the host's libm (macOS) was
measured off by up to 3, 2 and 2 ulps on such arguments against a
high-precision reference, where riscv64's results were correctly
rounded. A summary per function goes to stdout; the exit status is 1 on
any violation.
"""
import sys

EXACT = {"fabs", "floor", "ceil", "trunc", "round", "rint", "nearbyint", "sqrt", "fmod",
         "remainder", "copysign", "fmin", "fmax", "fdim", "frexp", "frexp_e", "modf", "modf_i",
         "ldexp", "scalbn", "lround", "lrint", "fma", "sqrtf", "fabsf", "floorf", "ceilf",
         "truncf", "roundf", "fmodf"}
TOL = {"tan": 3, "acosh": 2, "atanh": 2}


def order(v, bits):
    """an integer that orders the values as the floats do"""
    sign = 1 << (bits - 1)
    return -(v & (sign - 1)) if v & sign else v


def isnan(v, bits):
    if bits == 64:
        return (v >> 52) & 2047 == 2047 and v & ((1 << 52) - 1)
    return (v >> 23) & 255 == 255 and v & ((1 << 23) - 1)


def ulps(a, b, bits):
    if isnan(a, bits) and isnan(b, bits):
        return 0
    if isnan(a, bits) or isnan(b, bits):
        return 1 << 62
    if a != b and (a & ~(1 << (bits - 1))) == 0 and (b & ~(1 << (bits - 1))) == 0:
        return 1 << 61                       # +0 against -0
    return abs(order(a, bits) - order(b, bits))


def main():
    got = open(sys.argv[1]).read().splitlines()
    want = open(sys.argv[2]).read().splitlines()
    stats, bad = {}, 0
    if len(got) != len(want):
        print("ulpcmp: %d lines, the host has %d" % (len(got), len(want)))
        bad += 1
    for g, w in zip(got, want):
        gl, wl = g.split(" = "), w.split(" = ")
        if len(gl) != 2 or gl[0] != wl[0]:
            print("ulpcmp: the calls differ: %r against %r" % (g, w))
            return 1
        name = gl[0].split()[0]
        digits = len(gl[1])
        bits = 64 if digits == 16 else 32
        a, b = int(gl[1], 16), int(wl[1], 16)
        if name in ("frexp_e", "lround", "lrint"):
            u = 0 if a == b else 1 << 62
        else:
            u = ulps(a, b, bits)
        tol = 0 if name in EXACT else TOL.get(name, 1)
        n, mx, ex = stats.get(name, (0, 0, 0))
        stats[name] = (n + 1, max(mx, u), ex + (u == 0))
        if u > tol:
            bad += 1
            if bad <= 30:
                print("FAIL %s: riscv64 %s, host %s (%s ulp)" % (gl[0], gl[1], wl[1], u if u < 1 << 60 else "a NaN or sign"))
    for name, (n, mx, ex) in stats.items():
        m = mx if mx < 1 << 60 else "NaN/sign"
        print("libm %-10s %4d calls, %4d exact, max %s ulp" % (name, n, ex, m))
    print("libm: %d calls, %d outside the bounds" % (sum(s[0] for s in stats.values()), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
