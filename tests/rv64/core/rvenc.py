"""rvenc.py - RV64IMA, Zicsr and Zifencei encodings and the pseudo
instructions of the GNU assembler that riscv-tests use, for rvasm.py
(F and D are in rvfp.py).
Each mnemonic becomes a list of 32-bit words."""
import re

from rvexpr import AsmError, wrap64, hi20, lo12
REGS = {f"x{i}": i for i in range(32)}
REGS.update({n: i for i, n in enumerate(
    "zero ra sp gp tp t0 t1 t2 s0 s1 a0 a1 a2 a3 a4 a5 a6 a7 "
    "s2 s3 s4 s5 s6 s7 s8 s9 s10 s11 t3 t4 t5 t6".split())})
REGS["fp"] = 8
CSRS = {
    "cycle": 0xC00, "time": 0xC01, "instret": 0xC02,
    "sstatus": 0x100, "sie": 0x104, "stvec": 0x105, "scounteren": 0x106,
    "senvcfg": 0x10A, "sscratch": 0x140, "sepc": 0x141, "scause": 0x142,
    "stval": 0x143, "sip": 0x144, "stimecmp": 0x14D, "satp": 0x180,
    "mvendorid": 0xF11, "marchid": 0xF12, "mimpid": 0xF13, "mhartid": 0xF14,
    "mstatus": 0x300, "misa": 0x301, "medeleg": 0x302, "mideleg": 0x303,
    "mie": 0x304, "mtvec": 0x305, "mcounteren": 0x306, "menvcfg": 0x30A,
    "mcountinhibit": 0x320, "mscratch": 0x340, "mepc": 0x341, "mcause": 0x342,
    "mtval": 0x343, "mip": 0x344, "mcycle": 0xB00, "minstret": 0xB02,
    "tselect": 0x7A0, "tdata1": 0x7A1, "tdata2": 0x7A2, "tdata3": 0x7A3, "tcontrol": 0x7A5,
    "fflags": 0x001, "frm": 0x002, "fcsr": 0x003,
}
CSRS.update({f"pmpcfg{i}": 0x3A0 + i for i in range(16)})
CSRS.update({f"pmpaddr{i}": 0x3B0 + i for i in range(64)})

# name: (opcode, funct3, funct7) for R; (opcode, funct3) for I/S/B
R_OPS = {
    "add": (0x33, 0, 0), "sub": (0x33, 0, 0x20), "sll": (0x33, 1, 0), "slt": (0x33, 2, 0),
    "sltu": (0x33, 3, 0), "xor": (0x33, 4, 0), "srl": (0x33, 5, 0), "sra": (0x33, 5, 0x20),
    "or": (0x33, 6, 0), "and": (0x33, 7, 0),
    "addw": (0x3B, 0, 0), "subw": (0x3B, 0, 0x20), "sllw": (0x3B, 1, 0),
    "srlw": (0x3B, 5, 0), "sraw": (0x3B, 5, 0x20),
    "mul": (0x33, 0, 1), "mulh": (0x33, 1, 1), "mulhsu": (0x33, 2, 1), "mulhu": (0x33, 3, 1),
    "div": (0x33, 4, 1), "divu": (0x33, 5, 1), "rem": (0x33, 6, 1), "remu": (0x33, 7, 1),
    "mulw": (0x3B, 0, 1), "divw": (0x3B, 4, 1), "divuw": (0x3B, 5, 1),
    "remw": (0x3B, 6, 1), "remuw": (0x3B, 7, 1),
}
I_OPS = {"addi": (0x13, 0), "slti": (0x13, 2), "sltiu": (0x13, 3), "xori": (0x13, 4),
         "ori": (0x13, 6), "andi": (0x13, 7), "addiw": (0x1B, 0)}
SHIFTS = {"slli": (0x13, 1, 0, 63), "srli": (0x13, 5, 0, 63), "srai": (0x13, 5, 0x400, 63),
          "slliw": (0x1B, 1, 0, 31), "srliw": (0x1B, 5, 0, 31), "sraiw": (0x1B, 5, 0x400, 31)}
# a register-register name used with an immediate means the I form
R_TO_I = {"add": "addi", "slt": "slti", "sltu": "sltiu", "xor": "xori", "or": "ori",
          "and": "andi", "addw": "addiw", "sll": "slli", "srl": "srli", "sra": "srai",
          "sllw": "slliw", "srlw": "srliw", "sraw": "sraiw"}
