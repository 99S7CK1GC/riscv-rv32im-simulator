#!/usr/bin/env python3
"""
Interactive RISC-V (RV32IM) CPU Simulator & Educational Lab
Supports:
  1. Step-by-Step cycle visualizer with Datapath, Control Signals, Breakpoints & Memory Viewer
  2. State Prediction Quiz Mode (predict register / PC changes)
  3. Hardware Bug Injection Mode (observe failure symptoms)
"""

import os
import sys
import time

# --- ANSI Colors for Terminal UI ---
C_RESET = "\033[0m"
C_BOLD = "\033[1m"
C_CYAN = "\033[36m"
C_GREEN = "\033[32m"
C_YELLOW = "\033[33m"
C_BLUE = "\033[34m"
C_MAGENTA = "\033[35m"
C_RED = "\033[31m"
C_BG_BLUE = "\033[44m\033[37m"
C_BG_RED = "\033[41m\033[37m"

ABI_NAMES = [
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0",   "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6",   "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8",   "s9", "s10","s11","t3", "t4", "t5", "t6",
]


def to_s32(val: int) -> int:
    val &= 0xFFFFFFFF
    return val if val < 0x80000000 else val - 0x100000000


class BugConfig:
    def __init__(self):
        self.broken_x0 = False       # Allows writing to x0
        self.no_sign_extend = False  # Zero-extends immediates instead of sign-extending
        self.corrupt_alusrc = False  # Forces ALUSrc = 0 (ALU always gets rs2)
        self.invert_branch = False   # Inverts branch condition


