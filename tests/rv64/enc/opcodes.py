"""opcodes.py - tas's riscv64 encodings against riscv-opcodes.

    python3 -I tests/rv64/enc/opcodes.py OPCODES_DIR TAS WORKDIR

OPCODES_DIR is a copy of riscv/riscv-opcodes (BSD-3-Clause, copyright
RISC-V International), fetched by tests/rv64/enc/run.sh at a pinned commit;
nothing of it is kept in this repository. Its extension files give every
instruction's fixed bits and operand fields; arg_lut.csv gives where
each field sits. This script writes, for every instruction tas supports
(and the table's pseudo-instructions tas has), statements with boundary
operands in tas's syntax (f registers by number and ABI name, every
rounding mode and none), assembles them with `tas --target=riscv64`,
reads the words back from the TOB8 object and compares each with the
word computed from the table. A mismatch names the statement and the
fields that differ.

What the table does not say and is therefore ours: how the bits of a
B-type and J-type immediate (bimm12hi/lo, jimm20) are ordered inside
those fields (the ISA manual's figures), the operand order of the
assembly syntax, LI's expansion (checked here by evaluating it) and
branch relaxation (checked at the boundary). Out-of-range operands must
make tas fail.
"""
import os
import subprocess
import sys

EXTS = ["rv_i", "rv64_i", "rv_m", "rv64_m", "rv_a", "rv64_a", "rv_zicsr",
        "rv_zifencei", "rv_system", "rv_s", "rv_f", "rv64_f", "rv_d", "rv64_d"]
# the table's pseudo-instructions that tas has (the others are not ours)
PSEUDO = {"mv", "neg", "nop", "ret", "bleu", "bgtu", "ble", "bgez", "blez",
          "bgt", "bgtz", "bltz", "bnez", "beqz", "seqz", "snez", "sltz",
          "sgtz", "jr", "j", "jal", "jalr", "sext.w", "csrr", "csrw", "csrs",
          "csrc", "csrwi", "fmv.s", "fabs.s", "fneg.s", "fmv.d", "fabs.d",
          "fneg.d", "fmv.x.s", "fmv.s.x", "frflags", "fsflags", "frrm", "fsrm",
          "fscsr", "frcsr"}
FABI = ["ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "fs0", "fs1",
        "fa0", "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7", "fs2", "fs3",
        "fs4", "fs5", "fs6", "fs7", "fs8", "fs9", "fs10", "fs11", "ft8", "ft9",
        "ft10", "ft11"]
ABI = ["zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2", "s0", "s1", "a0",
       "a1", "a2", "a3", "a4", "a5", "a6", "a7", "s2", "s3", "s4", "s5", "s6",
       "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"]


def load(opdir):
    lut = {}
    for line in open(os.path.join(opdir, "arg_lut.csv")):
        p = [x.strip().strip('"') for x in line.split(",")]
        if len(p) == 3:
            lut[p[0]] = (int(p[1]), int(p[2]))
    insns = []
    for ext in EXTS:
        for line in open(os.path.join(opdir, "extensions", ext)):
            line = line.split("#")[0].strip()
            if not line or line.startswith("$import"):
                continue
            pseudo = line.startswith("$pseudo_op")
            w = line.split()
            if pseudo:
                w = w[2:]
            name, args, match, mask = w[0], [], 0, 0
            if pseudo and name not in PSEUDO:
                continue
            for t in w[1:]:
                if t == "fs2=fs1":           # sign injection pseudos: both sources
                    args.append("fs2=fs1")
                elif "=" in t:
                    rng, val = t.split("=")
                    hi, lo = (rng.split("..") + [None])[:2]
                    hi = int(hi)
                    lo = hi if lo is None else int(lo)
                    v = int(val, 0)
                    match |= v << lo
                    mask |= ((1 << (hi - lo + 1)) - 1) << lo
                else:
                    args.append(t)
            insns.append((name, args, match, mask, pseudo))
    return lut, insns


def put(lut, word, field, v):
    hi, lo = lut[field]
    return word | ((v & ((1 << (hi - lo + 1)) - 1)) << lo)


