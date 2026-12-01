#!/usr/bin/env python3
"""
Standalone RISC-V (RV32IM + Zicsr) Two-Pass Assembler.
Supports sections (.text, .data, .rodata, .bss), directives (.word, .half,
.byte, .asciz, .string, .ascii, .space, .zero, .align, .p2align, .org, .equ),
RV32I + RV32M + Zicsr instructions, and standard pseudo-instructions.
Outputs raw little-endian .bin and 32-bit word .hex files.
"""

from __future__ import annotations

import os
import re
import sys

REGISTERS = {
    "zero": 0, "ra": 1, "sp": 2, "gp": 3, "tp": 4,
    "t0": 5, "t1": 6, "t2": 7, "s0": 8, "fp": 8, "s1": 9,
    "a0": 10, "a1": 11, "a2": 12, "a3": 13, "a4": 14, "a5": 15,
    "a6": 16, "a7": 17, "s2": 18, "s3": 19, "s4": 20, "s5": 21,
    "s6": 22, "s7": 23, "s8": 24, "s9": 25, "s10": 26, "s11": 27,
    "t3": 28, "t4": 29, "t5": 30, "t6": 31,
}
for i in range(32):
    REGISTERS[f"x{i}"] = i

CSRS = {
    "mstatus": 0x300,
    "misa": 0x301,
    "mtvec": 0x305,
    "mscratch": 0x340,
    "mepc": 0x341,
    "mcause": 0x342,
    "mtval": 0x343,
    "mcycle": 0xB00,
    "minstret": 0xB02,
    "mcycleh": 0xB80,
    "minstreth": 0xB82,
    "cycle": 0xC00,
    "time": 0xC01,
    "instret": 0xC02,
    "cycleh": 0xC80,
    "timeh": 0xC81,
    "instreth": 0xC82,
    "mhartid": 0xF14,
}


def strip_comment(line: str) -> str:
    in_quote = False
    quote_char = ""
    i = 0
    while i < len(line):
        ch = line[i]
        if in_quote:
            if ch == "\\" and i + 1 < len(line):
                i += 2
                continue
            if ch == quote_char:
                in_quote = False
        else:
            if ch in ("'", '"'):
                in_quote = True
                quote_char = ch
            elif ch == "#":
                return line[:i]
            elif ch == "/" and i + 1 < len(line) and line[i + 1] == "/":
                return line[:i]
        i += 1
    return line


def split_args(rest: str) -> list[str]:
    args: list[str] = []
    cur: list[str] = []
    in_quote = False
    quote_char = ""
    paren = 0
    i = 0
    while i < len(rest):
        ch = rest[i]
        if in_quote:
            cur.append(ch)
            if ch == "\\" and i + 1 < len(rest):
                cur.append(rest[i + 1])
                i += 2
                continue
            if ch == quote_char:
                in_quote = False
        else:
            if ch in ("'", '"'):
                in_quote = True
                quote_char = ch
                cur.append(ch)
            elif ch == "(":
                paren += 1
                cur.append(ch)
            elif ch == ")":
                paren = max(0, paren - 1)
                cur.append(ch)
            elif ch == "," and paren == 0:
                tok = "".join(cur).strip()
                if tok:
                    args.append(tok)
                cur = []
            else:
                cur.append(ch)
        i += 1
    tok = "".join(cur).strip()
    if tok:
        args.append(tok)
    return args


def parse_reg(s: str) -> int:
    key = s.strip().lower()
    if key in REGISTERS:
        return REGISTERS[key]
    raise ValueError(f"Unknown register '{s}'")


def parse_csr(s: str, symbols: dict[str, int]) -> int:
    key = s.strip().lower()
    if key in CSRS:
        return CSRS[key]
    return parse_abs_int(s, symbols) & 0xFFF


def parse_abs_int(s: str, symbols: dict[str, int]) -> int:
    s = s.strip()
    if s in symbols:
        return symbols[s]
    if len(s) == 3 and s.startswith("'") and s.endswith("'"):
        return ord(s[1])
    if s.startswith("'") and s.endswith("'") and len(s) == 4 and s[1] == "\\":
        escapes = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", "\\": "\\", "'": "'"}
        return ord(escapes.get(s[2], s[2]))
    return int(s, 0)


def parse_imm_pc_rel(s: str, labels: dict[str, int], symbols: dict[str, int], pc: int) -> int:
    s = s.strip()
    if s in labels:
        return labels[s] - pc
    return parse_abs_int(s, symbols)