LOADS = {"lb": 0, "lh": 1, "lw": 2, "ld": 3, "lbu": 4, "lhu": 5, "lwu": 6}
STORES = {"sb": 0, "sh": 1, "sw": 2, "sd": 3}
BRANCHES = {"beq": 0, "bne": 1, "blt": 4, "bge": 5, "bltu": 6, "bgeu": 7}
SWAPPED = {"bgt": "blt", "ble": "bge", "bgtu": "bltu", "bleu": "bgeu"}
ZBRANCH = {"beqz": ("beq", 0), "bnez": ("bne", 0), "bltz": ("blt", 0), "bgez": ("bge", 0),
           "blez": ("bge", 1), "bgtz": ("blt", 1)}
AMOS = {"lr": 2, "sc": 3, "amoswap": 1, "amoadd": 0, "amoxor": 4, "amoand": 0xC,
        "amoor": 8, "amomin": 0x10, "amomax": 0x14, "amominu": 0x18, "amomaxu": 0x1C}
SYSTEM = {"ecall": 0x73, "ebreak": 0x100073, "scall": 0x73, "sbreak": 0x100073, "mret": 0x30200073, "sret": 0x10200073,
          "wfi": 0x10500073, "fence.i": 0x100F, "unimp": 0xC0001073}
CSR_OPS = {"csrrw": 1, "csrrs": 2, "csrrc": 3, "csrrwi": 5, "csrrsi": 6, "csrrci": 7}


def li_seq(v):
    """The instructions that load the 64-bit constant v: [(op, imm)],
    op in lui, addiw, addi (from zero or rd), slli."""
    v = wrap64(v)
    if -2048 <= v < 2048:
        return [("addi0", v)]
    if -(1 << 31) <= v < (1 << 31):
        lo = ((v & 0xFFF) ^ 0x800) - 0x800
        hi = (v - lo) >> 12
        seq = [("lui", hi & 0xFFFFF)]
        if lo:
            seq.append(("addiw", lo))
        return seq
    lo = ((v & 0xFFF) ^ 0x800) - 0x800
    rest = (v - lo) >> 12
    shift = 12
    while rest and rest & 1 == 0:
        rest >>= 1
        shift += 1
    seq = li_seq(rest) + [("slli", shift)]
    if lo:
        seq.append(("addi", lo))
    return seq


def r_type(op, f3, f7, rd, rs1, rs2):
    return f7 << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op


def i_type(op, f3, rd, rs1, imm):
    if not -2048 <= imm <= 2047:
        raise AsmError(f"immediate {imm} out of range")
    return (imm & 0xFFF) << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op


def s_type(f3, rs1, rs2, imm):
    if not -2048 <= imm <= 2047:
        raise AsmError(f"offset {imm} out of range")
    imm &= 0xFFF
    return (imm >> 5) << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | (imm & 31) << 7 | 0x23


def b_type(f3, rs1, rs2, off):
    if off & 1 or not -4096 <= off <= 4094:
        raise AsmError(f"branch offset {off} out of range")
    off &= 0x1FFF
    return ((off >> 12) << 31 | ((off >> 5) & 63) << 25 | rs2 << 20 | rs1 << 15 |
            f3 << 12 | ((off >> 1) & 15) << 8 | ((off >> 11) & 1) << 7 | 0x63)


def u_type(op, rd, imm20):
    return (imm20 & 0xFFFFF) << 12 | rd << 7 | op


def j_type(rd, off):
    if off & 1 or not -(1 << 20) <= off < (1 << 20):
        raise AsmError(f"jump offset {off} out of range")
    off &= 0x1FFFFF
    return ((off >> 20) << 31 | ((off >> 1) & 0x3FF) << 21 | ((off >> 11) & 1) << 20 |
            ((off >> 12) & 0xFF) << 12 | rd << 7 | 0x6F)


def pcrel(a, target, pc):
    """auipc's 20 bits and the 12 bits that follow, reaching target"""
    off = wrap64(target - pc)
    if not -(1 << 31) - 0x800 <= off < (1 << 31) - 0x800:
        raise AsmError(f"address 0x{target & (2**64 - 1):x} out of reach of auipc")
    return hi20(off), lo12(off)


def fence_bits(s):
    v = 0
    for c in s.strip():
        if c not in "iorw":
            raise AsmError(f"bad fence set {s!r}")
        v |= {"i": 8, "o": 4, "r": 2, "w": 1}[c]
    return v