def bimm(lut, word, off):
    u = off & 0x1FFF
    word = put(lut, word, "bimm12hi", ((u >> 12) << 6) | ((u >> 5) & 63))
    return put(lut, word, "bimm12lo", (((u >> 1) & 15) << 1) | ((u >> 11) & 1))


def jimm(lut, word, off):
    u = off & 0x1FFFFF
    v = ((u >> 20) << 19) | (((u >> 1) & 1023) << 9) | (((u >> 11) & 1) << 8) | ((u >> 12) & 255)
    return put(lut, word, "jimm20", v)


REGS = [(0, 1, 31), (31, 0, 1), (1, 31, 0), (10, 15, 27)]
FENCES = [("iorw", "iorw"), ("r", "w"), ("w", "r"), ("io", "rw"), ("i", "o")]


FREGS = [(0, 1, 31, 2), (31, 0, 1, 30), (1, 31, 0, 17), (10, 15, 27, 0)]
RMS = [(None, 7), ("rne", 0), ("rtz", 1), ("rdn", 2), ("rup", 3), ("rmm", 4), ("dyn", 7)]


def fcases(lut, name, args, match):
    """F and D: f fields by number or ABI name, an optional rounding mode"""
    up = name.upper()
    out = []
    for k, (d, s1, s2, s3) in enumerate(FREGS):
        vals = {"fd": d, "rd": d, "fs1": s1, "rs1": s1, "fs2": s2, "fs3": s3}
        if "fs2=fs1" in args:
            vals["fs2"] = s1
        w = match
        ops = []
        for f in args:
            if f == "fs2=fs1":
                w = put(lut, w, "fs2", s1)
                continue
            if f in ("rm", "imm12", "imm12hi", "imm12lo"):
                continue
            w = put(lut, w, f, vals[f])
        name_of = lambda f: ABI[vals[f]] if f[0] == "r" else (FABI[vals[f]] if k % 2 else "f%d" % vals[f])
        if "imm12" in args:                  # FLW fd, imm(rs1)
            for v in (-2048, 2047, 0, -1):
                out.append(("%s %s, %d(%s)" % (up, name_of("fd"), v, name_of("rs1")), put(lut, w, "imm12", v), None))
            continue
        if "imm12hi" in args:                # FSW fs2, imm(rs1)
            for v in (-2048, 2047, 0, 31, 32, -33):
                x = put(lut, put(lut, w, "imm12hi", (v & 0xFFF) >> 5), "imm12lo", v & 31)
                out.append(("%s %s, %d(%s)" % (up, name_of("fs2"), v, name_of("rs1")), x, None))
            continue
        ops = ", ".join(name_of(f) for f in args if f not in ("rm", "fs2=fs1"))
        if "rm" in args:
            for txt, v in RMS:
                st = "%s %s" % (up, ops) + (", " + txt if txt else "")
                out.append((st, put(lut, w, "rm", v), None))
        else:
            out.append(("%s %s" % (up, ops), w, None))
    return out


