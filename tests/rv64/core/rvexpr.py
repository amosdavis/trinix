"""rvexpr.py - expressions of the GNU assembler for rvasm.py.

64-bit arithmetic that wraps after every operation, as gas computes on
a 64-bit host; `>>` is a logical shift (gas shifts the unsigned value).
Precedence is gas's, not C's: unary operators, then * / % << >>, then
| & ^, then + -. %hi() and %lo() split an address for lui/auipc and
the 12-bit immediate that follows.
"""
import re


class AsmError(Exception):
    pass


def wrap64(v):
    v &= (1 << 64) - 1
    return v - (1 << 64) if v >> 63 else v


TOKEN = re.compile(r"""\s*(?:
    (?P<num>0[xX][0-9a-fA-F]+|0[bB][01]+|\d+(?![bf\w]))|
    (?P<local>\d+[bf])(?!\w)|
    (?P<chr>'(?:\\.|[^\\'])')|
    (?P<reloc>%(?:hi|lo|pcrel_hi|pcrel_lo))|
    (?P<name>[A-Za-z_.$][\w.$]*)|
    (?P<op><<|>>|[-+*/%&|^~!()]))""", re.X)

LEVELS = [("+", "-"), ("|", "&", "^"), ("*", "/", "%", "<<", ">>")]


def hi20(v):
    return ((v + 0x800) >> 12) & 0xFFFFF


def lo12(v):
    return ((v & 0xFFF) ^ 0x800) - 0x800


class Expr:
    def __init__(self, text):
        self.text = text
        self.toks = []
        pos = 0
        text = text.strip()
        while pos < len(text):
            m = TOKEN.match(text, pos)
            if not m or m.end() == pos:
                raise AsmError(f"bad expression: {self.text!r}")
            pos = m.end()
            kind = m.lastgroup
            self.toks.append((kind, m.group(kind)))
        if not self.toks:
            raise AsmError("empty expression")

    def eval(self, lookup):
        self.lookup = lookup
        self.i = 0
        v = self.binary(0)
        if self.i != len(self.toks):
            raise AsmError(f"bad expression: {self.text!r}")
        return v

    def peek(self):
        return self.toks[self.i] if self.i < len(self.toks) else (None, None)

    def binary(self, level):
        if level == len(LEVELS):
            return self.unary()
        v = self.binary(level + 1)
        while True:
            kind, t = self.peek()
            if kind != "op" or t not in LEVELS[level]:
                return v
            self.i += 1
            r = self.binary(level + 1)
            v = wrap64(apply(t, v, r))

    def unary(self):
        kind, t = self.peek()
        if kind is None:
            raise AsmError(f"bad expression: {self.text!r}")
        self.i += 1
        if kind == "op" and t in "-~+!":
            v = self.unary()
            return wrap64({"-": -v, "~": ~v, "+": v, "!": int(v == 0)}[t])
        if kind == "op" and t == "(":
            v = self.binary(0)
            if self.peek() != ("op", ")"):
                raise AsmError(f"missing ) in {self.text!r}")
            self.i += 1
            return v
        if kind == "num":
            if t[:2] in ("0x", "0X"):
                return wrap64(int(t, 16))
            if t[:2] in ("0b", "0B"):
                return wrap64(int(t, 2))
            return wrap64(int(t, 8) if len(t) > 1 and t[0] == "0" else int(t))
        if kind == "chr":
            body = t[1:-1]
            return ord({"\\n": "\n", "\\t": "\t", "\\0": "\0"}.get(body, body[-1]))
        if kind == "reloc":
            if t not in ("%hi", "%lo"):
                raise AsmError(f"{t} is not supported")
            if self.peek() != ("op", "("):
                raise AsmError(f"{t} needs (")
            v = self.unary()
            return hi20(v) if t == "%hi" else lo12(v)
        if kind in ("name", "local"):
            return wrap64(self.lookup(t))
        raise AsmError(f"bad expression: {self.text!r}")


def apply(op, a, b):
    if op == "+":
        return a + b
    if op == "-":
        return a - b
    if op == "*":
        return a * b
    if op in ("/", "%"):
        if b == 0:
            raise AsmError("division by zero")
        q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
        return q if op == "/" else a - q * b
    if op == "<<":
        return a << b if 0 <= b < 64 else 0
    if op == ">>":
        return (a & ((1 << 64) - 1)) >> b if 0 <= b < 64 else 0
    if op == "&":
        return a & b
    if op == "|":
        return a | b
    return a ^ b