def li_words(rd, v):
    out = []
    for op, imm in li_seq(v):
        if op == "addi0":
            out.append(i_type(0x13, 0, rd, 0, imm))
        elif op == "lui":
            out.append(u_type(0x37, rd, imm))
        elif op == "addiw":
            out.append(i_type(0x1B, 0, rd, rd, imm))
        elif op == "slli":
            out.append(i_type(0x13, 1, rd, rd, imm))
        else:
            out.append(i_type(0x13, 0, rd, rd, imm))
    return out


def is_reg(s):
    return s.strip() in REGS


def wrap12(v):
    """a 12-bit field written as a signed immediate"""
    return v - 4096 if v >= 2048 else v


def encode(a, mn, ops, pc):
    """the words of one instruction at pc; a is the Assembler (operand
    parsing and symbol values)"""
    n = len(ops)

    def need(k):
        if n != k:
            raise AsmError(f"{mn} takes {k} operands")

    if mn in R_TO_I and n == 3 and not is_reg(ops[2]):
        mn = R_TO_I[mn]
    if mn in R_OPS:
        need(3)
        op, f3, f7 = R_OPS[mn]
        return [r_type(op, f3, f7, a.reg(ops[0]), a.reg(ops[1]), a.reg(ops[2]))]
    if mn in I_OPS:
        need(3)
        op, f3 = I_OPS[mn]
        return [i_type(op, f3, a.reg(ops[0]), a.reg(ops[1]), a.value(ops[2]))]
    if mn in SHIFTS:
        need(3)
        op, f3, hi, mx = SHIFTS[mn]
        sh = a.value(ops[2])
        if not 0 <= sh <= mx:
            raise AsmError(f"shift {sh} out of range")
        return [i_type(op, f3, a.reg(ops[0]), a.reg(ops[1]), wrap12(hi | sh))]
    if mn in LOADS:
        f3 = LOADS[mn]
        need(2)
        rd = a.reg(ops[0])
        if "(" in ops[1]:
            off, rs1 = a.mem(ops[1])
            return [i_type(0x03, f3, rd, rs1, off)]
        hi, lo = pcrel(a, a.value(ops[1]), pc)
        return [u_type(0x17, rd, hi), i_type(0x03, f3, rd, rd, lo)]
    if mn in STORES:
        f3 = STORES[mn]
        rs2 = a.reg(ops[0])
        if n == 2:
            off, rs1 = a.mem(ops[1])
            return [s_type(f3, rs1, rs2, off)]
        need(3)
        rt = a.reg(ops[2])
        hi, lo = pcrel(a, a.value(ops[1]), pc)
        return [u_type(0x17, rt, hi), s_type(f3, rt, rs2, lo)]
    if mn in SWAPPED:
        need(3)
        mn, ops = SWAPPED[mn], [ops[1], ops[0], ops[2]]
    if mn in ZBRANCH:
        need(2)
        mn, swap = ZBRANCH[mn]
        ops = ["x0", ops[0], ops[1]] if swap else [ops[0], "x0", ops[1]]
        n = 3
    if mn in BRANCHES:
        need(3)
        f3, rs1, rs2, off = BRANCHES[mn], a.reg(ops[0]), a.reg(ops[1]), a.value(ops[2]) - pc
        if a.idx in a.long or (a.final and not -4096 <= off <= 4094):
            a.long.add(a.idx)                      # out of reach: skip over a jump
            return [b_type(f3 ^ 1, rs1, rs2, 8), j_type(0, off - 4)]
        return [b_type(f3, rs1, rs2, off)]
    if mn == "lui" or mn == "auipc":
        need(2)
        v = a.value(ops[1])
        if not -(1 << 19) <= v < (1 << 20):
            raise AsmError(f"{mn} immediate {v} out of range")
        return [u_type(0x37 if mn == "lui" else 0x17, a.reg(ops[0]), v)]
    if mn == "jal":
        rd, t = (1, ops[0]) if n == 1 else (a.reg(ops[0]), ops[1])
        return [j_type(rd, a.value(t) - pc)]
    if mn == "j":
        need(1)
        return [j_type(0, a.value(ops[0]) - pc)]
    if mn in ("jalr", "jr"):
        rd = 1 if mn == "jalr" else 0
        if n == 1:
            if "(" in ops[0]:
                off, rs1 = a.mem(ops[0])
            else:
                off, rs1 = 0, a.reg(ops[0])
        elif mn == "jr":
            off, rs1 = a.value(ops[1]), a.reg(ops[0])
        else:
            rd = a.reg(ops[0])
            if n == 2 and "(" in ops[1]:
                off, rs1 = a.mem(ops[1])
            else:
                off, rs1 = (a.value(ops[2]) if n == 3 else 0), a.reg(ops[1])
        return [i_type(0x67, 0, rd, rs1, off)]
    if mn == "ret":
        return [i_type(0x67, 0, 0, 1, 0)]
    if mn in ("call", "tail"):
        need(1)
        rt, rd = (1, 1) if mn == "call" else (6, 0)
        hi, lo = pcrel(a, a.value(ops[0]), pc)
        return [u_type(0x17, rt, hi), i_type(0x67, 0, rd, rt, lo)]
    if mn in ("la", "lla"):
        need(2)
        rd = a.reg(ops[0])
        if a.is_weak_undef(ops[1]):                # an absent weak symbol is 0
            return [i_type(0x13, 0, rd, 0, 0), 0x13]
        hi, lo = pcrel(a, a.value(ops[1]), pc)
        return [u_type(0x17, rd, hi), i_type(0x13, 0, rd, rd, lo)]
    if mn == "li":
        need(2)
        return li_words(a.reg(ops[0]), a.value(ops[1]))
    simple = {"mv": (0x13, 0, 0), "not": (0x13, 4, -1), "sext.w": (0x1B, 0, 0),
              "seqz": (0x13, 3, 1)}
    if mn in simple:
        need(2)
        op, f3, imm = simple[mn]
        return [i_type(op, f3, a.reg(ops[0]), a.reg(ops[1]), imm)]
    two = {"neg": ("sub", 1), "negw": ("subw", 1), "snez": ("sltu", 1),
           "sltz": ("slt", 0), "sgtz": ("slt", 1)}
    if mn in two:                                  # 1: rd = x0 op rs, 0: rd = rs op x0
        need(2)
        name, zero_first = two[mn]
        op, f3, f7 = R_OPS[name]
        rs = a.reg(ops[1])
        rs1, rs2 = (0, rs) if zero_first else (rs, 0)
        return [r_type(op, f3, f7, a.reg(ops[0]), rs1, rs2)]
    if mn == "nop":
        return [0x13]
    if mn in SYSTEM:
        need(0)
        return [SYSTEM[mn]]
    if mn == "fence":
        pred, succ = (15, 15) if n == 0 else (fence_bits(ops[0]), fence_bits(ops[1]))
        return [pred << 24 | succ << 20 | 0x0F]
    if mn == "sfence.vma":
        rs1 = a.reg(ops[0]) if n > 0 else 0
        rs2 = a.reg(ops[1]) if n > 1 else 0
        return [0x12000073 | rs2 << 20 | rs1 << 15]
    if mn in CSR_OPS:
        need(3)
        f3 = CSR_OPS[mn]
        src = a.value(ops[2]) if f3 & 4 else a.reg(ops[2])
        if f3 & 4 and not 0 <= src <= 31:
            raise AsmError("CSR immediate out of range")
        return [a.csr(ops[1]) << 20 | src << 15 | f3 << 12 | a.reg(ops[0]) << 7 | 0x73]
    if mn in ("csrr", "rdcycle", "rdtime", "rdinstret"):
        csr = ops[1] if mn == "csrr" else mn[2:]
        return [a.csr(csr) << 20 | 2 << 12 | a.reg(ops[0]) << 7 | 0x73]
    if mn in ("csrw", "csrs", "csrc", "csrwi", "csrsi", "csrci"):
        need(2)
        f3 = {"w": 1, "s": 2, "c": 3}[mn[3]]
        if mn.endswith("i") or not is_reg(ops[1]):
            f3 |= 4
            src = a.value(ops[1])
            if not 0 <= src <= 31:
                raise AsmError("CSR immediate out of range")
        else:
            src = a.reg(ops[1])
        return [a.csr(ops[0]) << 20 | src << 15 | f3 << 12 | 0x73]
    m = re.fullmatch(r"(\w+)\.([wd])(?:\.(aqrl|aq|rl))?", mn)
    if m and m.group(1) in AMOS:
        f5 = AMOS[m.group(1)]
        order = {None: 0, "aq": 2, "rl": 1, "aqrl": 3}[m.group(3)]
        f3 = 2 if m.group(2) == "w" else 3
        rd = a.reg(ops[0])
        if f5 == 2:
            need(2)
            rs2, addr = 0, ops[1]
        else:
            need(3)
            rs2, addr = a.reg(ops[1]), ops[2]
        off, rs1 = a.mem(addr)
        if off:
            raise AsmError("an atomic takes (reg) or 0(reg)")
        return [r_type(0x2F, f3, f5 << 2 | order, rd, rs1, rs2)]
    raise AsmError(f"unknown instruction {mn}")


