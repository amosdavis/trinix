"""rvasm.py - a small RV64IMAFD assembler for the rv64 test suite only.

It reads the GNU assembler subset that riscv-tests' -p- tests use after
the host's C preprocessor (and our env/riscv_test.h), and our own test
programs in the same syntax, and writes a static ELF64 executable:
text at 0x80000000, data at the next 4096-byte boundary. Anything it
does not know is an error, so a new construct in the tests shows up as
a failure, never as a silent difference. It is a stand-in until tas
assembles RV64 (docs/TOOLCHAIN-TARGETS-PLAN.md section 5.3, Q16).
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rvexpr import Expr, AsmError  # noqa: E402
from rvenc import REGS, CSRS, encode  # noqa: E402
from rvfp import encode_fp, float_bits, FORMATS  # noqa: E402

TEXT_BASE = 0x80000000


class Assembler:
    def __init__(self):
        self.syms = {}          # name -> (section, offset) or ("abs", value)
        self.weak = set()
        self.numeric = {}       # label number -> [(stmt index, section, offset)]

    # ---- operands ----
    def reg(self, s):
        s = s.strip()
        if s not in REGS:
            raise AsmError(f"not a register: {s!r}")
        return REGS[s]

    def csr(self, s):
        s = s.strip()
        return CSRS[s] if s in CSRS else self.const(s) & 0xFFF

    def value(self, text):
        """the value of an expression at the current statement (pass 2)"""
        return Expr(text).eval(self.lookup)

    def const(self, text):
        v = Expr(text).eval(self.lookup_const)
        return v

    def lookup_const(self, name):
        sym = self.syms.get(name)
        if sym and sym[0] == "abs":
            return sym[1]
        raise AsmError(f"not a constant: {name}")

    def lookup(self, name):
        sym = self.syms.get(name)
        if sym and sym[0] == "abs":
            return sym[1]
        if name == "." or not self.final:  # the layout pass: offsets come out 0

            return self.pc
        m = re.fullmatch(r"(\d+)([bf])", name)
        if m:
            defs = self.numeric.get(m.group(1), [])
            if m.group(2) == "b":
                cand = [d for d in defs if d[0] <= self.idx]
                if not cand:
                    raise AsmError(f"no label {m.group(1)} before")
                d = cand[-1]
            else:
                cand = [d for d in defs if d[0] > self.idx]
                if not cand:
                    raise AsmError(f"no label {m.group(1)} after")
                d = cand[0]
            return self.base[d[1]] + d[2]
        if name not in self.syms:
            if name in self.weak:
                return 0
            raise AsmError(f"undefined symbol {name}")
        sec, off = self.syms[name]
        return off if sec == "abs" else self.base[sec] + off

    def is_weak_undef(self, text):
        t = text.strip()
        return t in self.weak and t not in self.syms

    def mem(self, s):
        """offset(reg) or (reg)"""
        m = re.fullmatch(r"\s*(.*?)\s*\(\s*([\w.]+)\s*\)\s*", s)
        if not m:
            raise AsmError(f"not a memory operand: {s!r}")
        off = self.value(m.group(1)) if m.group(1) else 0
        return off, self.reg(m.group(2))

    # ---- statements ----
    def statements(self, text):
        """[(labels, mnemonic, operands)], comments gone, ';' split"""
        out = []
        for line in text.splitlines():
            line = re.sub(r"#.*", "", line)
            for part in split_top(line, ";"):
                labels = []
                while True:
                    m = re.match(r"\s*([A-Za-z_.$][\w.$]*|\d+)\s*:(?!=)", part)
                    if not m:
                        break
                    labels.append(m.group(1))
                    part = part[m.end():]
                part = part.strip()
                mn, ops = "", []
                if part:
                    m = re.match(r"(\S+)\s*(.*)", part)
                    mn, rest = m.group(1), m.group(2)
                    ops = [o.strip() for o in split_top(rest, ",")] if rest.strip() else []
                if labels or mn:
                    out.append((labels, mn if mn.startswith(".") else mn.lower(), ops))
        return rept(out)

    def run(self, text):
        """passes until the layout is stable: the first with every label
        at the statement's own address, then with the last pass's
        addresses; a branch out of reach becomes a long one for good"""
        stmts = self.statements(text)
        self.long = set()
        self.final = False
        self.base = {"text": TEXT_BASE, "data": TEXT_BASE}
        self.passes(stmts)
        self.final = True
        for _ in range(20):
            before = (dict(self.syms), dict(self.numeric), set(self.long), dict(self.base))
            self.base = {"text": TEXT_BASE,
                         "data": TEXT_BASE + (len(self.out["text"]) + 4095) // 4096 * 4096}
            self.passes(stmts)
            if before == (self.syms, self.numeric, self.long, self.base):
                return self.out
        raise AsmError("the layout does not settle")

    def passes(self, stmts):
        self.out = {"text": bytearray(), "data": bytearray()}
        self.sec, self.stack = "text", []
        self.newsyms = {k: v for k, v in self.syms.items() if v[0] == "abs"}
        self.newnumeric = {}
        for self.idx, (labels, mn, ops) in enumerate(stmts):
            try:
                self.statement(labels, mn, ops)
            except AsmError as e:
                raise AsmError(f"statement {self.idx + 1} ({mn} {', '.join(ops)}): {e}")
        self.syms, self.numeric = self.newsyms, self.newnumeric

    def here(self):
        return len(self.out[self.sec])

    def statement(self, labels, mn, ops):
        self.pc = self.base[self.sec] + self.here()
        for lab in labels:
            if lab.isdigit():
                self.newnumeric.setdefault(lab, []).append((self.idx, self.sec, self.here()))
            else:
                if lab in self.newsyms:
                    raise AsmError(f"{lab} defined twice")
                self.newsyms[lab] = (self.sec, self.here())
        if not mn:
            return
        if mn.startswith("."):
            return self.directive(mn, ops)
        words = encode_fp(self, mn, ops, self.pc)
        for w in encode(self, mn, ops, self.pc) if words is None else words:
            self.emit(struct.pack("<I", w & 0xFFFFFFFF))

    def emit(self, data):
        self.out[self.sec] += data

    def align(self, n):
        pad = -self.here() % n
        if self.sec == "text":
            while pad % 4:
                self.emit(b"\0")
                pad -= 1
            self.emit(struct.pack("<I", 0x13) * (pad // 4))
        else:
            self.emit(b"\0" * pad)

    def section(self, name):
        if name.startswith(".text"):
            self.sec = "text"
        elif re.match(r"\.(s?data|rodata|s?bss|tohost)(\.|$)", name):
            self.sec = "data"
        else:
            raise AsmError(f"unknown section {name}")

    def directive(self, d, ops):
        size = {".byte": 1, ".half": 2, ".short": 2, ".2byte": 2, ".word": 4, ".4byte": 4,
                ".long": 4, ".dword": 8, ".quad": 8, ".8byte": 8}
        if d in size:
            for o in ops:
                v = self.value(o) & ((1 << (8 * size[d])) - 1)
                self.emit(v.to_bytes(size[d], "little"))
        elif d in FORMATS:
            size = 8 if d == ".double" else 4
            for o in ops:
                self.emit(float_bits(o, d).to_bytes(size, "little"))
        elif d in (".text", ".data", ".bss"):
            self.section(d)
        elif d == ".section":
            self.section(ops[0])
        elif d == ".pushsection":
            self.stack.append(self.sec)
            self.section(ops[0])
        elif d == ".popsection":
            self.sec = self.stack.pop()
        elif d in (".align", ".p2align"):
            self.align(1 << self.const(ops[0]))
        elif d == ".balign":
            self.align(self.const(ops[0]))
        elif d in (".zero", ".skip", ".space"):
            fill = self.const(ops[1]) & 255 if len(ops) > 1 else 0
            self.emit(bytes([fill]) * self.const(ops[0]))
        elif d == ".fill":
            rep = self.const(ops[0])
            sz = self.const(ops[1]) if len(ops) > 1 else 1
            v = self.value(ops[2]) if len(ops) > 2 else 0
            self.emit((v & ((1 << (8 * sz)) - 1)).to_bytes(sz, "little") * rep)
        elif d in (".string", ".asciz", ".ascii"):
            for o in ops:
                s = o.strip()
                if not (s.startswith('"') and s.endswith('"')):
                    raise AsmError(f"not a string: {o}")
                b = s[1:-1].encode().decode("unicode_escape").encode("latin-1")
                self.emit(b + (b"" if d == ".ascii" else b"\0"))
        elif d in (".set", ".equ"):
            v = ("abs", self.const(ops[1]))
            self.syms[ops[0].strip()] = self.newsyms[ops[0].strip()] = v
        elif d in (".globl", ".global", ".type", ".size", ".file", ".ident"):
            pass
        elif d == ".weak":
            self.weak.update(o.strip() for o in ops)
        elif d == ".option":
            if ops and ops[0].strip() == "rvc":
                raise AsmError(".option rvc: no compressed instructions")
        else:
            raise AsmError(f"unknown directive {d}")


def no_symbols(name):
    raise AsmError(f"{name}: .rept takes a number")


def rept(stmts):
    """expand .rept N ... .endr"""
    out, i = [], 0
    while i < len(stmts):
        labels, mn, ops = stmts[i]
        if mn != ".rept":
            out.append(stmts[i])
            i += 1
            continue
        if labels:
            out.append((labels, "", []))
        depth, j = 1, i + 1
        while j < len(stmts) and depth:
            depth += {".rept": 1, ".endr": -1}.get(stmts[j][1], 0)
            j += 1
        if depth:
            raise AsmError(".rept without .endr")
        body = rept(stmts[i + 1:j - 1])
        out += body * Expr(ops[0]).eval(no_symbols)
        i = j
    return out


def split_top(s, sep):
    """split at sep outside parentheses and quotes"""
    out, depth, cur, quote = [], 0, "", False
    for c in s:
        if c == '"':
            quote = not quote
        elif not quote and c == "(":
            depth += 1
        elif not quote and c == ")":
            depth -= 1
        if c == sep and depth == 0 and not quote:
            out.append(cur)
            cur = ""
        else:
            cur += c
    out.append(cur)
    return out


def elf(out, entry):
    """a static ELF64 for RISC-V: a text and a data PT_LOAD"""
    segs = [(TEXT_BASE, bytes(out["text"]), 5)]
    if out["data"]:
        base = TEXT_BASE + (len(out["text"]) + 4095) // 4096 * 4096
        segs.append((base, bytes(out["data"]), 6))
    phoff, off = 64, 4096
    hdr = b"\x7fELF" + bytes([2, 1, 1, 0]) + bytes(8)
    hdr += struct.pack("<HHIQQQIHHHHHH", 2, 243, 1, entry, phoff, 0, 0, 64, 56,
                       len(segs), 64, 0, 0)
    ph, body = b"", b""
    for addr, data, flags in segs:
        ph += struct.pack("<IIQQQQQQ", 1, flags, off + len(body), addr, addr,
                          len(data), len(data), 4096)
        body += data + b"\0" * (-len(data) % 4096)
    return (hdr + ph).ljust(4096, b"\0") + body


def assemble(text):
    """source text -> ELF bytes; raises AsmError"""
    a = Assembler()
    out = a.run(text)
    entry = a.lookup("_start") if "_start" in a.syms else TEXT_BASE
    return elf(out, entry)


def main(argv):
    if len(argv) != 4 or argv[1] != "-o":
        print("usage: rvasm.py -o out.elf in.s", file=sys.stderr)
        return 64
    try:
        data = assemble(open(argv[3]).read())
    except AsmError as e:
        print(f"rvasm: {argv[3]}: {e}", file=sys.stderr)
        return 1
    with open(argv[2], "wb") as f:
        f.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