def cases(lut, name, args, match):
    """(statement, expected word or None for a label case, pc-relative offset)"""
    up = name.upper()
    if any(f in args for f in ("fd", "fs1", "fs2", "fs3", "rm", "fs2=fs1")):
        return fcases(lut, name, args, match)
    if args == ["rd"]:                       # frcsr, frflags, frrm
        return [("%s %s" % (up, ABI[r]), put(lut, match, "rd", r), None) for r in (0, 31, 10)]
    a = set(args)
    out = []
    for rd, r1, r2 in REGS:
        w = match
        if "rd" in a: w = put(lut, w, "rd", rd)
        if "rs1" in a: w = put(lut, w, "rs1", r1)
        if "rs2" in a: w = put(lut, w, "rs2", r2)
        R = lambda n: ABI[n]
        if args == ["rd", "rs1", "rs2"]:
            out.append(("%s %s, %s, %s" % (up, R(rd), R(r1), R(r2)), w, None))
        elif args == ["rd", "rs1"] or args == ["rd", "rs2"]:
            out.append(("%s %s, %s" % (up, R(rd), R(r1 if "rs1" in a else r2)), w, None))
        elif args == ["rs1"]:
            out.append(("%s %s" % (up, R(r1)), w, None))
        elif args == ["rs1", "rs2"]:
            out.append(("%s %s, %s" % (up, R(r1), R(r2)), w, None))
        elif args == ["rd", "rs1", "imm12"] and name not in ("fence.i",):
            for v in (-2048, 2047, 0, 1, -1):
                x = put(lut, w, "imm12", v)
                if match & 0x7F in (0x03, 0x67):        # loads, jalr: imm(rs1)
                    out.append(("%s %s, %d(%s)" % (up, R(rd), v, R(r1)), x, None))
                else:
                    out.append(("%s %s, %s, %d" % (up, R(rd), R(r1), v), x, None))
        elif args == ["imm12hi", "rs1", "rs2", "imm12lo"]:
            for v in (-2048, 2047, 0, 31, 32, -33):
                x = put(lut, put(lut, w, "imm12hi", (v & 0xFFF) >> 5), "imm12lo", v & 31)
                out.append(("%s %s, %d(%s)" % (up, R(r2), v, R(r1)), x, None))
        elif args and args[0] == "bimm12hi":
            regs = [f for f in args if f in ("rs1", "rs2")]
            vals = {"rs1": r1, "rs2": r2}
            ops = ", ".join(R(vals[f]) for f in regs)
            for v in (-4096, 4094, 0, 2, -2, 2048, -2050, 30):
                out.append(("%s %s, " % (up, ops), bimm(lut, w, v), v))
        elif args in (["rd", "jimm20"], ["jimm20"]):
            for v in (-1048576, 1048574, 0, 2, 2048, -4098):
                pre = "%s %s, " % (up, R(rd)) if "rd" in a else "%s " % up
                out.append((pre, jimm(lut, w, v), v))
        elif args == ["rd", "imm20"]:
            for v in (0, 1, 0xFFFFF, 0x80000, 0x7FFFF):
                out.append(("%s %s, %d" % (up, R(rd), v), put(lut, w, "imm20", v), None))
        elif args in (["rd", "rs1", "shamtd"], ["rd", "rs1", "shamtw"]):
            for v in ((0, 1, 31, 32, 63) if "shamtd" in a else (0, 1, 16, 31)):
                f = "shamtd" if "shamtd" in a else "shamtw"
                out.append(("%s %s, %s, %d" % (up, R(rd), R(r1), v), put(lut, w, f, v), None))
        elif args == ["rd", "rs1", "csr"]:
            for c in (0, 0x300, 0xFFF, 0xC00):
                out.append(("%s %s, %d, %s" % (up, R(rd), c, R(r1)), put(lut, w, "csr", c), None))
        elif args == ["rd", "csr", "zimm5"]:
            for c, z in ((0, 0), (0xFFF, 31), (0x341, 17)):
                x = put(lut, put(lut, w, "csr", c), "rs1", z)
                out.append(("%s %s, %d, %d" % (up, R(rd), c, z), x, None))
        elif args == ["rd", "csr"]:
            out.append(("%s %s, %d" % (up, R(rd), 0xF14), put(lut, w, "csr", 0xF14), None))
        elif args == ["rs1", "csr"]:
            out.append(("%s %d, %s" % (up, 0x305, R(r1)), put(lut, w, "csr", 0x305), None))
        elif args == ["csr", "zimm5"]:
            x = put(lut, put(lut, w, "csr", 0x7C0), "rs1", 31)
            out.append(("%s %d, 31" % (up, 0x7C0), x, None))
        elif args in (["rd", "rs1", "aq", "rl"], ["rd", "rs1", "rs2", "aq", "rl"]):
            for sfx, aq, rl in (("", 0, 0), (".AQ", 1, 0), (".RL", 0, 1), (".AQRL", 1, 1)):
                x = put(lut, put(lut, w, "aq", aq), "rl", rl)
                if "rs2" in a:
                    out.append(("%s%s %s, %s, (%s)" % (up, sfx, R(rd), R(r2), R(r1)), x, None))
                else:
                    out.append(("%s%s %s, (%s)" % (up, sfx, R(rd), R(r1)), x, None))
        elif args == ["fm", "pred", "succ", "rs1", "rd"]:
            bits = {"i": 8, "o": 4, "r": 2, "w": 1}
            for p, s in FENCES:
                x = put(lut, put(lut, match, "pred", sum(bits[c] for c in p)), "succ", sum(bits[c] for c in s))
                out.append(("%s %s, %s" % (up, p, s), x, None))
            break
        elif args == [] or name == "fence.i":
            out.append((up, match, None))
            break
        else:
            raise SystemExit("opcodes.py: no syntax for %s %s" % (name, args))
    return out


