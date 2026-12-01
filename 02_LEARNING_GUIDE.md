# A Tiny RISC-V CPU Simulator: From First Principles to Implementation

---

## 1. Introduction: What is a CPU Fundamentally?

At its core, a Central Processing Unit (CPU) is a deterministic state machine synchronized to a clock. On every clock tick, it performs a structured sequence of operations:
1. It reads an instruction from memory at the address stored in the **Program Counter (PC)**.
2. It breaks the 32-bit binary instruction into control wires and register addresses (**Decode**).
3. It performs arithmetic, logic, or address calculations (**Execute**).
4. If the instruction is a Load or Store, it accesses data memory (**Memory**).
5. It writes the result back into the register file or updates the PC (**Write-Back**).

### Why RISC-V (RV32I)?
Unlike x86 (variable instruction lengths from 1 to 15 bytes, complex addressing modes) or older ARM architectures (conditional execution flags on every instruction), **RISC-V** was designed from scratch in 2010 with modular simplicity and orthogonality:
- **Fixed 32-bit instruction width**: Every instruction is exactly 4 bytes.
- **Load-Store Architecture**: Arithmetic instructions only operate on registers, never directly on memory.
- **Orthogonal Registers**: 32 general-purpose 32-bit registers ($x0$ through $x31$).
- **$x0$ is Hardwired to Zero**: Any read from $x0$ always produces `0x00000000`; any write to $x0$ is silently discarded. This eliminates the need for separate instructions like `NOP` (which is just `addi x0, x0, 0`), `NEG` (`sub rd, x0, rs2`), or `MOV` (`addi rd, rs1, 0`).

---

## 2. The Register File & Architectural State

The state of a minimal RV32I CPU consists of:
1. **PC (Program Counter)**: 32-bit address of the currently executing instruction.
2. **Registers $x0$–$x31$**: 32 registers, each 32 bits wide.

### Register Conventions (ABI Names)
| Register | ABI Name | Description | Preserved across calls? |
|---|---|---|:---:|
| `x0` | `zero` | Hardwired constant 0 | — |
| `x1` | `ra` | Return Address (saved by `jal`/`jalr`) | No |
| `x2` | `sp` | Stack Pointer | Yes |
| `x3` | `gp` | Global Pointer | — |
| `x4` | `tp` | Thread Pointer | — |
| `x5`–`x7` | `t0`–`t2` | Temporary registers | No |
| `x8` | `s0` / `fp` | Saved Register / Frame Pointer | Yes |
| `x9` | `s1` | Saved Register | Yes |
| `x10`–`x11` | `a0`–`a1` | Function Arguments / Return Values | No |
| `x12`–`x17` | `a2`–`a7` | Function Arguments | No |
| `x18`–`x27` | `s2`–`s11` | Saved Registers | Yes |
| `x28`–`x31` | `t3`–`t6` | Temporary registers | No |

---

## 3. Instruction Formats: Why the Bits Are Scrambled

RISC-V has only 6 basic instruction formats:

```
          31          25 24      20 19      15 14  12 11       7 6            0
         +--------------+----------+----------+------+----------+--------------+
R-Type   |    funct7    |   rs2    |   rs1    |funct3|    rd    |    opcode    |
         +--------------+----------+----------+------+----------+--------------+
I-Type   |          imm[11:0]      |   rs1    |funct3|    rd    |    opcode    |
         +--------------+----------+----------+------+----------+--------------+
S-Type   |  imm[11:5]   |   rs2    |   rs1    |funct3| imm[4:0] |    opcode    |
         +--------------+----------+----------+------+----------+--------------+
B-Type   |imm[12|10:5]  |   rs2    |   rs1    |funct3|imm[4:1|11|    opcode    |
         +--------------+----------+----------+------+----------+--------------+
U-Type   |                    imm[31:12]             |    rd    |    opcode    |
         +-------------------------------------------+----------+--------------+
J-Type   |          imm[20|10:1|11|19:12]            |    rd    |    opcode    |
         +-------------------------------------------+----------+--------------+
```