class RV32ISimulator:
    def __init__(self, mem_size: int = 1024 * 1024):
        self.mem_size = mem_size
        self.memory = bytearray(mem_size)
        self.regs = [0] * 32
        self.regs[2] = mem_size  # Default stack pointer at top of RAM
        self.prev_regs = list(self.regs)
        self.pc = 0
        self.prev_pc = 0
        self.cycle_count = 0
        self.halted = False
        self.debug_break = False
        self.exit_code = 0
        self.uart_output: list[str] = []
        self.breakpoints: set[int] = set()
        self.bugs = BugConfig()
        self.last_state: dict = {}

    def load_program(self, binary_bytes: bytes, start_addr: int = 0):
        end = start_addr + len(binary_bytes)
        if end > self.mem_size:
            raise ValueError(f"Program ({len(binary_bytes)} bytes) exceeds RAM ({self.mem_size} bytes)")
        self.memory[start_addr:end] = binary_bytes
        self.pc = start_addr

    def load_hex_file(self, filepath: str, start_addr: int = 0):
        cursor = start_addr
        with open(filepath, "r", encoding="utf-8") as f:
            for line in f:
                s = line.strip()
                if not s or s.startswith("#") or s.startswith("//"):
                    continue
                if s.startswith("@"):
                    cursor = int(s[1:], 16)
                    continue
                for tok in s.split():
                    if tok.startswith("#") or tok.startswith("//"):
                        break
                    word = int(tok, 16)
                    self.memory[cursor:cursor + 4] = word.to_bytes(4, "little")
                    cursor += 4
        self.pc = start_addr

    def read_mem8(self, addr: int) -> int:
        return self.memory[addr] if 0 <= addr < self.mem_size else 0

    def read_mem16(self, addr: int) -> int:
        if 0 <= addr and addr + 2 <= self.mem_size:
            return int.from_bytes(self.memory[addr:addr + 2], "little", signed=False)
        return 0

    def read_mem32(self, addr: int) -> int:
        if 0 <= addr and addr + 4 <= self.mem_size:
            return int.from_bytes(self.memory[addr:addr + 4], "little", signed=False)
        return 0

    def write_mem8(self, addr: int, val: int):
        if addr == 0x10000000:
            self.uart_output.append(chr(val & 0xFF))
            return
        if addr == 0x10000008:
            self.halted = True
            self.exit_code = val & 0xFF
            return
        if 0 <= addr < self.mem_size:
            self.memory[addr] = val & 0xFF

    def write_mem16(self, addr: int, val: int):
        if addr == 0x10000000:
            self.uart_output.append(chr(val & 0xFF))
            return
        if addr == 0x10000008:
            self.halted = True
            self.exit_code = val & 0xFFFF
            return
        if 0 <= addr and addr + 2 <= self.mem_size:
            self.memory[addr:addr + 2] = (val & 0xFFFF).to_bytes(2, "little")

    def write_mem32(self, addr: int, val: int):
        if addr == 0x10000000:
            self.uart_output.append(chr(val & 0xFF))
            return
        if addr == 0x10000008:
            self.halted = True
            self.exit_code = to_s32(val)
            return
        if 0 <= addr and addr + 4 <= self.mem_size:
            self.memory[addr:addr + 4] = (val & 0xFFFFFFFF).to_bytes(4, "little")

    def sign_extend(self, val: int, bits: int) -> int:
        if self.bugs.no_sign_extend:
            return val & ((1 << bits) - 1)
        sign_bit = 1 << (bits - 1)
        return (val & (sign_bit - 1)) - (val & sign_bit)

    def _handle_ecall(self):
        a7 = self.regs[17]
        a0 = self.regs[10]
        if a7 == 1:  # print_int
            self.uart_output.append(str(to_s32(a0)))
            self.pc += 4
            self.cycle_count += 1
            return {"type": "SYSCALL", "asm": f"ecall (print_int {to_s32(a0)})"}
        if a7 == 4:  # print_string
            chars = []
            addr = a0
            for _ in range(4096):
                ch = self.read_mem8(addr)
                if ch == 0:
                    break
                chars.append(chr(ch))
                addr += 1
            self.uart_output.append("".join(chars))
            self.pc += 4
            self.cycle_count += 1
            return {"type": "SYSCALL", "asm": "ecall (print_string)"}
        if a7 == 11:  # print_char
            self.uart_output.append(chr(a0 & 0xFF))
            self.pc += 4
            self.cycle_count += 1
            return {"type": "SYSCALL", "asm": f"ecall (print_char {a0 & 0xFF})"}
        if a7 == 93:  # Linux exit
            self.halted = True
            self.exit_code = to_s32(a0)
            self.cycle_count += 1
            return {"type": "HALT"}
        # a7 == 10, a7 == 0, or bare-metal halt
        self.halted = True
        self.exit_code = 0
        self.cycle_count += 1
        return {"type": "HALT"}

    def decode_and_step(self):
        if self.halted:
            return None

        self.debug_break = False
        self.prev_regs = list(self.regs)
        self.prev_pc = self.pc

        # 1. FETCH
        inst = self.read_mem32(self.pc)
        if inst == 0x00000000:
            self.halted = True
            return {"type": "HALT"}
        if inst == 0x00000073:
            return self._handle_ecall()
        if inst == 0x00100073:
            self.debug_break = True
            self.pc += 4
            self.cycle_count += 1
            return {"type": "EBREAK", "asm": "ebreak"}

        # 2. DECODE
        opcode = inst & 0x7F
        rd = (inst >> 7) & 0x1F
        funct3 = (inst >> 12) & 0x07
        rs1 = (inst >> 15) & 0x1F
        rs2 = (inst >> 20) & 0x1F
        funct7 = (inst >> 25) & 0x7F

        rdata1 = self.regs[rs1]
        rdata2 = self.regs[rs2]

        imm = 0
        fmt = "Unknown"
        asm_str = f"unknown (0x{inst:08X})"

        ctrl = {
            "reg_write": False,
            "alusrc": 0,
            "alu_op": "ADD",
            "mem_read": False,
            "mem_write": False,
            "mem_to_reg": 0,
            "branch": False,
            "jump": False,
        }

        next_pc = (self.pc + 4) & 0xFFFFFFFF

        if opcode == 0x33:  # R-Type (RV32I + RV32M)
            fmt = "R-Type"
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 0
            ctrl["mem_to_reg"] = 0
            if funct7 == 0x01:
                m_ops = ["MUL", "MULH", "MULHSU", "MULHU", "DIV", "DIVU", "REM", "REMU"]
                m_names = ["mul", "mulh", "mulhsu", "mulhu", "div", "divu", "rem", "remu"]
                ctrl["alu_op"] = m_ops[funct3]
                asm_str = f"{m_names[funct3]} {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x0:
                if funct7 == 0x20:
                    ctrl["alu_op"] = "SUB"
                    asm_str = f"sub {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
                else:
                    ctrl["alu_op"] = "ADD"
                    asm_str = f"add {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x1:
                ctrl["alu_op"] = "SLL"
                asm_str = f"sll {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x2:
                ctrl["alu_op"] = "SLT"
                asm_str = f"slt {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x3:
                ctrl["alu_op"] = "SLTU"
                asm_str = f"sltu {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x4:
                ctrl["alu_op"] = "XOR"
                asm_str = f"xor {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x5:
                if funct7 == 0x20:
                    ctrl["alu_op"] = "SRA"
                    asm_str = f"sra {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
                else:
                    ctrl["alu_op"] = "SRL"
                    asm_str = f"srl {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x6:
                ctrl["alu_op"] = "OR"
                asm_str = f"or {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x7:
                ctrl["alu_op"] = "AND"
                asm_str = f"and {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"

        elif opcode == 0x13:  # I-Type ALU
            fmt = "I-Type"
            imm = self.sign_extend(inst >> 20, 12)
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["mem_to_reg"] = 0
            shamt = imm & 0x1F

            if funct3 == 0x0:
                ctrl["alu_op"] = "ADD"; asm_str = f"addi {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x2:
                ctrl["alu_op"] = "SLT"; asm_str = f"slti {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x3:
                ctrl["alu_op"] = "SLTU"; asm_str = f"sltiu {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm & 0xFFF}"
            elif funct3 == 0x4:
                ctrl["alu_op"] = "XOR"; asm_str = f"xori {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x6:
                ctrl["alu_op"] = "OR"; asm_str = f"ori {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x7:
                ctrl["alu_op"] = "AND"; asm_str = f"andi {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x1:
                ctrl["alu_op"] = "SLL"; imm = shamt; asm_str = f"slli {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"
            elif funct3 == 0x5:
                imm = shamt
                if ((inst >> 25) & 0x7F) == 0x20:
                    ctrl["alu_op"] = "SRA"; asm_str = f"srai {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"
                else:
                    ctrl["alu_op"] = "SRL"; asm_str = f"srli {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"

        elif opcode == 0x03:  # Load
            fmt = "I-Type"
            imm = self.sign_extend(inst >> 20, 12)
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "ADD"
            ctrl["mem_read"] = True
            ctrl["mem_to_reg"] = 1
            load_names = {0: "lb", 1: "lh", 2: "lw", 4: "lbu", 5: "lhu"}
            asm_str = f"{load_names.get(funct3, 'load')} {ABI_NAMES[rd]}, {imm}({ABI_NAMES[rs1]})"

        elif opcode == 0x23:  # Store
            fmt = "S-Type"
            raw_imm = ((inst >> 25) << 5) | ((inst >> 7) & 0x1F)
            imm = self.sign_extend(raw_imm, 12)
            ctrl["reg_write"] = False
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "ADD"
            ctrl["mem_write"] = True
            store_names = {0: "sb", 1: "sh", 2: "sw"}
            asm_str = f"{store_names.get(funct3, 'store')} {ABI_NAMES[rs2]}, {imm}({ABI_NAMES[rs1]})"

        elif opcode == 0x63:  # Branch
            fmt = "B-Type"
            raw_imm = (
                (((inst >> 31) & 1) << 12)
                | (((inst >> 7) & 1) << 11)
                | (((inst >> 25) & 0x3F) << 5)
                | (((inst >> 8) & 0xF) << 1)
            )
            imm = self.sign_extend(raw_imm, 13)
            ctrl["branch"] = True
            ctrl["alusrc"] = 0
            bnames = {0: "beq", 1: "bne", 4: "blt", 5: "bge", 6: "bltu", 7: "bgeu"}
            asm_str = f"{bnames.get(funct3, 'branch')} {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}, {imm}"

        elif opcode == 0x37:  # LUI
            fmt = "U-Type"
            imm = inst & 0xFFFFF000
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "LUI"
            ctrl["mem_to_reg"] = 0
            asm_str = f"lui {ABI_NAMES[rd]}, 0x{imm >> 12:X}"

        elif opcode == 0x17:  # AUIPC
            fmt = "U-Type"
            imm = inst & 0xFFFFF000
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "AUIPC"
            ctrl["mem_to_reg"] = 0
            asm_str = f"auipc {ABI_NAMES[rd]}, 0x{imm >> 12:X}"

        elif opcode == 0x6F:  # JAL
            fmt = "J-Type"
            raw_imm = (
                (((inst >> 31) & 1) << 20)
                | (((inst >> 12) & 0xFF) << 12)
                | (((inst >> 20) & 1) << 11)
                | (((inst >> 21) & 0x3FF) << 1)
            )
            imm = self.sign_extend(raw_imm, 21)
            ctrl["reg_write"] = True
            ctrl["jump"] = True
            ctrl["mem_to_reg"] = 2
            asm_str = f"jal {ABI_NAMES[rd]}, {imm}"
            next_pc = (self.pc + imm) & 0xFFFFFFFF

        elif opcode == 0x67:  # JALR
            fmt = "I-Type"
            imm = self.sign_extend(inst >> 20, 12)
            ctrl["reg_write"] = True
            ctrl["jump"] = True
            ctrl["mem_to_reg"] = 2
            asm_str = f"jalr {ABI_NAMES[rd]}, {imm}({ABI_NAMES[rs1]})"
            next_pc = (rdata1 + imm) & ~1 & 0xFFFFFFFF

        if self.bugs.corrupt_alusrc:
            ctrl["alusrc"] = 0

        # 3. EXECUTE (ALU)
        alu_in_a = self.pc if ctrl["alu_op"] == "AUIPC" else rdata1
        alu_in_b = imm if ctrl["alusrc"] == 1 else rdata2

        alu_res = 0
        op = ctrl["alu_op"]
        s_a = to_s32(alu_in_a)
        s_b = to_s32(alu_in_b)
        u_a = alu_in_a & 0xFFFFFFFF
        u_b = alu_in_b & 0xFFFFFFFF

        if op == "ADD":     alu_res = (u_a + u_b) & 0xFFFFFFFF
        elif op == "SUB":   alu_res = (u_a - u_b) & 0xFFFFFFFF
        elif op == "SLL":   alu_res = (u_a << (u_b & 0x1F)) & 0xFFFFFFFF
        elif op == "SLT":   alu_res = 1 if s_a < s_b else 0
        elif op == "SLTU":  alu_res = 1 if u_a < u_b else 0
        elif op == "XOR":   alu_res = u_a ^ u_b
        elif op == "SRL":   alu_res = u_a >> (u_b & 0x1F)
        elif op == "SRA":   alu_res = (s_a >> (u_b & 0x1F)) & 0xFFFFFFFF
        elif op == "OR":    alu_res = u_a | u_b
        elif op == "AND":   alu_res = u_a & u_b
        elif op == "LUI":   alu_res = u_b
        elif op == "AUIPC": alu_res = (self.pc + imm) & 0xFFFFFFFF
        elif op == "MUL":   alu_res = (s_a * s_b) & 0xFFFFFFFF
        elif op == "MULH":  alu_res = ((s_a * s_b) >> 32) & 0xFFFFFFFF
        elif op == "MULHSU": alu_res = ((s_a * u_b) >> 32) & 0xFFFFFFFF
        elif op == "MULHU": alu_res = ((u_a * u_b) >> 32) & 0xFFFFFFFF
        elif op == "DIV":
            if s_b == 0:
                alu_res = 0xFFFFFFFF
            elif s_a == -0x80000000 and s_b == -1:
                alu_res = 0x80000000
            else:
                q = int(abs(s_a) // abs(s_b))
                if (s_a < 0) ^ (s_b < 0):
                    q = -q
                alu_res = q & 0xFFFFFFFF
        elif op == "DIVU":
            alu_res = 0xFFFFFFFF if u_b == 0 else (u_a // u_b) & 0xFFFFFFFF
        elif op == "REM":
            if s_b == 0:
                alu_res = u_a
            elif s_a == -0x80000000 and s_b == -1:
                alu_res = 0
            else:
                q = int(abs(s_a) // abs(s_b))
                if (s_a < 0) ^ (s_b < 0):
                    q = -q
                alu_res = (s_a - q * s_b) & 0xFFFFFFFF
        elif op == "REMU":
            alu_res = u_a if u_b == 0 else (u_a % u_b) & 0xFFFFFFFF

        branch_taken = False
        if ctrl["branch"]:
            sa = to_s32(rdata1)
            sb = to_s32(rdata2)
            if funct3 == 0x0:   branch_taken = (rdata1 == rdata2)
            elif funct3 == 0x1: branch_taken = (rdata1 != rdata2)
            elif funct3 == 0x4: branch_taken = (sa < sb)
            elif funct3 == 0x5: branch_taken = (sa >= sb)
            elif funct3 == 0x6: branch_taken = (rdata1 < rdata2)
            elif funct3 == 0x7: branch_taken = (rdata1 >= rdata2)

            if self.bugs.invert_branch:
                branch_taken = not branch_taken
            if branch_taken:
                next_pc = (self.pc + imm) & 0xFFFFFFFF

        # 4. MEMORY
        mem_rdata = 0
        if ctrl["mem_read"]:
            mem_addr = alu_res
            if funct3 == 0x0:   mem_rdata = self.sign_extend(self.read_mem8(mem_addr), 8) & 0xFFFFFFFF
            elif funct3 == 0x1: mem_rdata = self.sign_extend(self.read_mem16(mem_addr), 16) & 0xFFFFFFFF
            elif funct3 == 0x2: mem_rdata = self.read_mem32(mem_addr)
            elif funct3 == 0x4: mem_rdata = self.read_mem8(mem_addr)
            elif funct3 == 0x5: mem_rdata = self.read_mem16(mem_addr)

        if ctrl["mem_write"]:
            mem_addr = alu_res
            if funct3 == 0x0:   self.write_mem8(mem_addr, rdata2 & 0xFF)
            elif funct3 == 0x1: self.write_mem16(mem_addr, rdata2 & 0xFFFF)
            elif funct3 == 0x2: self.write_mem32(mem_addr, rdata2)

        # 5. WRITE-BACK
        wb_val = 0
        if ctrl["reg_write"]:
            if ctrl["mem_to_reg"] == 0:   wb_val = alu_res
            elif ctrl["mem_to_reg"] == 1: wb_val = mem_rdata
            elif ctrl["mem_to_reg"] == 2: wb_val = (self.pc + 4) & 0xFFFFFFFF

            if rd != 0 or self.bugs.broken_x0:
                self.regs[rd] = wb_val

        self.last_state = {
            "pc": self.pc,
            "next_pc": next_pc,
            "inst": inst,
            "asm": asm_str,
            "fmt": fmt,
            "opcode": opcode,
            "rd": rd, "rs1": rs1, "rs2": rs2, "imm": imm,
            "ctrl": ctrl,
            "alu_in_a": alu_in_a,
            "alu_in_b": alu_in_b,
            "alu_res": alu_res,
            "branch_taken": branch_taken,
            "mem_rdata": mem_rdata,
            "wb_val": wb_val,
        }

        self.pc = next_pc
        self.cycle_count += 1
        return self.last_state


def dump_memory(sim: RV32ISimulator, addr: int, length: int = 64):
    for off in range(0, length, 16):
        row = addr + off
        bytes_slice = [sim.read_mem8(row + i) for i in range(min(16, length - off))]
        hex_part = " ".join(f"{b:02X}" for b in bytes_slice)
        asc_part = "".join(chr(b) if 32 <= b < 127 else "." for b in bytes_slice)
        print(f"0x{row:08X}: {hex_part:<47} |{asc_part}|")


def render_state(sim: RV32ISimulator):
    st = sim.last_state
    if not st or "asm" not in st:
        return

    os.system("clear")
    print(f"{C_BOLD}{C_BG_BLUE}=== RISC-V (RV32IM) CPU SIMULATOR LAB | Cycle #{sim.cycle_count:04d} ==={C_RESET}")
    print(f" {C_BOLD}PC:{C_RESET} 0x{st['pc']:08X}  |  {C_BOLD}Inst:{C_RESET} 0x{st['inst']:08X}  |  {C_BOLD}Format:{C_RESET} {st['fmt']}  |  {C_GREEN}{C_BOLD}{st['asm']}{C_RESET}")
    print("─" * 78)

    c = st["ctrl"]
    reg_w_str = f"{C_GREEN}1{C_RESET}" if c["reg_write"] else "0"
    mem_r_str = f"{C_GREEN}1{C_RESET}" if c["mem_read"] else "0"
    mem_w_str = f"{C_GREEN}1{C_RESET}" if c["mem_write"] else "0"
    br_str = f"{C_YELLOW}TAKEN{C_RESET}" if st["branch_taken"] else ("1 (not taken)" if c["branch"] else "0")

    print(f"{C_CYAN}{C_BOLD}[CONTROL SIGNALS]{C_RESET}")
    print(f" RegWrite: {reg_w_str} | ALUSrc: {c['alusrc']} (0=rs2, 1=imm) | ALUOp: {c['alu_op']:<6} | MemRead: {mem_r_str} | MemWrite: {mem_w_str} | Branch: {br_str}")
    print("─" * 78)

    print(f"{C_MAGENTA}{C_BOLD}[DATAPATH BUSES & ALU]{C_RESET}")
    print(f" Bus rs1 (x{st['rs1']:02d}): 0x{sim.prev_regs[st['rs1']]:08X}  |  Bus rs2 (x{st['rs2']:02d}): 0x{sim.prev_regs[st['rs2']]:08X}  |  Imm: 0x{st['imm'] & 0xFFFFFFFF:08X} ({st['imm']})")
    print(f" ALU In A : 0x{st['alu_in_a']:08X}  |  ALU In B : 0x{st['alu_in_b']:08X}  |  ALU Result: 0x{st['alu_res']:08X}")
    if c["reg_write"]:
        print(f" Write-Back Bus -> {C_YELLOW}x{st['rd']} ({ABI_NAMES[st['rd']]}) <= 0x{st['wb_val']:08X}{C_RESET}")
    print("─" * 78)

    print(f"{C_BLUE}{C_BOLD}[REGISTER FILE]{C_RESET}")
    for row in range(4):
        line = ""
        for col in range(8):
            reg_idx = row * 8 + col
            val = sim.regs[reg_idx]
            prev = sim.prev_regs[reg_idx]
            name = ABI_NAMES[reg_idx]
            if val != prev:
                line += f"{C_BG_RED}x{reg_idx:02d}({name:<4}):{val:08X}{C_RESET} "
            else:
                line += f"x{reg_idx:02d}({name:<4}):{val:08X} "
        print(line)
    print("─" * 78)

    if sim.uart_output:
        print(f"{C_GREEN}{C_BOLD}[UART CONSOLE OUTPUT]:{C_RESET} " + "".join(sim.uart_output))
        print("─" * 78)


def run_step_mode(sim: RV32ISimulator):
    print("Step Debugger: ENTER=step | c=continue | r=run | b <hex>=break | bl=list | del <hex> | x <hex> [n]=mem | q=quit")
    run_all = False
    continue_mode = False
    while not sim.halted:
        if continue_mode and sim.pc in sim.breakpoints:
            continue_mode = False
            print(f"{C_YELLOW}Hit breakpoint at 0x{sim.pc:08X}{C_RESET}")

        if not run_all and not continue_mode:
            while True:
                raw = input(f"{C_BOLD}[PC=0x{sim.pc:08X}] (ENTER/c/r/b/bl/del/x/q): {C_RESET}").strip()
                if raw == "":
                    break
                parts = raw.split()
                cmd = parts[0].lower()
                if cmd == "r":
                    run_all = True
                    break
                if cmd == "c":
                    continue_mode = True
                    break
                if cmd == "q":
                    return
                if cmd == "b" and len(parts) >= 2:
                    addr = int(parts[1], 16)
                    sim.breakpoints.add(addr)
                    print(f"Breakpoint set at 0x{addr:08X}")
                elif cmd == "del" and len(parts) >= 2:
                    addr = int(parts[1], 16)
                    sim.breakpoints.discard(addr)
                    print(f"Breakpoint removed at 0x{addr:08X}")
                elif cmd == "bl":
                    print("Breakpoints:", [f"0x{bp:08X}" for bp in sorted(sim.breakpoints)])
                elif cmd == "x" and len(parts) >= 2:
                    addr = int(parts[1], 16)
                    length = int(parts[2], 0) if len(parts) >= 3 else 64
                    dump_memory(sim, addr, length)
                else:
                    print("Unknown command. Use ENTER, c, r, b <hex>, del <hex>, bl, x <hex> [n], q.")

        st = sim.decode_and_step()
        if not st or st.get("type") == "HALT":
            break
        if st.get("type") == "EBREAK":
            continue_mode = False
            run_all = False
            print(f"{C_YELLOW}EBREAK at 0x{sim.prev_pc:08X}{C_RESET}")
        if not continue_mode:
            render_state(sim)
            if run_all:
                time.sleep(0.05)

    print(f"\n{C_GREEN}{C_BOLD}Execution finished! Total cycles: {sim.cycle_count} | Exit: {sim.exit_code}{C_RESET}")
    if sim.uart_output:
        print(f"{C_GREEN}UART:{C_RESET} " + "".join(sim.uart_output))


def run_predict_quiz(sim: RV32ISimulator):
    print(f"{C_BOLD}{C_YELLOW}=== RISC-V PREDICT-THE-NEXT-STATE CHALLENGE ==={C_RESET}")
    print("You will see the current CPU state and upcoming instruction.")
    print("Predict either the next PC or the destination register value!\n")

    score = 0
    total = 0

    while not sim.halted:
        inst = sim.read_mem32(sim.pc)
        if inst == 0x00000073 or inst == 0x00000000:
            break

        opcode = inst & 0x7F
        rd = (inst >> 7) & 0x1F
        print(f"\n{C_BOLD}Current PC:{C_RESET} 0x{sim.pc:08X}  |  {C_BOLD}Instruction Word:{C_RESET} 0x{inst:08X}")

        is_branch_or_jump = opcode in (0x63, 0x6F, 0x67)
        if is_branch_or_jump:
            q_type = "pc"
            prompt = "What will be the NEXT PC after this branch/jump instruction? (hex, e.g. 0x10): "
        else:
            q_type = "reg"
            prompt = f"What value will be in register {ABI_NAMES[rd]} (x{rd}) after this instruction? (hex/dec): "

        st = sim.decode_and_step()
        if not st or st.get("type") == "HALT":
            break

        print(f"Decoded Instruction: {C_CYAN}{st['asm']}{C_RESET}")
        user_ans = input(prompt).strip()

        correct = False
        if q_type == "pc":
            exp = st["next_pc"]
            expected_str = f"0x{exp:08X}"
            try:
                ans_int = int(user_ans, 16) if user_ans.startswith("0x") or any(c in user_ans.lower() for c in "abcdef") else int(user_ans)
                correct = (ans_int == exp)
            except ValueError:
                pass
        else:
            exp = sim.regs[rd]
            expected_str = f"0x{exp:08X} ({exp})"
            try:
                ans_int = int(user_ans, 0)
                correct = (ans_int == exp)
            except ValueError:
                pass

        total += 1
        if correct:
            score += 1
            print(f"{C_GREEN}{C_BOLD} CORRECT! Excellent datapath prediction.{C_RESET}")
        else:
            print(f"{C_RED}{C_BOLD} INCORRECT.{C_RESET} Expected: {expected_str}. (Your input: '{user_ans}')")

        render_state(sim)
        input("Press ENTER to continue to next instruction...")

    print(f"\n{C_BOLD}Quiz Completed! Final Score: {score}/{total} ({score * 100 // (total if total else 1)}%){C_RESET}\n")


def run_bug_injection_lab(sim: RV32ISimulator):
    print(f"{C_BOLD}{C_RED}=== RISC-V HARDWARE BUG INJECTION LAB ==={C_RESET}")
    print("Select a hardware fault to inject into the datapath:")
    print(" 1. Broken x0 Register: Allows writes to x0 (violates x0 == 0).")
    print(" 2. Broken Sign Extension: Zero-extends immediates instead of propagating sign.")
    print(" 3. Corrupt ALUSrc: Forces ALUSrc=0 (ALU always receives rs2 instead of immediate).")
    print(" 4. Inverted Branch Condition: Flips branch condition logic.")

    choice = input("\nEnter bug number (1-4): ").strip()
    if choice == "1":
        sim.bugs.broken_x0 = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Register x0 is now writable!")
    elif choice == "2":
        sim.bugs.no_sign_extend = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Immediate sign extension disabled!")
    elif choice == "3":
        sim.bugs.corrupt_alusrc = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: ALUSrc stuck at 0 (rs2)!")
    elif choice == "4":
        sim.bugs.invert_branch = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Branch evaluation inverted!")

    print("\nStarting execution with fault active...\n")
    run_step_mode(sim)


# Built-in Default Test Program matching tests/fibonacci.s (prints 'OK\n')
SAMPLE_PROGRAM = [
    0x00000293,  # addi t0, zero, 0
    0x00100313,  # addi t1, zero, 1
    0x00700393,  # addi t2, zero, 7
    0x00000413,  # addi s0, zero, 0
    0x00740C63,  # beq s0, t2, print_ok
    0x00628833,  # add a6, t0, t1
    0x00030293,  # addi t0, t1, 0
    0x00080313,  # addi t1, a6, 0
    0x00140413,  # addi s0, s0, 1
    0xFE0006E3,  # beq zero, zero, fib_loop
    0x10000937,  # lui s2, 0x10000
    0x04F00893,  # addi a7, zero, 79 ('O')
    0x01190023,  # sb a7, 0(s2)
    0x04B00893,  # addi a7, zero, 75 ('K')
    0x01190023,  # sb a7, 0(s2)
    0x00A00893,  # addi a7, zero, 10 ('\n')
    0x01190023,  # sb a7, 0(s2)
    0x00000073,  # ecall
]


def main():
    sim = RV32ISimulator()

    if len(sys.argv) > 2 and os.path.exists(sys.argv[2]):
        path = sys.argv[2]
        if path.endswith(".hex"):
            sim.load_hex_file(path)
        else:
            with open(path, "rb") as f:
                sim.load_program(f.read())
    else:
        sim.load_program(b"".join(inst.to_bytes(4, "little") for inst in SAMPLE_PROGRAM))

    mode = sys.argv[1] if len(sys.argv) > 1 else "--step"
    if mode == "--predict":
        run_predict_quiz(sim)
    elif mode == "--bug":
        run_bug_injection_lab(sim)
    else:
        run_step_mode(sim)


if __name__ == "__main__":
    main()
