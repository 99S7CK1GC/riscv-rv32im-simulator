# RISC-V RV32I Architecture — Self-Test & Challenge Suite

Test your comprehension of CPU datapath, instruction decoding, and control signals. Attempt all questions and debugging challenges before consulting the Answer Key at the end.

---

## Part 1: Conceptual & Microarchitectural Questions

### Question 1: The Role of x0
Why does RISC-V mandate that register `x0` is hardwired to zero rather than having dedicated instructions for `nop`, `mov`, and `neg`?
- **A)** To save 32 bits of physical SRAM.
- **B)** To simplify the ISA by reducing opcode count and using existing instructions as pseudo-instructions.
- **C)** To prevent division-by-zero hardware traps.
- **D)** Because zero is the default initial state of flip-flops upon power-up.

---

### Question 2: Immediate Bit Scrambling
In B-Type and S-Type formats, immediate bits are divided across non-contiguous fields (e.g. `imm[11:5]` and `imm[4:0]`). What architectural advantage does this design achieve in hardware?
- **A)** It maximizes the range of negative numbers.
- **B)** It preserves the bit positions of `rs1` and `rs2` across all instruction formats.
- **C)** It reduces propagation delay in the ALU adder.
- **D)** It forces little-endian memory alignment.

---

### Question 3: Branch Target Calculation
Consider the branch instruction: `beq x1, x2, offset`.
If `PC = 0x00001000` and the 12-bit branch offset field decoded from the instruction is `0x020` (32 decimal), what will be the next PC if the branch is taken?
- **A)** `0x00001020`
- **B)** `0x00001040`
- **C)** `0x00001080`
- **D)** `0x00001024`

---

### Question 4: Logical vs. Arithmetic Right Shift
Suppose register `x5` contains `0xF0000000` (-268,435,456). What are the respective results in hex of:
1. `srai x6, x5, 4`
2. `srli x7, x5, 4`

---

### Question 5: JALR Specification Detail
The RISC-V unprivileged specification states:
$$\text{target\_pc} = (\text{register}[rs1] + \text{sign\_extend}(imm)) \ \& \ \sim 1$$
Why is the least significant bit (`& ~1`) explicitly masked to zero?

---

## Part 2: Decode By Hand

For each 32-bit machine word below:
1. Determine the **Instruction Format** (R, I, S, B, U, J).
2. Extract the **fields**: `opcode`, `rd`, `funct3`, `rs1`, `rs2`, `imm`.
3. Write the exact **Assembly Instruction** (with ABI register names).

### Challenge 2.1: `0x00A00893`
- Opcode (bits 6:0): `0x_______`
- Destination register `rd` (bits 11:7): `x____` (`_____`)
- funct3 (bits 14:12): `0x___`
- Source register `rs1` (bits 19:15): `x____` (`_____`)
- Immediate (bits 31:20): `_______`
- **Assembly Instruction:** `______________________`

### Challenge 2.2: `0x00528863`
- Opcode (bits 6:0): `0x_______`
- Format: `__________`
- `rs1` and `rs2`: `_______`, `_______`
- funct3: `0x___`
- Calculated immediate offset: `_______`
- **Assembly Instruction:** `______________________`

---

## Part 3: "Break It on Purpose" — Find the C Bug

Each code snippet below contains a single critical bug that subtly breaks the CPU. Identify the bug, describe its symptom, and provide the fix.

### Bug 3.1: The Silent Register Drift
```c
// In execute_writeback(CPU *cpu, Instruction *inst, uint32_t val)
void execute_writeback(CPU *cpu, uint32_t rd, uint32_t val) {
    cpu->regs[rd] = val;
}
```
- **Symptom:** After running complex code, loops fail to terminate and basic math drifts upward.
- **Why it happens:**
- **How to fix:**

---