def parse_mem_operand(s: str, symbols: dict[str, int]) -> tuple[int, int]:
    m = re.match(r"^(.*?)\(([^()]+)\)$", s.strip())
    if not m:
        raise ValueError(f"Invalid memory operand '{s}'")
    imm_str = m.group(1).strip()
    imm = parse_abs_int(imm_str, symbols) if imm_str else 0
    return imm, parse_reg(m.group(2))


def parse_string_literal(s: str) -> bytes:
    s = s.strip()
    if not (len(s) >= 2 and s[0] == '"' and s[-1] == '"'):
        raise ValueError(f"Expected quoted string, got '{s}'")
    out = bytearray()
    escapes = {
        "n": 0x0A, "t": 0x09, "r": 0x0D, "0": 0x00,
        "\\": ord("\\"), '"': ord('"'), "'": ord("'"),
    }
    i = 1
    end = len(s) - 1
    while i < end:
        ch = s[i]
        if ch == "\\" and i + 1 < end:
            nxt = s[i + 1]
            if nxt in escapes:
                out.append(escapes[nxt])
                i += 2
                continue
            if nxt == "x" and i + 3 < end:
                out.append(int(s[i + 2:i + 4], 16))
                i += 4
                continue
        out.extend(ch.encode("utf-8"))
        i += 1
    return bytes(out)


def split_hi_lo(val: int) -> tuple[int, int]:
    val32 = val & 0xFFFFFFFF
    lo = val32 & 0xFFF
    if lo >= 0x800:
        lo -= 0x1000
    hi = ((val32 - lo) >> 12) & 0xFFFFF
    return hi, lo & 0xFFF


def enc_r(f7: int, rs2: int, rs1: int, f3: int, rd: int, op: int = 0x33) -> int:
    return ((f7 & 0x7F) << 25) | ((rs2 & 0x1F) << 20) | ((rs1 & 0x1F) << 15) | ((f3 & 0x7) << 12) | ((rd & 0x1F) << 7) | op


def enc_i(imm: int, rs1: int, f3: int, rd: int, op: int) -> int:
    return ((imm & 0xFFF) << 20) | ((rs1 & 0x1F) << 15) | ((f3 & 0x7) << 12) | ((rd & 0x1F) << 7) | op


def enc_s(imm: int, rs2: int, rs1: int, f3: int) -> int:
    u = imm & 0xFFF
    return (((u >> 5) & 0x7F) << 25) | ((rs2 & 0x1F) << 20) | ((rs1 & 0x1F) << 15) | ((f3 & 0x7) << 12) | ((u & 0x1F) << 7) | 0x23


def enc_b(imm: int, rs2: int, rs1: int, f3: int) -> int:
    return (
        (((imm >> 12) & 0x1) << 31)
        | (((imm >> 5) & 0x3F) << 25)
        | ((rs2 & 0x1F) << 20)
        | ((rs1 & 0x1F) << 15)
        | ((f3 & 0x7) << 12)
        | (((imm >> 1) & 0xF) << 8)
        | (((imm >> 11) & 0x1) << 7)
        | 0x63
    )


def enc_u(imm20: int, rd: int, op: int) -> int:
    return ((imm20 & 0xFFFFF) << 12) | ((rd & 0x1F) << 7) | op


def enc_j(imm: int, rd: int) -> int:
    return (
        (((imm >> 20) & 0x1) << 31)
        | (((imm >> 1) & 0x3FF) << 21)
        | (((imm >> 11) & 0x1) << 20)
        | (((imm >> 12) & 0xFF) << 12)
        | ((rd & 0x1F) << 7)
        | 0x6F
    )


def instruction_size_bytes(line: str, symbols: dict[str, int]) -> int:
    parts = line.strip().split(None, 1)
    if not parts:
        return 0
    m = parts[0].lower()
    rest = parts[1] if len(parts) > 1 else ""
    args = split_args(rest)
    if m in ("la", "call"):
        return 8
    if m == "li":
        try:
            imm = parse_abs_int(args[1], symbols)
            if -2048 <= imm <= 2047:
                return 4
        except Exception:
            pass
        return 8
    return 4