def tob8_text(path):
    b = open(path, "rb").read()
    pos = [4]

    def num():
        v = shift = 0
        while True:
            c = b[pos[0]]
            pos[0] += 1
            v |= (c & 127) << shift
            shift += 7
            if c < 128:
                if c & 64:
                    v -= 1 << shift
                return v

    def name():
        n = num()
        s = b[pos[0]:pos[0] + n]
        pos[0] += n
        return s

    assert b[:4] == b"TOB8" and num() == 1
    name()
    sizes = []
    for _ in range(3):
        sizes.append(num())
        num()
    for _ in range(num()):
        name(); num(); num(); num()
    for _ in range(num()):
        name()
    nrel = num()
    if nrel:
        raise SystemExit("opcodes.py: unexpected relocations in %s" % path)
    return b[pos[0]:pos[0] + sizes[0]]


def words(text):
    return [int.from_bytes(text[i:i + 4], "little") for i in range(0, len(text), 4)]


def assemble(tas, src, obj):
    r = subprocess.run([tas, "--target=riscv64", "-o", obj, src], capture_output=True, text=True)
    return r.returncode, r.stderr


def main():
    opdir, tas, work = sys.argv[1:4]
    os.makedirs(work, exist_ok=True)
    lut, insns = load(opdir)
    lines, want, names = [".text", "L0:"], [], []
    n = 0
    for name, args, match, mask, pseudo in insns:
        for stmt, w, off in cases(lut, name, args, match):
            if off is not None:          # a label at pc + off
                stmt = stmt + "L0%+d" % (4 * len(want) + off)
            lines.append("        " + stmt)
            want.append(w)
            names.append(("%s%s" % (name, " (pseudo)" if pseudo else ""), stmt))
        n += 1
    src, obj = os.path.join(work, "enc.tas"), os.path.join(work, "enc.o")
    open(src, "w").write("\n".join(lines) + "\n")
    rc, err = assemble(tas, src, obj)
    if rc:
        print("FAIL rv64enc: tas failed: " + err.strip())
        return 1
    got = words(tob8_text(obj))
    bad = 0
    if len(got) != len(want):
        print("FAIL rv64enc: %d words, expected %d" % (len(got), len(want)))
        return 1
    for (nm, st), g, w in zip(names, got, want):
        if g != w:
            bad += 1
            if bad <= 20:
                diff = [f for f, (hi, lo) in sorted(lut.items()) if not f.startswith("c_")
                        if ((g ^ w) >> lo) & ((1 << (hi - lo + 1)) - 1)]
                print("FAIL %s: %s: got %08x, want %08x (fields %s)" % (nm, st, g, w, " ".join(diff[:6])))
    print("rv64enc: %d instructions (%d real, %d pseudo), %d statements, %d wrong" %
          (n, sum(1 for i in insns if not i[4]), sum(1 for i in insns if i[4]), len(want), bad))
    bad += extra(tas, work)
    return 1 if bad else 0


# ---- what the table cannot check ----