### The Design Genius: Fixed Register Locations
Notice that across ALL formats:
- `opcode` is always bits `[6:0]`.
- `rd` (destination register) is always bits `[11:7]` (when present).
- `funct3` is always bits `[14:12]`.
- `rs1` (first source register) is always bits `[19:15]`.
- `rs2` (second source register) is always bits `[24:20]`.

In hardware, the CPU can read `rs1` and `rs2` from the register file immediately before even knowing what type of instruction it is!

### Immediate Bit De-scrambling
The immediate bits are shuffled in S, B, and J types so that the sign bit is **always at bit 31**. This means the hardware sign-extension logic only needs to look at bit 31.

Here is the exact bit reconstruction for each format:

#### 1. I-Type Immediate (12 bits signed)
Used by `addi`, `andi`, `ori`, `slli`, `lw`, `jalr`:
$$\text{imm} = \text{sign\_extend}(inst[31:20])$$

#### 2. S-Type Immediate (12 bits signed, store format)
Used by `sw`, `sh`, `sb`:
$$\text{imm} = \text{sign\_extend}((inst[31:25] \ll 5) \mid inst[11:7])$$

#### 3. B-Type Immediate (13 bits signed, branch format, multiple of 2)
Used by `beq`, `bne`, `blt`, `bge`, `bltu`, `bgeu`:
$$\text{imm} = \text{sign\_extend}((inst[31] \ll 12) \mid (inst[7] \ll 11) \mid (inst[30:25] \ll 5) \mid (inst[11:8] \ll 1))$$
*(Note: Bit 0 is implicitly 0 because instructions are halfword/word aligned).*

#### 4. U-Type Immediate (20 bits upper, shifted left by 12)
Used by `lui`, `auipc`:
$$\text{imm} = inst[31:12] \ll 12$$

#### 5. J-Type Immediate (21 bits signed, jump format, multiple of 2)
Used by `jal`:
$$\text{imm} = \text{sign\_extend}((inst[31] \ll 20) \mid (inst[19:12] \ll 12) \mid (inst[20] \ll 11) \mid (inst[30:21] \ll 1))$$

---

## 4. The 5-Stage Datapath & Control Unit

```
  +---------+      +----------+      +---------+      +----------+      +------------+
  |  FETCH  | ---> |  DECODE  | ---> | EXECUTE | ---> |  MEMORY  | ---> | WRITE-BACK |
  | read PC |      | unpack   |      | ALU op  |      | read/wrt |      | regs[rd] = |
  | & inst  |      | & sign-x |      | branch? |      | RAM/MMIO |      | result     |
  +---------+      +----------+      +---------+      +----------+      +------------+
```

### Control Signals Matrix
The Control Unit is combinational logic that inspects `opcode` and emits these binary control signals:

| Instruction Class | `opcode` | RegWrite | ALUSrc | ALUOp | MemRead | MemWrite | MemToReg | Branch | Jump |
|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| **R-Type** (`add`, `sub`, etc.) | `0110011` | 1 | 0 (rs2) | R-Type | 0 | 0 | 0 (ALU) | 0 | 0 |
| **I-Type ALU** (`addi`, etc.) | `0010011` | 1 | 1 (imm) | I-Type | 0 | 0 | 0 (ALU) | 0 | 0 |
| **Load** (`lw`, `lb`, etc.) | `0000011` | 1 | 1 (imm) | ADD | 1 | 0 | 1 (Mem) | 0 | 0 |
| **Store** (`sw`, `sb`, etc.) | `0100011` | 0 | 1 (imm) | ADD | 0 | 1 | X | 0 | 0 |
| **Branch** (`beq`, `bne`, etc.) | `1100011` | 0 | 0 (rs2) | Branch | 0 | 0 | X | 1 | 0 |
| **JAL** | `1101111` | 1 | X | PC+4 | 0 | 0 | 2 (PC+4) | 0 | 1 |
| **JALR** | `1100111` | 1 | 1 (imm) | ADD | 0 | 0 | 2 (PC+4) | 0 | 1 |
| **LUI** | `0110111` | 1 | 1 (imm) | LUI | 0 | 0 | 0 (ALU) | 0 | 0 |
| **AUIPC** | `0010111` | 1 | 1 (imm) | AUIPC | 0 | 0 | 0 (ALU) | 0 | 0 |