def assemble_instruction(pc: int, line: str, labels: dict[str, int], symbols: dict[str, int], expected_bytes: int) -> list[int]:
    parts = line.strip().split(None, 1)
    mnemonic = parts[0].lower()
    rest = parts[1] if len(parts) > 1 else ""
    args = split_args(rest)

    # Pseudo-instructions
    if mnemonic == "nop":
        return [enc_i(0, 0, 0x0, 0, 0x13)]
    if mnemonic == "mv":
        return [enc_i(0, parse_reg(args[1]), 0x0, parse_reg(args[0]), 0x13)]
    if mnemonic == "not":
        return [enc_i(-1, parse_reg(args[1]), 0x4, parse_reg(args[0]), 0x13)]
    if mnemonic == "neg":
        return [enc_r(0x20, parse_reg(args[1]), 0, 0x0, parse_reg(args[0]))]
    if mnemonic == "seqz":
        return [enc_i(1, parse_reg(args[1]), 0x3, parse_reg(args[0]), 0x13)]
    if mnemonic == "snez":
        return [enc_r(0x00, parse_reg(args[1]), 0, 0x3, parse_reg(args[0]))]
    if mnemonic == "sltz":
        return [enc_r(0x00, 0, parse_reg(args[1]), 0x2, parse_reg(args[0]))]
    if mnemonic == "sgtz":
        return [enc_r(0x00, parse_reg(args[1]), 0, 0x2, parse_reg(args[0]))]

    if mnemonic == "j":
        return [enc_j(parse_imm_pc_rel(args[0], labels, symbols, pc), 0)]
    if mnemonic == "jr":
        return [enc_i(0, parse_reg(args[0]), 0x0, 0, 0x67)]
    if mnemonic == "ret":
        return [enc_i(0, 1, 0x0, 0, 0x67)]

    if mnemonic == "beqz":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), 0, parse_reg(args[0]), 0x0)]
    if mnemonic == "bnez":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), 0, parse_reg(args[0]), 0x1)]
    if mnemonic == "blez":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), parse_reg(args[0]), 0, 0x5)]
    if mnemonic == "bgez":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), 0, parse_reg(args[0]), 0x5)]
    if mnemonic == "bltz":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), 0, parse_reg(args[0]), 0x4)]
    if mnemonic == "bgtz":
        return [enc_b(parse_imm_pc_rel(args[1], labels, symbols, pc), parse_reg(args[0]), 0, 0x4)]
    if mnemonic == "bgt":
        return [enc_b(parse_imm_pc_rel(args[2], labels, symbols, pc), parse_reg(args[0]), parse_reg(args[1]), 0x4)]
    if mnemonic == "ble":
        return [enc_b(parse_imm_pc_rel(args[2], labels, symbols, pc), parse_reg(args[0]), parse_reg(args[1]), 0x5)]
    if mnemonic == "bgtu":
        return [enc_b(parse_imm_pc_rel(args[2], labels, symbols, pc), parse_reg(args[0]), parse_reg(args[1]), 0x6)]
    if mnemonic == "bleu":
        return [enc_b(parse_imm_pc_rel(args[2], labels, symbols, pc), parse_reg(args[0]), parse_reg(args[1]), 0x7)]

    if mnemonic == "li":
        rd = parse_reg(args[0])
        imm = parse_abs_int(args[1], {**symbols, **labels})
        if expected_bytes == 4:
            return [enc_i(imm, 0, 0x0, rd, 0x13)]
        hi, lo = split_hi_lo(imm)
        return [enc_u(hi, rd, 0x37), enc_i(lo, rd, 0x0, rd, 0x13)]

    if mnemonic == "la":
        rd = parse_reg(args[0])
        target = parse_abs_int(args[1], {**symbols, **labels})
        hi, lo = split_hi_lo(target - pc)
        return [enc_u(hi, rd, 0x17), enc_i(lo, rd, 0x0, rd, 0x13)]

    if mnemonic == "call":
        target = parse_abs_int(args[0], {**symbols, **labels})
        hi, lo = split_hi_lo(target - pc)
        return [enc_u(hi, 1, 0x17), enc_i(lo, 1, 0x0, 1, 0x67)]

    # CSR pseudo-instructions
    if mnemonic == "csrr":
        return [enc_i(parse_csr(args[1], symbols), 0, 0x2, parse_reg(args[0]), 0x73)]
    if mnemonic == "csrw":
        return [enc_i(parse_csr(args[0], symbols), parse_reg(args[1]), 0x1, 0, 0x73)]
    if mnemonic == "csrs":
        return [enc_i(parse_csr(args[0], symbols), parse_reg(args[1]), 0x2, 0, 0x73)]
    if mnemonic == "csrc":
        return [enc_i(parse_csr(args[0], symbols), parse_reg(args[1]), 0x3, 0, 0x73)]

    # R-Type (RV32I + RV32M)
    r_ops = {
        "add":    (0x00, 0x0), "sub":    (0x20, 0x0),
        "sll":    (0x00, 0x1), "slt":    (0x00, 0x2),
        "sltu":   (0x00, 0x3), "xor":    (0x00, 0x4),
        "srl":    (0x00, 0x5), "sra":    (0x20, 0x5),
        "or":     (0x00, 0x6), "and":    (0x00, 0x7),
        "mul":    (0x01, 0x0), "mulh":   (0x01, 0x1),
        "mulhsu": (0x01, 0x2), "mulhu":  (0x01, 0x3),
        "div":    (0x01, 0x4), "divu":   (0x01, 0x5),
        "rem":    (0x01, 0x6), "remu":   (0x01, 0x7),
    }
    if mnemonic in r_ops:
        f7, f3 = r_ops[mnemonic]
        return [enc_r(f7, parse_reg(args[2]), parse_reg(args[1]), f3, parse_reg(args[0]))]

    # I-Type ALU
    i_ops = {
        "addi": 0x0, "slti": 0x2, "sltiu": 0x3,
        "xori": 0x4, "ori": 0x6, "andi": 0x7,
        "slli": 0x1, "srli": 0x5, "srai": 0x5,
    }
    if mnemonic in i_ops:
        rd = parse_reg(args[0])
        rs1 = parse_reg(args[1])
        imm = parse_imm_pc_rel(args[2], labels, symbols, pc)
        f3 = i_ops[mnemonic]
        if mnemonic == "srai":
            imm = (imm & 0x1F) | (0x20 << 5)
        elif mnemonic in ("slli", "srli"):
            imm = imm & 0x1F
        return [enc_i(imm, rs1, f3, rd, 0x13)]

    # Loads
    load_ops = {"lb": 0x0, "lh": 0x1, "lw": 0x2, "lbu": 0x4, "lhu": 0x5}
    if mnemonic in load_ops:
        imm, rs1 = parse_mem_operand(args[1], symbols)
        return [enc_i(imm, rs1, load_ops[mnemonic], parse_reg(args[0]), 0x03)]

    # Stores
    store_ops = {"sb": 0x0, "sh": 0x1, "sw": 0x2}
    if mnemonic in store_ops:
        imm, rs1 = parse_mem_operand(args[1], symbols)
        return [enc_s(imm, parse_reg(args[0]), rs1, store_ops[mnemonic])]

    # Branches
    branch_ops = {"beq": 0x0, "bne": 0x1, "blt": 0x4, "bge": 0x5, "bltu": 0x6, "bgeu": 0x7}
    if mnemonic in branch_ops:
        imm = parse_imm_pc_rel(args[2], labels, symbols, pc)
        return [enc_b(imm, parse_reg(args[1]), parse_reg(args[0]), branch_ops[mnemonic])]

    # Jumps
    if mnemonic == "jal":
        if len(args) == 1:
            return [enc_j(parse_imm_pc_rel(args[0], labels, symbols, pc), 1)]
        return [enc_j(parse_imm_pc_rel(args[1], labels, symbols, pc), parse_reg(args[0]))]

    if mnemonic == "jalr":
        rd = parse_reg(args[0])
        if len(args) == 1:
            return [enc_i(0, parse_reg(args[0]), 0x0, 1, 0x67)]
        if len(args) == 2:
            if "(" in args[1]:
                imm, rs1 = parse_mem_operand(args[1], symbols)
            else:
                imm, rs1 = 0, parse_reg(args[1])
            return [enc_i(imm, rs1, 0x0, rd, 0x67)]
        return [enc_i(parse_abs_int(args[2], symbols), parse_reg(args[1]), 0x0, rd, 0x67)]

    # U-Type
    if mnemonic == "lui":
        imm = parse_abs_int(args[1], symbols)
        if imm > 0xFFFFF:
            imm >>= 12
        return [enc_u(imm, parse_reg(args[0]), 0x37)]

    if mnemonic == "auipc":
        imm = parse_abs_int(args[1], symbols)
        if imm > 0xFFFFF:
            imm >>= 12
        return [enc_u(imm, parse_reg(args[0]), 0x17)]

    # CSR instructions
    csr_ops = {"csrrw": 0x1, "csrrs": 0x2, "csrrc": 0x3, "csrrwi": 0x5, "csrrsi": 0x6, "csrrci": 0x7}
    if mnemonic in csr_ops:
        rd = parse_reg(args[0])
        csr = parse_csr(args[1], symbols)
        f3 = csr_ops[mnemonic]
        rs1_or_zimm = parse_abs_int(args[2], symbols) if (f3 & 0x4) else parse_reg(args[2])
        return [enc_i(csr, rs1_or_zimm, f3, rd, 0x73)]

    # System / Fence
    if mnemonic == "ecall":
        return [0x00000073]
    if mnemonic == "ebreak":
        return [0x00100073]
    if mnemonic == "mret":
        return [0x30200073]
    if mnemonic == "wfi":
        return [0x10500073]
    if mnemonic == "fence":
        return [0x0FF0000F]
    if mnemonic == "fence.i":
        return [0x0000100F]

    raise ValueError(f"Unsupported instruction: '{mnemonic}' in '{line}'")


