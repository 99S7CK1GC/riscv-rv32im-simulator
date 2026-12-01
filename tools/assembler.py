#!/usr/bin/env python3
"""
Simple, Standalone RISC-V (RV32I) Assembler
Converts .s assembly files into raw .bin machine code and .hex text format.
No external dependencies required.
"""

import sys
import re
import os

REGISTERS = {
    "zero": 0, "ra": 1, "sp": 2, "gp": 3, "tp": 4,
    "t0": 5, "t1": 6, "t2": 7, "s0": 8, "fp": 8, "s1": 9,
    "a0": 10, "a1": 11, "a2": 12, "a3": 13, "a4": 14, "a5": 15,
    "a6": 16, "a7": 17, "s2": 18, "s3": 19, "s4": 20, "s5": 21,
    "s6": 22, "s7": 23, "s8": 24, "s9": 25, "s10": 26, "s11": 27,
    "t3": 28, "t4": 29, "t5": 30, "t6": 31
}
for i in range(32):
    REGISTERS[f"x{i}"] = i

def parse_reg(s):
    s = s.strip().lower()
    if s in REGISTERS:
        return REGISTERS[s]
    raise ValueError(f"Unknown register '{s}'")

def parse_imm(s, labels, pc):
    s = s.strip()
    if s in labels:
        return labels[s] - pc
    if s.startswith("0x") or s.startswith("0X"):
        return int(s, 16)
    if s.startswith("-0x") or s.startswith("-0X"):
        return -int(s[3:], 16)
    if s.startswith("'") and s.endswith("'") and len(s) == 3:
        return ord(s[1])
    return int(s)

def parse_mem_operand(s):
    # Matches: offset(reg) e.g. 0(s2) or -4(sp)
    m = re.match(r"^(-?0x[0-9a-fA-F]+|-?\d+)?\(([a-zA-Z0-9]+)\)$", s.strip())
    if not m:
        raise ValueError(f"Invalid memory operand '{s}'")
    imm_str = m.group(1) or "0"
    reg_str = m.group(2)
    return int(imm_str, 0), parse_reg(reg_str)