---

## 5. Microarchitecture Step-by-Step

### Stage 1: Instruction Fetch (IF)
```c
uint32_t instruction = bus_read32(cpu->bus, cpu->pc);
uint32_t next_pc = cpu->pc + 4;
```

### Stage 2: Instruction Decode (ID)
```c
uint32_t opcode = instruction & 0x7F;
uint32_t rd     = (instruction >> 7) & 0x1F;
uint32_t funct3 = (instruction >> 12) & 0x07;
uint32_t rs1    = (instruction >> 15) & 0x1F;
uint32_t rs2    = (instruction >> 20) & 0x1F;
uint32_t funct7 = (instruction >> 25) & 0x7F;

uint32_t rdata1 = cpu->regs[rs1];
uint32_t rdata2 = cpu->regs[rs2];
int32_t  imm    = decode_immediate(instruction, opcode);
```

### Stage 3: Execute (EX)
The ALU takes operand A (always `rdata1` or `PC`) and operand B (`rdata2` or `imm`).
```c
uint32_t alu_b = (ctrl.alusrc == 1) ? (uint32_t)imm : rdata2;
uint32_t alu_out = execute_alu(rdata1, alu_b, funct3, funct7, ctrl.alu_op);
```

Branch logic compares `rdata1` and `rdata2`:
```c
bool take_branch = false;
if (ctrl.branch) {
    switch (funct3) {
        case 0x0: take_branch = (rdata1 == rdata2); break;                 // BEQ
        case 0x1: take_branch = (rdata1 != rdata2); break;                 // BNE
        case 0x4: take_branch = ((int32_t)rdata1 < (int32_t)rdata2); break;// BLT (signed)
        case 0x5: take_branch = ((int32_t)rdata1 >= (int32_t)rdata2); break;// BGE (signed)
        case 0x6: take_branch = (rdata1 < rdata2); break;                  // BLTU (unsigned)
        case 0x7: take_branch = (rdata1 >= rdata2); break;                 // BGEU (unsigned)
    }
}
```

Target Calculation:
- For Branches: `next_pc = cpu->pc + imm`
- For JAL: `next_pc = cpu->pc + imm`
- For JALR: `next_pc = (rdata1 + imm) & ~1` (bit 0 is forced to 0!)

### Stage 4: Memory Access (MEM)
```c
uint32_t mem_rdata = 0;
if (ctrl.mem_read) {
    mem_rdata = bus_read(cpu->bus, alu_out, funct3); // LB, LH, LW, LBU, LHU
}
if (ctrl.mem_write) {
    bus_write(cpu->bus, alu_out, rdata2, funct3);    // SB, SH, SW
}
```

### Stage 5: Write-Back (WB)
```c
if (ctrl.reg_write && rd != 0) {
    if (ctrl.mem_to_reg == 0) {
        cpu->regs[rd] = alu_out;
    } else if (ctrl.mem_to_reg == 1) {
        cpu->regs[rd] = mem_rdata;
    } else if (ctrl.mem_to_reg == 2) {
        cpu->regs[rd] = cpu->pc + 4; // return address for JAL / JALR
    }
}
cpu->pc = next_pc;
```

---

## 6. Common Pitfalls & How They Look When They Happen

### Pitfall 1: Failing to Sign-Extend Immediates
- **The Bug**: Extracting a 12-bit immediate with `(inst >> 20) & 0xFFF` without sign-extending to 32 bits.
- **Symptom**: `addi x1, x0, -1` should put `0xFFFFFFFF` into `x1`. Instead, it puts `0x00000FFF` (+4095).
- **How to fix**:
  ```c
  int32_t imm12 = (int32_t)instruction >> 20; // Arithmetic shift propagates sign!
  ```