### Bug 3.2: The Positive Immediate Catastrophe
```c
// Decoding 12-bit I-type immediate from 32-bit instruction
int32_t decode_i_immediate(uint32_t inst) {
    uint32_t raw_imm = (inst >> 20) & 0xFFF;
    return (int32_t)raw_imm;
}
```
- **Symptom:** `addi a0, zero, -1` places `4095` (`0x00000FFF`) in `a0` instead of `-1` (`0xFFFFFFFF`).
- **Why it happens:**
- **How to fix:**

---

### Bug 3.3: The Return Address Trap
```c
// Implementing JAL (Jump and Link)
void execute_jal(CPU *cpu, uint32_t rd, int32_t imm) {
    cpu->regs[rd] = cpu->pc; // Save return address
    cpu->pc = cpu->pc + imm;
}
```
- **Symptom:** Function returns jump right back into the `jal` call instead of the instruction after it, creating an infinite call loop!
- **Why it happens:**
- **How to fix:**

---

# Answer Key & Solutions

### Part 1 Solutions
1. **B**: In RISC-V, having `x0` always zero allows `nop` to be `addi x0, x0, 0`, `mov rd, rs` to be `addi rd, rs, 0`, and `neg rd, rs` to be `sub rd, x0, rs`. No special hardware instructions are required.
2. **B**: Fixed register positions allow the hardware decoder to read `rs1` and `rs2` from the register file during clock cycle phase 1, concurrently with opcode decoding.
3. **B (`0x00001040`)**: The branch immediate represents a halfword-aligned offset (multiplied by 2, or shifted left by 1). `offset = 0x020 << 1 = 0x040`. Thus `0x00001000 + 0x040 = 0x00001040`.
4. 
   - `srai x6, x5, 4`: Arithmetic shift preserves the sign bit (1). Result: `0xFF000000`.
   - `srli x7, x5, 4`: Logical shift fills higher bits with zeroes. Result: `0x0F000000`.
5. RISC-V instructions must be aligned to 2 or 4 byte boundaries. The `& ~1` guarantees that the target address is at least 16-bit halfword aligned, even if the register or immediate arithmetic yielded an odd address.

### Part 2 Solutions
- **2.1 (`0x00A00893`)**:
  - `opcode`: `0x13` (`0010011` -> OP-IMM)
  - `rd`: `(0x00A00893 >> 7) & 0x1F = 17` (`a7`)
  - `funct3`: `(0x00A00893 >> 12) & 7 = 0` (`ADDI`)
  - `rs1`: `(0x00A00893 >> 15) & 0x1F = 0` (`zero`)
  - `imm`: `(int32_t)0x00A00893 >> 20 = 10`
  - **Assembly**: `addi a7, zero, 10` (loads ASCII newline `\n` into `a7`)
- **2.2 (`0x00528863`)**:
  - `opcode`: `0x63` (`1100011` -> BRANCH)
  - `Format`: B-Type
  - `funct3`: `0x0` (`BEQ`)
  - `rs1`: `x5` (`t0`), `rs2`: `x5` (`t0`)
  - `imm`: `16` (`+16` bytes forward)
  - **Assembly**: `beq t0, t0, 16` (unconditional branch forward by 16 bytes / 4 instructions)

### Part 3 Solutions
- **Bug 3.1**:
  - *Why:* Writes to register `x0` are permitted, violating the core RISC-V invariant that `x0 == 0`.
  - *Fix:* `if (rd != 0) { cpu->regs[rd] = val; }`
- **Bug 3.2**:
  - *Why:* Masking with `& 0xFFF` discards the sign bit and converts the number to positive unsigned before casting to `int32_t`.
  - *Fix:* `int32_t imm = (int32_t)inst >> 20;` (in C, right-shifting a signed 32-bit int arithmetically replicates the sign bit).
- **Bug 3.3**:
  - *Why:* The return address must point to the instruction *after* the jump (`PC + 4`), not the jump instruction itself (`PC`).
  - *Fix:* `if (rd != 0) { cpu->regs[rd] = cpu->pc + 4; }`
