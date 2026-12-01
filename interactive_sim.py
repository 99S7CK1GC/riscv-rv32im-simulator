#!/usr/bin/env python3
"""
Interactive RISC-V (RV32I) CPU Simulator & Educational Lab
Supports:
  1. Step-by-Step cycle visualizer with Datapath & Control Signal tracing
  2. State Prediction Quiz Mode (predict register / PC changes)
  3. Hardware Bug Injection Mode (observe failure symptoms)
"""

import sys
import os
import time

# --- ANSI Colors for Terminal UI ---
C_RESET   = "\033[0m"
C_BOLD    = "\033[1m"
C_CYAN    = "\033[36m"
C_GREEN   = "\033[32m"
C_YELLOW  = "\033[33m"
C_BLUE    = "\033[34m"
C_MAGENTA = "\033[35m"
C_RED     = "\033[31m"
C_BG_BLUE = "\033[44m\033[37m"
C_BG_RED  = "\033[41m\033[37m"

ABI_NAMES = [
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0",   "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6",   "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8",   "s9", "s10","s11","t3", "t4", "t5", "t6"
]

class BugConfig:
    def __init__(self):
        self.broken_x0 = False           # Allows writing to x0
        self.no_sign_extend = False      # Zero-extends immediates instead of sign-extending
        self.corrupt_alusrc = False      # Forces ALUSrc = 0 (ALU always gets rs2)
        self.invert_branch = False       # Inverts branch condition