def assemble_line(pc, line, labels):
    line = line.strip()
    # Split mnemonic from rest of line
    parts = line.split(None, 1)
    if not parts:
        return None
    mnemonic = parts[0].lower()
    rest = parts[1] if len(parts) > 1 else ""
    args = [p.strip() for p in rest.split(",") if p.strip()]

    # Pseudo-instructions
    if mnemonic == "nop":
        return assemble_line(pc, "addi zero, zero, 0", labels)
    elif mnemonic == "mv":
        return assemble_line(pc, f"addi {args[0]}, {args[1]}, 0", labels)
    elif mnemonic == "j":
        return assemble_line(pc, f"jal zero, {args[0]}", labels)

    # R-Type
    r_ops = {
        "add":  (0x33, 0x0, 0x00), "sub":  (0x33, 0x0, 0x20),
        "sll":  (0x33, 0x1, 0x00), "slt":  (0x33, 0x2, 0x00),
        "sltu": (0x33, 0x3, 0x00), "xor":  (0x33, 0x4, 0x00),
        "srl":  (0x33, 0x5, 0x00), "sra":  (0x33, 0x5, 0x20),
        "or":   (0x33, 0x6, 0x00), "and":  (0x33, 0x7, 0x00),
    }
    if mnemonic in r_ops:
        rd = parse_reg(args[0])
        rs1 = parse_reg(args[1])
        rs2 = parse_reg(args[2])
        op, f3, f7 = r_ops[mnemonic]
        return (f7 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op

    # I-Type ALU
    i_ops = {
        "addi":  (0x13, 0x0), "slti":  (0x13, 0x2),
        "sltiu": (0x13, 0x3), "xori":  (0x13, 0x4),
        "ori":   (0x13, 0x6), "andi":  (0x13, 0x7),
        "slli":  (0x13, 0x1), "srli":  (0x13, 0x5),
        "srai":  (0x13, 0x5),
    }
    if mnemonic in i_ops:
        rd = parse_reg(args[0])
        rs1 = parse_reg(args[1])
        imm = parse_imm(args[2], labels, pc)
        op, f3 = i_ops[mnemonic]
        if mnemonic == "srai":
            imm = (imm & 0x1F) | (0x20 << 5)
        elif mnemonic in ["slli", "srli"]:
            imm = imm & 0x1F
        else:
            imm = imm & 0xFFF
        return (imm << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op

    # Loads
    load_ops = {"lb": 0x0, "lh": 0x1, "lw": 0x2, "lbu": 0x4, "lhu": 0x5}
    if mnemonic in load_ops:
        rd = parse_reg(args[0])
        imm, rs1 = parse_mem_operand(args[1])
        f3 = load_ops[mnemonic]
        imm = imm & 0xFFF
        return (imm << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | 0x03

    # Stores
    store_ops = {"sb": 0x0, "sh": 0x1, "sw": 0x2}
    if mnemonic in store_ops:
        rs2 = parse_reg(args[0])
        imm, rs1 = parse_mem_operand(args[1])
        f3 = store_ops[mnemonic]
        imm_11_5 = (imm >> 5) & 0x7F
        imm_4_0  = imm & 0x1F
        return (imm_11_5 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (imm_4_0 << 7) | 0x23

    # Branches
    branch_ops = {
        "beq": 0x0, "bne": 0x1, "blt": 0x4,
        "bge": 0x5, "bltu": 0x6, "bgeu": 0x7
    }
    if mnemonic in branch_ops:
        rs1 = parse_reg(args[0])
        rs2 = parse_reg(args[1])
        imm = parse_imm(args[2], labels, pc)
        f3 = branch_ops[mnemonic]
        imm_12   = (imm >> 12) & 0x1
        imm_10_5 = (imm >> 5) & 0x3F
        imm_4_1  = (imm >> 1) & 0xF
        imm_11   = (imm >> 11) & 0x1
        return (imm_12 << 31) | (imm_10_5 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (imm_4_1 << 8) | (imm_11 << 7) | 0x63

    # JAL
    if mnemonic == "jal":
        if len(args) == 1:
            rd = 1 # ra
            imm = parse_imm(args[0], labels, pc)
        else:
            rd = parse_reg(args[0])
            imm = parse_imm(args[1], labels, pc)
        imm_20    = (imm >> 20) & 0x1
        imm_10_1  = (imm >> 1) & 0x3FF
        imm_11    = (imm >> 11) & 0x1
        imm_19_12 = (imm >> 12) & 0xFF
        return (imm_20 << 31) | (imm_10_1 << 21) | (imm_11 << 20) | (imm_19_12 << 12) | (rd << 7) | 0x6F

    # JALR
    if mnemonic == "jalr":
        rd = parse_reg(args[0])
        if len(args) == 2:
            imm, rs1 = parse_mem_operand(args[1])
        else:
            rs1 = parse_reg(args[1])
            imm = parse_imm(args[2], labels, pc)
        return ((imm & 0xFFF) << 20) | (rs1 << 15) | (0x0 << 12) | (rd << 7) | 0x67

    # LUI & AUIPC
    if mnemonic == "lui":
        rd = parse_reg(args[0])
        imm = parse_imm(args[1], labels, pc)
        # If immediate passed as e.g. 0x10000, keep upper 20 bits
        if imm > 0xFFFFF:
            imm = imm >> 12
        return ((imm & 0xFFFFF) << 12) | (rd << 7) | 0x37

    if mnemonic == "auipc":
        rd = parse_reg(args[0])
        imm = parse_imm(args[1], labels, pc)
        if imm > 0xFFFFF:
            imm = imm >> 12
        return ((imm & 0xFFFFF) << 12) | (rd << 7) | 0x17

    # ECALL & EBREAK
    if mnemonic == "ecall":
        return 0x00000073
    if mnemonic == "ebreak":
        return 0x00100073

    raise ValueError(f"Unsupported instruction: '{mnemonic}'")

def assemble_file(src_path, out_bin=None, out_hex=None):
    with open(src_path, "r") as f:
        lines = f.readlines()

    # Pass 1: Collect labels and strip comments
    labels = {}
    clean_lines = []
    pc = 0

    for raw_line in lines:
        line = re.sub(r"#.*", "", raw_line).strip()
        if not line:
            continue
        # Check for label
        if ":" in line:
            parts = line.split(":", 1)
            label = parts[0].strip()
            labels[label] = pc
            remainder = parts[1].strip()
            if remainder:
                clean_lines.append((pc, remainder))
                pc += 4
        else:
            clean_lines.append((pc, line))
            pc += 4

    # Pass 2: Assemble instructions
    machine_words = []
    for pc, line in clean_lines:
        word = assemble_line(pc, line, labels)
        if word is not None:
            machine_words.append(word)

    # Output Bin
    if out_bin:
        with open(out_bin, "wb") as f:
            for w in machine_words:
                f.write(w.to_bytes(4, "little"))

    # Output Hex (space or newline separated 8-char hex)
    if out_hex:
        with open(out_hex, "w") as f:
            for w in machine_words:
                f.write(f"{w:08X}\n")

    return machine_words

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("Usage: python3 assembler.py <input.s> [output.bin] [output.hex]")
        sys.exit(1)
    src = sys.argv[1]
    base = os.path.splitext(src)[0]
    out_b = sys.argv[2] if len(sys.argv) > 2 else base + ".bin"
    out_h = sys.argv[3] if len(sys.argv) > 3 else base + ".hex"
    words = assemble_file(src, out_b, out_h)
    print(f"Assembled {len(words)} instructions -> {out_b}, {out_h}")