def split_label(line: str) -> tuple[str | None, str]:
    in_quote = False
    quote_char = ""
    i = 0
    while i < len(line):
        ch = line[i]
        if in_quote:
            if ch == "\\" and i + 1 < len(line):
                i += 2
                continue
            if ch == quote_char:
                in_quote = False
        else:
            if ch in ("'", '"'):
                in_quote = True
                quote_char = ch
            elif ch == ":":
                lbl = line[:i].strip()
                if re.match(r"^[A-Za-z_.$][A-Za-z0-9_.$]*$", lbl):
                    return lbl, line[i + 1:].strip()
                return None, line
        i += 1
    return None, line


def align_up(val: int, alignment: int) -> int:
    if alignment <= 1:
        return val
    return (val + alignment - 1) & ~(alignment - 1)


def assemble_file(src_path: str, out_bin: str | None = None, out_hex: str | None = None) -> bytes:
    with open(src_path, "r", encoding="utf-8") as f:
        lines = f.readlines()

    symbols: dict[str, int] = {}
    raw_labels: dict[str, tuple[str, int]] = {}
    items: dict[str, list[tuple[int, str, object]]] = {"text": [], "data": []}
    sec_pc = {"text": 0, "data": 0}
    cur_sec = "text"

    # Pass 1: Directives, sections, labels, byte offsets
    for lineno, raw_line in enumerate(lines, start=1):
        line = strip_comment(raw_line).strip()
        if not line:
            continue

        while line:
            lbl, rem = split_label(line)
            if lbl is None:
                break
            raw_labels[lbl] = (cur_sec, sec_pc[cur_sec])
            line = rem

        if not line:
            continue

        if line.startswith("."):
            parts = line.split(None, 1)
            directive = parts[0].lower()
            rest = parts[1].strip() if len(parts) > 1 else ""

            if directive == ".text":
                cur_sec = "text"
            elif directive in (".data", ".rodata", ".bss"):
                cur_sec = "data"
            elif directive in (".globl", ".global", ".section"):
                if directive == ".section":
                    sec_name = rest.split(",")[0].strip().lower()
                    cur_sec = "data" if ("data" in sec_name or "bss" in sec_name) else "text"
            elif directive in (".equ", ".set"):
                args = split_args(rest)
                symbols[args[0].strip()] = parse_abs_int(args[1], symbols)
            elif directive == ".org":
                target = parse_abs_int(rest, symbols)
                if target < sec_pc[cur_sec]:
                    raise ValueError(f"Line {lineno}: .org 0x{target:X} moves backwards")
                pad = target - sec_pc[cur_sec]
                if pad > 0:
                    items[cur_sec].append((sec_pc[cur_sec], "space", pad))
                    sec_pc[cur_sec] = target
            elif directive in (".align", ".p2align"):
                n = parse_abs_int(split_args(rest)[0], symbols)
                align = 1 << n
                aligned = align_up(sec_pc[cur_sec], align)
                if aligned > sec_pc[cur_sec]:
                    items[cur_sec].append((sec_pc[cur_sec], "space", aligned - sec_pc[cur_sec]))
                    sec_pc[cur_sec] = aligned
            elif directive == ".balign":
                align = parse_abs_int(split_args(rest)[0], symbols)
                aligned = align_up(sec_pc[cur_sec], align)
                if aligned > sec_pc[cur_sec]:
                    items[cur_sec].append((sec_pc[cur_sec], "space", aligned - sec_pc[cur_sec]))
                    sec_pc[cur_sec] = aligned
            elif directive == ".word":
                args = split_args(rest)
                items[cur_sec].append((sec_pc[cur_sec], "word", args))
                sec_pc[cur_sec] += 4 * len(args)
            elif directive == ".half":
                args = split_args(rest)
                items[cur_sec].append((sec_pc[cur_sec], "half", args))
                sec_pc[cur_sec] += 2 * len(args)
            elif directive == ".byte":
                args = split_args(rest)
                items[cur_sec].append((sec_pc[cur_sec], "byte", args))
                sec_pc[cur_sec] += len(args)
            elif directive in (".asciz", ".string", ".ascii"):
                raw_bytes = parse_string_literal(rest)
                if directive != ".ascii":
                    raw_bytes += b"\x00"
                items[cur_sec].append((sec_pc[cur_sec], "bytes", raw_bytes))
                sec_pc[cur_sec] += len(raw_bytes)
            elif directive in (".space", ".zero"):
                n = parse_abs_int(split_args(rest)[0], symbols)
                items[cur_sec].append((sec_pc[cur_sec], "space", n))
                sec_pc[cur_sec] += n
            else:
                raise ValueError(f"Line {lineno}: Unsupported directive '{directive}'")
        else:
            sz = instruction_size_bytes(line, symbols)
            items[cur_sec].append((sec_pc[cur_sec], "inst", (line, sz)))
            sec_pc[cur_sec] += sz

    # Resolve final addresses (.text at 0, .data aligned to 4 after .text)
    text_padded = align_up(sec_pc["text"], 4) if items["data"] else sec_pc["text"]
    sec_base = {"text": 0, "data": text_padded}
    labels = {lbl: sec_base[sec] + off for lbl, (sec, off) in raw_labels.items()}

    # Pass 2: Emit bytes
    image = bytearray()
    for sec in ("text", "data"):
        if sec == "data" and items["data"] and len(image) < text_padded:
            image.extend(b"\x00" * (text_padded - len(image)))
        base = sec_base[sec]
        for off, kind, payload in items[sec]:
            addr = base + off
            if len(image) < addr:
                image.extend(b"\x00" * (addr - len(image)))
            if kind == "space":
                image.extend(b"\x00" * int(payload))  # type: ignore[arg-type]
            elif kind == "bytes":
                image.extend(payload)  # type: ignore[arg-type]
            elif kind == "byte":
                for expr in payload:  # type: ignore[attr-defined]
                    val = parse_abs_int(expr, {**symbols, **labels})
                    image.append(val & 0xFF)
            elif kind == "half":
                for expr in payload:  # type: ignore[attr-defined]
                    val = parse_abs_int(expr, {**symbols, **labels})
                    image.extend((val & 0xFFFF).to_bytes(2, "little"))
            elif kind == "word":
                for expr in payload:  # type: ignore[attr-defined]
                    val = parse_abs_int(expr, {**symbols, **labels})
                    image.extend((val & 0xFFFFFFFF).to_bytes(4, "little"))
            elif kind == "inst":
                inst_line, expected_bytes = payload  # type: ignore[misc]
                words = assemble_instruction(addr, inst_line, labels, symbols, expected_bytes)
                for w in words:
                    image.extend((w & 0xFFFFFFFF).to_bytes(4, "little"))

    out_bytes = bytes(image)
    if out_bin:
        with open(out_bin, "wb") as f:
            f.write(out_bytes)

    if out_hex:
        padded = bytearray(out_bytes)
        while len(padded) % 4 != 0:
            padded.append(0)
        with open(out_hex, "w", encoding="utf-8") as f:
            for idx in range(0, len(padded), 4):
                w = int.from_bytes(padded[idx:idx + 4], "little")
                f.write(f"{w:08X}\n")

    return out_bytes


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python3 assembler.py <input.s> [output.bin] [output.hex]")
        sys.exit(1)
    src = sys.argv[1]
    base = os.path.splitext(src)[0]
    out_b = sys.argv[2] if len(sys.argv) > 2 else base + ".bin"
    out_h = sys.argv[3] if len(sys.argv) > 3 else base + ".hex"
    raw = assemble_file(src, out_b, out_h)
    print(f"Assembled {len(raw)} bytes -> {out_b}, {out_h}")