def sx(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >> (bits - 1) else v


def run_li(ws):
    """evaluate an LI expansion (LUI ADDI ADDIW SLLI only) on one register"""
    r = None
    for w in ws:
        opc, f3 = w & 127, (w >> 12) & 7
        if opc == 0x37:
            r = sx(w & 0xFFFFF000, 32)
        elif opc == 0x13 and f3 == 0:
            r = sx((0 if (w >> 15) & 31 == 0 else r) + sx(w >> 20, 12), 64)
        elif opc == 0x1B and f3 == 0:
            r = sx(r + sx(w >> 20, 12), 32)
        elif opc == 0x13 and f3 == 1:
            r = sx(r << ((w >> 20) & 63), 64)
        else:
            raise ValueError("LI used %08x" % w)
    return r


def extra(tas, work):
    bad = 0
    # LI: values at the edges of each sequence, and some others
    vals = [0, 1, -1, 2047, -2048, 2048, -2049, 4095, 4096, 0x7FFFF7FF, 0x7FFFF800,
            0x7FFFFFFF, -0x80000000, 0x80000000, 0xFFFFFFFF, 0x100000000, -0x80000001,
            0x123456789ABCDEF0, 0x7FFFFFFFFFFFFFFF, -0x8000000000000000, -2, 0x8000000000000000 - 1,
            0x0000123400000000, 0xFFFFFFFF00000000 - (1 << 64), 0x1F00000FFF, 3812798742493,
            -3812798742494, 0x5555555555555555, 0xAAAAAAAAAAAAAAAA - (1 << 64)]
    src = os.path.join(work, "one.tas")
    obj = os.path.join(work, "one.o")
    for v in vals:                       # one LI per object: its words alone
        open(src, "w").write(".text\n        LI t3, %d\n" % v)
        rc, err = assemble(tas, src, obj)
        got = None if rc else run_li(words(tob8_text(obj)))
        if got != sx(v, 64):
            print("FAIL LI %d: the sequence gives %s %s" % (v, got, err.strip()))
            bad += 1
    # relaxation: a branch reaches -4096..4094; one step beyond becomes
    # the inverted branch over a JAL (8 bytes)
    for dist, long_ in ((4092, 0), (4096, 1), (-4096, 0), (-4100, 1)):
        if dist > 0:
            body = ["B:      BEQ a0, a1, T", "        .zero %d" % (dist - 4), "T:      NOP"]
        else:
            body = ["T:      NOP", "        .zero %d" % (-dist - 4), "B:      BEQ a0, a1, T", "        NOP"]
        open(src, "w").write(".text\n" + "\n".join(body) + "\n")
        rc, err = assemble(tas, src, obj)
        text = tob8_text(obj)
        size = len(text)
        expect = abs(dist) + (4 if dist > 0 else 8) + 4 * long_
        if rc or size != expect:
            print("FAIL relax %d: size %d, want %d %s" % (dist, size, expect, err.strip()))
            bad += 1
            continue
        boff = 0 if dist > 0 else -dist
        w = words(text[boff:boff + 8])
        if long_:
            ok = w[0] & 0x707F == 0x1063 and sx(((w[0] >> 7) & 0x1E) | ((w[0] >> 20) & 0x7E0), 13) == 8
            j = w[1]
            joff = sx(((j >> 31) << 20) | (((j >> 12) & 255) << 12) | (((j >> 20) & 1) << 11) | (((j >> 21) & 1023) << 1), 21)
            ok = ok and j & 0xFFF == 0x6F and joff == (dist if dist > 0 else dist - 4)
        else:
            ok = w[0] & 0x707F == 0x0063
        if not ok:
            print("FAIL relax %d: %s" % (dist, " ".join("%08x" % x for x in w)))
            bad += 1
    # out-of-range operands: tas must refuse, never truncate
    for st in ("ADDI a0, a0, 2048", "ADDI a0, a0, -2049", "SLLI a0, a0, 64", "SLLIW a0, a0, 32",
               "LD a0, 2048(a1)", "SD a0, -2049(a1)", "LUI a0, 1048576", "CSRRW a0, 4096, a1",
               "CSRRWI a0, 1, 32", "ADD a0, a0, x32", "ADD a0, a0, q1", ".byte 256", ".half 65536",
               ".word 4294967296", ".byte -129", "FADD.D f0, f1, f32", "FADD.D a0, f1, f2",
               "FCVT.W.D a0, ft0, rxx", "FLD ft0, 2048(a0)", "FSD ft0, -2049(a0)",
               "FMV.X.D ft0, ft1", "FEQ.D a0, ft0", "J far"):
        if st == "J far":               # beyond JAL's +-1 MiB
            open(src, "w").write(".text\n        J far\n        .zero 1048576\nfar:    NOP\n")
        else:
            open(src, "w").write(".text\n        %s\n" % st)
        rc, err = assemble(tas, src, obj)
        if rc == 0:
            print("FAIL tas accepted: %s" % st)
            bad += 1
    print("rv64enc: LI %d values, relaxation 4 cases, refusals checked" % len(vals))
    return bad


if __name__ == "__main__":
    sys.exit(main())