class RV32ISimulator:
    def __init__(self, mem_size=65536):
        self.mem_size = mem_size
        self.memory = bytearray(mem_size)
        self.regs = [0] * 32
        self.prev_regs = [0] * 32
        self.pc = 0
        self.prev_pc = 0
        self.cycle_count = 0
        self.halted = False
        self.uart_output = []
        self.bugs = BugConfig()

        # Last executed datapath state for inspection
        self.last_state = {}

    def load_program(self, binary_bytes, start_addr=0):
        self.memory[start_addr:start_addr + len(binary_bytes)] = binary_bytes
        self.pc = start_addr

    def read_mem32(self, addr):
        if addr + 4 <= self.mem_size:
            return int.from_bytes(self.memory[addr:addr+4], byteorder='little', signed=False)
        return 0

    def write_mem32(self, addr, val):
        if addr == 0x10000000: # MMIO UART TX
            ch = chr(val & 0xFF)
            self.uart_output.append(ch)
            return
        if addr + 4 <= self.mem_size:
            self.memory[addr:addr+4] = (val & 0xFFFFFFFF).to_bytes(4, byteorder='little')

    def write_mem_byte(self, addr, val):
        if addr == 0x10000000:
            ch = chr(val & 0xFF)
            self.uart_output.append(ch)
            return
        if addr < self.mem_size:
            self.memory[addr] = val & 0xFF

    def sign_extend(self, val, bits):
        if self.bugs.no_sign_extend:
            return val & ((1 << bits) - 1)
        sign_bit = 1 << (bits - 1)
        return (val & (sign_bit - 1)) - (val & sign_bit)

    def decode_and_step(self):
        if self.halted:
            return None

        self.prev_regs = list(self.regs)
        self.prev_pc = self.pc

        # 1. FETCH
        inst = self.read_mem32(self.pc)
        if inst == 0x00000073 or inst == 0x00000000: # ECALL or zeroes (HALT in simulator)
            self.halted = True
            return {"type": "HALT"}

        # 2. DECODE
        opcode = inst & 0x7F
        rd     = (inst >> 7) & 0x1F
        funct3 = (inst >> 12) & 0x07
        rs1    = (inst >> 15) & 0x1F
        rs2    = (inst >> 20) & 0x1F
        funct7 = (inst >> 25) & 0x7F

        rdata1 = self.regs[rs1]
        rdata2 = self.regs[rs2]

        imm = 0
        fmt = "Unknown"
        asm_str = "unknown"

        # Default control signals
        ctrl = {
            "reg_write": False,
            "alusrc": 0,       # 0: rs2, 1: imm
            "alu_op": "ADD",
            "mem_read": False,
            "mem_write": False,
            "mem_to_reg": 0,   # 0: ALU, 1: Mem, 2: PC+4
            "branch": False,
            "jump": False
        }

        next_pc = self.pc + 4

        # OPCODES
        if opcode == 0x33: # R-Type
            fmt = "R-Type"
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 0
            ctrl["mem_to_reg"] = 0
            if funct3 == 0x0:
                if funct7 == 0x20:
                    ctrl["alu_op"] = "SUB"; asm_str = f"sub {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
                else:
                    ctrl["alu_op"] = "ADD"; asm_str = f"add {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x1: ctrl["alu_op"] = "SLL"; asm_str = f"sll {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x2: ctrl["alu_op"] = "SLT"; asm_str = f"slt {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x3: ctrl["alu_op"] = "SLTU"; asm_str = f"sltu {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x4: ctrl["alu_op"] = "XOR"; asm_str = f"xor {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x5:
                if funct7 == 0x20:
                    ctrl["alu_op"] = "SRA"; asm_str = f"sra {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
                else:
                    ctrl["alu_op"] = "SRL"; asm_str = f"srl {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x6: ctrl["alu_op"] = "OR"; asm_str = f"or {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"
            elif funct3 == 0x7: ctrl["alu_op"] = "AND"; asm_str = f"and {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}"

        elif opcode == 0x13: # I-Type ALU
            fmt = "I-Type"
            raw_imm = inst >> 20
            imm = self.sign_extend(raw_imm, 12)
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["mem_to_reg"] = 0
            shamt = imm & 0x1F

            if funct3 == 0x0: ctrl["alu_op"] = "ADD"; asm_str = f"addi {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x2: ctrl["alu_op"] = "SLT"; asm_str = f"slti {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x3: ctrl["alu_op"] = "SLTU"; asm_str = f"sltiu {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm & 0xFFF}"
            elif funct3 == 0x4: ctrl["alu_op"] = "XOR"; asm_str = f"xori {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x6: ctrl["alu_op"] = "OR"; asm_str = f"ori {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x7: ctrl["alu_op"] = "AND"; asm_str = f"andi {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {imm}"
            elif funct3 == 0x1: ctrl["alu_op"] = "SLL"; imm = shamt; asm_str = f"slli {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"
            elif funct3 == 0x5:
                if (inst >> 25) & 0x7F == 0x20:
                    ctrl["alu_op"] = "SRA"; imm = shamt; asm_str = f"srai {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"
                else:
                    ctrl["alu_op"] = "SRL"; imm = shamt; asm_str = f"srli {ABI_NAMES[rd]}, {ABI_NAMES[rs1]}, {shamt}"

        elif opcode == 0x03: # Load
            fmt = "I-Type"
            raw_imm = inst >> 20
            imm = self.sign_extend(raw_imm, 12)
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "ADD"
            ctrl["mem_read"] = True
            ctrl["mem_to_reg"] = 1
            load_names = {0: "lb", 1: "lh", 2: "lw", 4: "lbu", 5: "lhu"}
            asm_str = f"{load_names.get(funct3, 'load')} {ABI_NAMES[rd]}, {imm}({ABI_NAMES[rs1]})"

        elif opcode == 0x23: # Store
            fmt = "S-Type"
            raw_imm = ((inst >> 25) << 5) | ((inst >> 7) & 0x1F)
            imm = self.sign_extend(raw_imm, 12)
            ctrl["reg_write"] = False
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "ADD"
            ctrl["mem_write"] = True
            store_names = {0: "sb", 1: "sh", 2: "sw"}
            asm_str = f"{store_names.get(funct3, 'store')} {ABI_NAMES[rs2]}, {imm}({ABI_NAMES[rs1]})"

        elif opcode == 0x63: # Branch
            fmt = "B-Type"
            raw_imm = (((inst >> 31) & 1) << 12) | (((inst >> 7) & 1) << 11) | (((inst >> 25) & 0x3F) << 5) | (((inst >> 8) & 0xF) << 1)
            imm = self.sign_extend(raw_imm, 13)
            ctrl["branch"] = True
            ctrl["alusrc"] = 0
            bnames = {0: "beq", 1: "bne", 4: "blt", 5: "bge", 6: "bltu", 7: "bgeu"}
            asm_str = f"{bnames.get(funct3, 'branch')} {ABI_NAMES[rs1]}, {ABI_NAMES[rs2]}, {imm}"

        elif opcode == 0x37: # LUI
            fmt = "U-Type"
            imm = inst & 0xFFFFF000
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "LUI"
            ctrl["mem_to_reg"] = 0
            asm_str = f"lui {ABI_NAMES[rd]}, 0x{imm >> 12:X}"

        elif opcode == 0x17: # AUIPC
            fmt = "U-Type"
            imm = inst & 0xFFFFF000
            ctrl["reg_write"] = True
            ctrl["alusrc"] = 1
            ctrl["alu_op"] = "AUIPC"
            ctrl["mem_to_reg"] = 0
            asm_str = f"auipc {ABI_NAMES[rd]}, 0x{imm >> 12:X}"

        elif opcode == 0x6F: # JAL
            fmt = "J-Type"
            raw_imm = (((inst >> 31) & 1) << 20) | (((inst >> 12) & 0xFF) << 12) | (((inst >> 20) & 1) << 11) | (((inst >> 21) & 0x3FF) << 1)
            imm = self.sign_extend(raw_imm, 21)
            ctrl["reg_write"] = True
            ctrl["jump"] = True
            ctrl["mem_to_reg"] = 2
            asm_str = f"jal {ABI_NAMES[rd]}, {imm}"
            next_pc = self.pc + imm

        elif opcode == 0x67: # JALR
            fmt = "I-Type"
            imm = self.sign_extend(inst >> 20, 12)
            ctrl["reg_write"] = True
            ctrl["jump"] = True
            ctrl["mem_to_reg"] = 2
            asm_str = f"jalr {ABI_NAMES[rd]}, {imm}({ABI_NAMES[rs1]})"
            next_pc = (rdata1 + imm) & ~1

        # BUG INJECTION: Force alusrc to 0
        if self.bugs.corrupt_alusrc:
            ctrl["alusrc"] = 0

        # 3. EXECUTE (ALU)
        alu_in_a = self.pc if ctrl["alu_op"] == "AUIPC" else rdata1
        alu_in_b = imm if ctrl["alusrc"] == 1 else rdata2

        alu_res = 0
        op = ctrl["alu_op"]
        if op == "ADD":   alu_res = (alu_in_a + alu_in_b) & 0xFFFFFFFF
        elif op == "SUB": alu_res = (alu_in_a - alu_in_b) & 0xFFFFFFFF
        elif op == "SLL": alu_res = (alu_in_a << (alu_in_b & 0x1F)) & 0xFFFFFFFF
        elif op == "SLT":
            s_a = alu_in_a if alu_in_a < 0x80000000 else alu_in_a - 0x100000000
            s_b = alu_in_b if alu_in_b < 0x80000000 else alu_in_b - 0x100000000
            alu_res = 1 if s_a < s_b else 0
        elif op == "SLTU": alu_res = 1 if alu_in_a < alu_in_b else 0
        elif op == "XOR": alu_res = alu_in_a ^ alu_in_b
        elif op == "SRL": alu_res = (alu_in_a & 0xFFFFFFFF) >> (alu_in_b & 0x1F)
        elif op == "SRA":
            s_a = alu_in_a if alu_in_a < 0x80000000 else alu_in_a - 0x100000000
            alu_res = (s_a >> (alu_in_b & 0x1F)) & 0xFFFFFFFF
        elif op == "OR":  alu_res = alu_in_a | alu_in_b
        elif op == "AND": alu_res = alu_in_a & alu_in_b
        elif op == "LUI": alu_res = alu_in_b & 0xFFFFFFFF
        elif op == "AUIPC": alu_res = (self.pc + imm) & 0xFFFFFFFF

        # Branch evaluation
        branch_taken = False
        if ctrl["branch"]:
            s_a = rdata1 if rdata1 < 0x80000000 else rdata1 - 0x100000000
            s_b = rdata2 if rdata2 < 0x80000000 else rdata2 - 0x100000000
            if funct3 == 0x0: branch_taken = (rdata1 == rdata2)
            elif funct3 == 0x1: branch_taken = (rdata1 != rdata2)
            elif funct3 == 0x4: branch_taken = (s_a < s_b)
            elif funct3 == 0x5: branch_taken = (s_a >= s_b)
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
            if funct3 == 0x2: # LW
                mem_rdata = self.read_mem32(mem_addr)
            elif funct3 == 0x0: # LB
                b = self.memory[mem_addr] if mem_addr < self.mem_size else 0
                mem_rdata = self.sign_extend(b, 8) & 0xFFFFFFFF
            elif funct3 == 0x4: # LBU
                mem_rdata = self.memory[mem_addr] if mem_addr < self.mem_size else 0

        if ctrl["mem_write"]:
            mem_addr = alu_res
            if funct3 == 0x2: # SW
                self.write_mem32(mem_addr, rdata2)
            elif funct3 == 0x0: # SB
                self.write_mem_byte(mem_addr, rdata2 & 0xFF)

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
            "wb_val": wb_val
        }

        self.pc = next_pc
        self.cycle_count += 1
        return self.last_state

def render_state(sim):
    st = sim.last_state
    if not st or "asm" not in st:
        return

    os.system("clear")
    print(f"{C_BOLD}{C_BG_BLUE}=== RISC-V (RV32I) CPU SIMULATOR LAB | Cycle #{sim.cycle_count:04d} ==={C_RESET}")
    print(f" {C_BOLD}PC:{C_RESET} 0x{st['pc']:08X}  |  {C_BOLD}Inst:{C_RESET} 0x{st['inst']:08X}  |  {C_BOLD}Format:{C_RESET} {st['fmt']}  |  {C_GREEN}{C_BOLD}{st['asm']}{C_RESET}")
    print("─" * 78)

    # 1. Control Signals
    c = st['ctrl']
    reg_w_str = f"{C_GREEN}1{C_RESET}" if c['reg_write'] else "0"
    mem_r_str = f"{C_GREEN}1{C_RESET}" if c['mem_read'] else "0"
    mem_w_str = f"{C_GREEN}1{C_RESET}" if c['mem_write'] else "0"
    br_str    = f"{C_YELLOW}TAKEN{C_RESET}" if st['branch_taken'] else ("1 (not taken)" if c['branch'] else "0")

    print(f"{C_CYAN}{C_BOLD}[CONTROL SIGNALS]{C_RESET}")
    print(f" RegWrite: {reg_w_str} | ALUSrc: {c['alusrc']} (0=rs2, 1=imm) | ALUOp: {c['alu_op']:<5} | MemRead: {mem_r_str} | MemWrite: {mem_w_str} | Branch: {br_str}")
    print("─" * 78)

    # 2. Datapath Buses
    print(f"{C_MAGENTA}{C_BOLD}[DATAPATH BUSES & ALU]{C_RESET}")
    print(f" Bus rs1 (x{st['rs1']:02d}): 0x{sim.prev_regs[st['rs1']]:08X}  |  Bus rs2 (x{st['rs2']:02d}): 0x{sim.prev_regs[st['rs2']]:08X}  |  Imm: 0x{st['imm'] & 0xFFFFFFFF:08X} ({st['imm']})")
    print(f" ALU In A : 0x{st['alu_in_a']:08X}  |  ALU In B : 0x{st['alu_in_b']:08X}  |  ALU Result: 0x{st['alu_res']:08X}")
    if c['reg_write']:
        print(f" Write-Back Bus -> {C_YELLOW}x{st['rd']} ({ABI_NAMES[st['rd']]}) <= 0x{st['wb_val']:08X}{C_RESET}")
    print("─" * 78)

    # 3. Register File Grid (8 cols x 4 rows)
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

    # MMIO Output
    if sim.uart_output:
        print(f"{C_GREEN}{C_BOLD}[UART CONSOLE OUTPUT]:{C_RESET} " + "".join(sim.uart_output))
        print("─" * 78)

def run_step_mode(sim):
    print("Running in Step-by-Step mode. Press ENTER to advance, 'r' to run all, 'q' to quit.")
    run_all = False
    while not sim.halted:
        st = sim.decode_and_step()
        if not st or st.get("type") == "HALT":
            break
        render_state(sim)
        if not run_all:
            cmd = input(f"{C_BOLD}[Step: ENTER, Run: 'r', Quit: 'q']: {C_RESET}").strip().lower()
            if cmd == 'r':
                run_all = True
            elif cmd == 'q':
                break
        else:
            time.sleep(0.05)
    print(f"\n{C_GREEN}{C_BOLD}Execution finished! Total cycles: {sim.cycle_count}{C_RESET}")

def run_predict_quiz(sim):
    print(f"{C_BOLD}{C_YELLOW}=== RISC-V PREDICT-THE-NEXT-STATE CHALLENGE ==={C_RESET}")
    print("You will see the current CPU state and upcoming instruction.")
    print("Predict either the next PC or the destination register value!\n")

    score = 0
    total = 0

    while not sim.halted:
        inst = sim.read_mem32(sim.pc)
        if inst == 0x00000073 or inst == 0x00000000:
            break

        # Peek ahead
        opcode = inst & 0x7F
        rd     = (inst >> 7) & 0x1F

        print(f"\n{C_BOLD}Current PC:{C_RESET} 0x{sim.pc:08X}  |  {C_BOLD}Instruction Word:{C_RESET} 0x{inst:08X}")
        
        # Determine quiz question type
        is_branch_or_jump = (opcode in [0x63, 0x6F, 0x67])
        if is_branch_or_jump:
            q_type = "pc"
            prompt = f"What will be the NEXT PC after this branch/jump instruction? (in hex, e.g. 0x00000010 or 10): "
        else:
            q_type = "reg"
            prompt = f"What value will be in register {ABI_NAMES[rd]} (x{rd}) after this instruction? (hex/dec): "

        st = sim.decode_and_step()
        if not st or st.get("type") == "HALT":
            break

        print(f"Decoded Instruction: {C_CYAN}{st['asm']}{C_RESET}")
        user_ans = input(prompt).strip()

        correct = False
        expected_str = ""
        if q_type == "pc":
            exp = st['next_pc']
            expected_str = f"0x{exp:08X}"
            try:
                ans_int = int(user_ans, 16) if user_ans.startswith("0x") or any(c in user_ans.lower() for c in 'abcdef') else int(user_ans)
                if ans_int == exp:
                    correct = True
            except:
                pass
        else:
            exp = sim.regs[rd]
            expected_str = f"0x{exp:08X} ({exp})"
            try:
                ans_int = int(user_ans, 16) if user_ans.startswith("0x") else int(user_ans)
                if ans_int == exp:
                    correct = True
            except:
                pass

        total += 1
        if correct:
            score += 1
            print(f"{C_GREEN}{C_BOLD} CORRECT! Excellent datapath prediction.{C_RESET}")
        else:
            print(f"{C_RED}{C_BOLD} INCORRECT.{C_RESET} Expected: {expected_str}. (Your input: '{user_ans}')")

        render_state(sim)
        input("Press ENTER to continue to next instruction...")

    print(f"\n{C_BOLD}Quiz Completed! Final Score: {score}/{total} ({score*100//(total if total else 1)}%){C_RESET}\n")

def run_bug_injection_lab(sim):
    print(f"{C_BOLD}{C_RED}=== RISC-V HARDWARE BUG INJECTION LAB ==={C_RESET}")
    print("Select a hardware fault to inject into the datapath:")
    print(" 1. Broken x0 Register: Allows writes to x0 (violates x0 == 0).")
    print(" 2. Broken Sign Extension: Zero-extends immediates instead of propagating sign.")
    print(" 3. Corrupt ALUSrc: Forces ALUSrc=0 (ALU always receives rs2 instead of immediate).")
    print(" 4. Inverted Branch Condition: Flips branch condition logic (e.g. BEQ takes branch when NOT equal).")

    choice = input("\nEnter bug number (1-4): ").strip()
    if choice == '1':
        sim.bugs.broken_x0 = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Register x0 is now writable!")
    elif choice == '2':
        sim.bugs.no_sign_extend = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Immediate sign extension disabled!")
    elif choice == '3':
        sim.bugs.corrupt_alusrc = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: ALUSrc stuck at 0 (rs2)!")
    elif choice == '4':
        sim.bugs.invert_branch = True
        print(f"\n{C_RED}[BUG INJECTED]{C_RESET}: Branch evaluation inverted!")

    print("\nStarting execution with fault active. Watch for crashes, wrong values, or infinite loops!\n")
    run_step_mode(sim)

# Built-in Default Test Program:
# Computes Fibonacci(7) = 13 and prints 'O', 'K', '\n' via MMIO
SAMPLE_PROGRAM = [
    0x00000293,  # addi t0, zero, 0      (fib0 = 0)
    0x00100313,  # addi t1, zero, 1      (fib1 = 1)
    0x00700393,  # addi t2, zero, 7      (count = 7)
    0x00000413,  # addi s0, zero, 0      (i = 0)
    # loop:
    0x00628863,  # beq s0, t2, end       (if i == 7 goto end)
    0x00628833,  # add a6, t0, t1        (next = t0 + t1)
    0x00030293,  # addi t0, t1, 0        (t0 = t1)
    0x00080313,  # addi t1, a6, 0        (t1 = next)
    0x00140413,  # addi s0, s0, 1        (i++)
    0xFE000EE3,  # beq zero, zero, loop  (unconditional jump back to loop)
    # end:
    0x04F00893,  # addi a7, zero, 79     ('O')
    0x10000937,  # lui s2, 0x10000       (MMIO UART at 0x10000000)
    0x01190023,  # sb a7, 0(s2)          (write 'O')
    0x04B00893,  # addi a7, zero, 75     ('K')
    0x01190023,  # sb a7, 0(s2)          (write 'K')
    0x00A00893,  # addi a7, zero, 10     ('\n')
    0x01190023,  # sb a7, 0(s2)          (write '\n')
    0x00000073   # ecall (halt)
]

def main():
    sim = RV32ISimulator()

    # Load binary file if provided, otherwise sample fibonacci
    if len(sys.argv) > 2 and os.path.exists(sys.argv[2]):
        with open(sys.argv[2], "rb") as f:
            code = f.read()
    else:
        code = b"".join(inst.to_bytes(4, 'little') for inst in SAMPLE_PROGRAM)

    sim.load_program(code)

    mode = sys.argv[1] if len(sys.argv) > 1 else "--step"

    if mode == "--predict":
        run_predict_quiz(sim)
    elif mode == "--bug":
        run_bug_injection_lab(sim)
    else:
        run_step_mode(sim)

if __name__ == "__main__":
    main()
