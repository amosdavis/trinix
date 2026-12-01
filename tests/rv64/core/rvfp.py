"""rvfp.py - the F and D extensions for rvasm.py: f registers, the
instructions and pseudo instructions of the GNU assembler that
riscv-tests use, and .float/.double data (decimal text rounded once,
exactly, to the format, as gas does)."""
import re
from fractions import Fraction

from rvexpr import AsmError
from rvenc import i_type, s_type, u_type, r_type, pcrel

FREGS = {f"f{i}": i for i in range(32)}
FREGS.update({f"ft{i}": i for i in range(8)})
FREGS.update({"fs0": 8, "fs1": 9})
FREGS.update({f"fa{i}": 10 + i for i in range(8)})
FREGS.update({f"fs{i}": 16 + i for i in range(2, 12)})
FREGS.update({f"ft{i}": 20 + i for i in range(8, 12)})
RMS = {"rne": 0, "rtz": 1, "rdn": 2, "rup": 3, "rmm": 4, "dyn": 7}
FMTS = {"s": 0, "d": 1}
ARITH = {"fadd": 0, "fsub": 1, "fmul": 2, "fdiv": 3}
FIXED = {"fsgnj": (4, 0), "fsgnjn": (4, 1), "fsgnjx": (4, 2), "fmin": (5, 0), "fmax": (5, 1)}
CMP = {"fle": 0, "flt": 1, "feq": 2}
FUSED = {"fmadd": 0x43, "fmsub": 0x47, "fnmsub": 0x4B, "fnmadd": 0x4F}
INTS = {"w": 0, "wu": 1, "l": 2, "lu": 3}
SIGN = {"fmv": "fsgnj", "fneg": "fsgnjn", "fabs": "fsgnjx"}
# csr pseudo instructions: name -> (csr, funct3 of the register form)
CSRP = {"fssr": 3, "fscsr": 3, "fsrm": 2, "fsflags": 1}
CSRR = {"frcsr": 3, "frsr": 3, "frrm": 2, "frflags": 1}


def freg(s):
    s = s.strip()
    if s not in FREGS:
        raise AsmError(f"not an f register: {s!r}")
    return FREGS[s]


def rm_of(ops, k, default=7):
    """the rounding mode operand at index k, if there"""
    if len(ops) == k:
        return default
    if len(ops) == k + 1 and ops[k].strip() in RMS:
        return RMS[ops[k].strip()]
    raise AsmError(f"bad operands {', '.join(ops)}")