### Pitfall 2: Forgetting That $x0$ is Hardwired to Zero
- **The Bug**: Executing `addi x0, x0, 1` updates `cpu->regs[0]` to 1.
- **Symptom**: Subsequent instructions that rely on $x0$ being 0 (e.g. `mov a0, a1` compiled as `add a0, a1, x0`) add 1 to every value. Loops never terminate or count off by one.
- **How to fix**:
  ```c
  if (rd != 0) { cpu->regs[rd] = value; }
  // OR hard-enforce: cpu->regs[0] = 0; after every cycle!
  ```

### Pitfall 3: Arithmetic (`SRA`) vs Logical (`SRL`) Shift Right
- **The Bug**: Treating `SRA` and `SRL` identically using C unsigned `>>`.
- **Symptom**: If `x1 = 0x80000000` (-2147483648), `sra x2, x1, 1` should result in `0xC0000000`. If you use unsigned shift, it becomes `0x40000000` (positive).
- **How to fix**:
  ```c
  // SRL:
  uint32_t srl_res = (uint32_t)rdata1 >> shamt;
  // SRA:
  int32_t sra_res = (int32_t)rdata1 >> shamt;
  ```

### Pitfall 4: Branch Offset Misalignment
- **The Bug**: Branch immediate `imm` is byte-relative, but bit 0 is omitted in machine code.
- **Symptom**: Jumping to odd addresses causing instruction misalignment traps, or jumping to half the expected distance.
- **How to check**: The decoded branch immediate must always be an **even integer** (multiple of 2).

### Pitfall 5: JALR Bit 0 Masking
- **The Bug**: Setting `PC = rs1 + imm` without clearing bit 0.
- **Symptom**: Specification explicitly demands that the least significant bit of the target address MUST be cleared: `(rs1 + imm) & ~1`. Failing to do so breaks C function returns from functions whose pointers had odd bits set.

---

## 7. Systematic Debugging Guide

| Symptom | Likely Cause | How to Check / Verify |
|---|---|---|
| Infinite loop in `for(int i=0; i<N; i++)` | Condition evaluation broken; Signed vs Unsigned branch mixup (`BLT` vs `BLTU`). | Print `rdata1`, `rdata2`, and whether `(int32_t)rdata1 < (int32_t)rdata2`. Check if loop counter signedness matches. |
| Negative numbers become huge positive integers | Immediate sign-extension failure in `addi` or `lw`. | Print decoded `imm` as both hex `%08X` and signed decimal `%d`. Verify bit 31 of negative immediates is 1. |
| Return from function jumps to random garbage | Return address register `ra` (x1) overwritten or `jal`/`jalr` wrote `PC` instead of `PC + 4`. | Check Write-Back stage on `jal`: does `regs[rd]` equal `old_pc + 4`? |
| Memory store corrupts adjacent variables | Endianness error or incorrect mask on `SB` / `SH`. | Inspect hex dump of memory before and after `SB`/`SH`. Check that only 1 or 2 bytes changed. |
| CPU crashes after 1 instruction | PC incrementing by 1 instead of 4 (`PC += 4`). | Check that next sequential instruction is at `PC + 4`. |

---

## 8. Architectural Glossary

- **ALU (Arithmetic Logic Unit)**: Combinational block that computes arithmetic (`+`, `-`) and logical (`&`, `|`, `^`, `<<`, `>>`) operations.
- **Bus**: Interconnect wires connecting the CPU to RAM, ROM, and memory-mapped peripherals.
- **Control Hazard**: When the CPU does not know which instruction to fetch next because a branch decision has not yet been resolved.
- **Data Hazard**: When an instruction depends on the result of a previous instruction that has not yet written back to the register file.
- **Datapath**: Hardware elements that carry, process, and store data (registers, ALU, buses, multiplexers).
- **Immediate**: A constant numerical value embedded directly inside the 32-bit instruction word.
- **ISA (Instruction Set Architecture)**: The software/hardware interface specification (e.g. RISC-V RV32I).
- **MMIO (Memory-Mapped Input/Output)**: Using standard memory read/write instructions to communicate with hardware peripherals at reserved memory addresses.
- **Sign Extension**: Preserving the sign of a smaller two's complement integer when expanding it to 32 bits by replicating its most significant bit across all higher bit positions.
- **x0**: The constant zero register in RISC-V.