def encode_fp(a, mn, ops, pc):
    """the words of an F or D instruction, or None for anything else"""
    n = len(ops)
    if mn in ("flw", "fld", "fsw", "fsd"):
        f3 = 2 if mn[2] == "w" else 3
        r = freg(ops[0])
        load = mn[1] == "l"
        if n == 2:
            off, rs1 = a.mem(ops[1])
            return [i_type(0x07, f3, r, rs1, off) if load else
                    s_type(f3, rs1, r, off) | 0x04]
        if n != 3:
            raise AsmError(f"{mn} takes 2 or 3 operands")
        rt = a.reg(ops[2])                         # symbol, temporary register
        hi, lo = pcrel(a, a.value(ops[1]), pc)
        return [u_type(0x17, rt, hi),
                i_type(0x07, f3, r, rt, lo) if load else s_type(f3, rt, r, lo) | 0x04]
    if mn in CSRR:
        if n != 1:
            raise AsmError(f"{mn} takes 1 operand")
        return [CSRR[mn] << 20 | 2 << 12 | a.reg(ops[0]) << 7 | 0x73]
    m = re.fullmatch(r"(fscsr|fssr|fsrm|fsflags)(i?)", mn)
    if m:
        if n not in (1, 2):
            raise AsmError(f"{mn} takes 1 or 2 operands")
        rd = a.reg(ops[0]) if n == 2 else 0
        if m.group(2):
            v = a.value(ops[-1])
            if not 0 <= v <= 31:
                raise AsmError("CSR immediate out of range")
            return [CSRP[m.group(1)] << 20 | v << 15 | 5 << 12 | rd << 7 | 0x73]
        return [CSRP[m.group(1)] << 20 | a.reg(ops[-1]) << 15 | 1 << 12 | rd << 7 | 0x73]
    m = re.fullmatch(r"(f[a-z]+)\.([sd])", mn)
    if m and m.group(1) in SIGN:
        if n != 2:
            raise AsmError(f"{mn} takes 2 operands")
        mn, ops, n = f"{SIGN[m.group(1)]}.{m.group(2)}", [ops[0], ops[1], ops[1]], 3
        m = re.fullmatch(r"(f[a-z]+)\.([sd])", mn)
    if m and m.group(1) in ("fgt", "fge"):
        mn, ops = ("flt" if m.group(1) == "fgt" else "fle") + "." + m.group(2), [ops[0], ops[2], ops[1]]
        m = re.fullmatch(r"(f[a-z]+)\.([sd])", mn)
    if m:
        name, fmt = m.group(1), FMTS[m.group(2)]
        if name in ARITH:
            return [r_type(0x53, rm_of(ops, 3), ARITH[name] << 2 | fmt,
                           freg(ops[0]), freg(ops[1]), freg(ops[2]))]
        if name == "fsqrt":
            return [r_type(0x53, rm_of(ops, 2), 0x0B << 2 | fmt, freg(ops[0]), freg(ops[1]), 0)]
        if name in FIXED:
            if n != 3:
                raise AsmError(f"{mn} takes 3 operands")
            f5, f3 = FIXED[name]
            return [r_type(0x53, f3, f5 << 2 | fmt, freg(ops[0]), freg(ops[1]), freg(ops[2]))]
        if name in CMP:
            if n != 3:
                raise AsmError(f"{mn} takes 3 operands")
            return [r_type(0x53, CMP[name], 0x14 << 2 | fmt, a.reg(ops[0]), freg(ops[1]), freg(ops[2]))]
        if name == "fclass":
            if n != 2:
                raise AsmError(f"{mn} takes 2 operands")
            return [r_type(0x53, 1, 0x1C << 2 | fmt, a.reg(ops[0]), freg(ops[1]), 0)]
        if name in FUSED:
            if n not in (4, 5):
                raise AsmError(f"{mn} takes 4 or 5 operands")
            return [freg(ops[3]) << 27 | fmt << 25 | freg(ops[2]) << 20 | freg(ops[1]) << 15 |
                    rm_of(ops, 4) << 12 | freg(ops[0]) << 7 | FUSED[name]]
    m = re.fullmatch(r"fcvt\.([a-z]+)\.([a-z]+)", mn)
    if m:
        to, frm = m.groups()
        if to in FMTS and frm in FMTS and to != frm:          # fcvt.s.d, fcvt.d.s
            exact = to == "d"
            return [r_type(0x53, rm_of(ops, 2, 0 if exact else 7), 0x08 << 2 | FMTS[to],
                           freg(ops[0]), freg(ops[1]), FMTS[frm])]
        if to in INTS and frm in FMTS:
            return [r_type(0x53, rm_of(ops, 2), 0x18 << 2 | FMTS[frm],
                           a.reg(ops[0]), freg(ops[1]), INTS[to])]
        if to in FMTS and frm in INTS:
            exact = to == "d" and frm in ("w", "wu")
            return [r_type(0x53, rm_of(ops, 2, 0 if exact else 7), 0x1A << 2 | FMTS[to],
                           freg(ops[0]), a.reg(ops[1]), INTS[frm])]
        raise AsmError(f"unknown instruction {mn}")
    moves = {"fmv.x.w": (0x1C, 0, True), "fmv.x.s": (0x1C, 0, True), "fmv.x.d": (0x1C, 1, True),
             "fmv.w.x": (0x1E, 0, False), "fmv.s.x": (0x1E, 0, False), "fmv.d.x": (0x1E, 1, False)}
    if mn in moves:
        if n != 2:
            raise AsmError(f"{mn} takes 2 operands")
        f5, fmt, to_x = moves[mn]
        rd, rs1 = (a.reg(ops[0]), freg(ops[1])) if to_x else (freg(ops[0]), a.reg(ops[1]))
        return [r_type(0x53, 0, f5 << 2 | fmt, rd, rs1, 0)]
    return None


# ---- .float, .double ----
FORMATS = {".float": (24, -126, 127, 8), ".single": (24, -126, 127, 8),
           ".double": (53, -1022, 1023, 11)}


def float_bits(text, d):
    """the bits of a decimal (or integer, inf, nan) literal in the format
    of directive d, rounded to nearest, ties to even"""
    p, emin, emax, eb = FORMATS[d]
    t = text.strip().lower()
    sign = 0
    if t[:1] in "+-":
        sign, t = t[0] == "-", t[1:].strip()
    sbit = sign << (p - 1 + eb)
    inf = ((1 << eb) - 1) << (p - 1)
    if t in ("inf", "infinity"):
        return sbit | inf
    if t == "nan":
        return sbit | inf | 1 << (p - 2)
    try:
        x = Fraction(t)
    except ValueError:
        raise AsmError(f"not a number: {text!r}")
    if x == 0:
        return sbit
    e = x.numerator.bit_length() - x.denominator.bit_length()
    if Fraction(2) ** e > x:
        e -= 1
    lsb = max(e, emin) - p + 1
    v = x / Fraction(2) ** lsb
    q, r = divmod(v.numerator, v.denominator)
    if 2 * r > v.denominator or (2 * r == v.denominator and q & 1):
        q += 1
    if q >> p:
        q >>= 1
        lsb += 1
    if q < 1 << (p - 1):
        return sbit | q
    if lsb + p - 1 > emax:
        return sbit | inf
    return sbit | (lsb + p - 1 + (1 << (eb - 1)) - 1) << (p - 1) | (q - (1 << (p - 1)))
