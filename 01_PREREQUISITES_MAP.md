# RISC-V CPU Architecture — Prerequisites Map

This map outlines the conceptual progression needed to design, implement, and independently debug a 32-bit RISC-V (RV32I) CPU simulator. 

Based on your background in **C/C++, microcontrollers (AVR/ARM/RP2040), and embedded systems**, your existing knowledge and likely knowledge gaps are mapped below.

---

## 1. Skill Assessment & Gap Matrix

| # | Concept / Domain | Status | Notes / Key Focus Areas |
|---|---|:---:|---|
| **1.1** | **Two's Complement & Sign Extension** | ⚠️ Partial Gap | Knowing signed integers vs manually sign-extending a 12-bit or 20-bit immediate into a signed 32-bit C integer (`int32_t`). |
| **1.2** | **Bitwise Manipulation & Bit-Field Masking** |  Solid | Masking, shifting (`>>`, `<<`), bitwise `AND`, `OR`, `XOR`. (Used heavily in instruction decoding). |
| **1.3** | **Little-Endian Memory Organization** |  Solid | Slicing 32-bit words, 16-bit halfwords, and 8-bit bytes in memory byte arrays. |
| **1.4** | **CPU Datapath vs Control Unit** | ❌ **Missing Gap** | Conceptual split: **Datapath** (wires, multiplexers, ALU, registers, memory) vs **Control Unit** (combinational logic decoding opcode into control signals). |
| **1.5** | **RISC-V RV32I ISA Fundamentals** | ❌ **Missing Gap** | The 32 general-purpose registers (x0–x31), invariant that `x0 == 0`, Program Counter (PC), load-store architecture. |
| **1.6** | **Instruction Formats (R, I, S, B, U, J)** | ❌ **Missing Gap** | Why RISC-V scrambles immediate bits in S, B, and J formats (to keep register source specifiers at fixed bit positions). |
| **1.7** | **The 5-Stage Execution Cycle** | ⚠️ Partial Gap | Fetch (IF), Decode (ID), Execute (EX), Memory (MEM), Write-Back (WB) state transitions in software simulation. |
| **1.8** | **ALU & Comparison Logic** |  Solid | Signed (`SLT`, `BGE`, `BLT`) vs Unsigned (`SLTU`, `BGEU`, `BLTU`) comparisons. Arithmetic Shift Right (`SRA`) vs Logical (`SRL`). |
| **1.9** | **Branch & Jump Target Calculations** | ❌ **Missing Gap** | PC-relative offsets (multiplied by 2 / 1-bit left shift) vs Register-relative indirect jumps (`JALR` with LSB cleared). |
| **1.10** | **Memory-Mapped I/O (MMIO)** |  Solid | Intercepting load/store addresses (e.g. `0x10000000`) to interface with simulated peripherals (UART, timers). |
| **1.11** | **Control & Data Hazards (Pipelining)** | ❌ **Missing Gap** | Understanding pipeline stalls, forwarding, and branch delay slots (contrast with single-cycle/multi-cycle models). |

Legend:
-  **Solid**: Core embedded programming skill you already possess.
- ⚠️ **Partial Gap**: Familiar in high-level C, but requires specific hardware-level mental models.
- ❌ **Missing Gap**: CPU microarchitecture specific; primary focus of this project.

---

## 2. Concept Hierarchy (Basics to Advanced)

```
Level 0: Number Systems & Bit Operations
   │── Two's Complement representation
   │── Immediate Sign Extension: (imm ^ 0x800) - 0x800
   └── Little-Endian memory byte ordering
            │
            ▼
Level 1: RISC-V RV32I Architecture Fundamentals
   │── 32 Registers (x0–x31) with hardwired zero (x0 = 0)
   │── Program Counter (PC) incrementing by +4
   └── Load-Store model (only loads/stores touch RAM)
            │
            ▼
Level 2: Instruction Encoding & Decoding
   │── Fixed 32-bit instruction width
   │── 6 Base Formats: R-Type, I-Type, S-Type, B-Type, U-Type, J-Type
   └── Immediate Reconstruction (de-scrambling bit fields)
            │
            ▼
Level 3: Microarchitectural Datapath & Control
   │── The 5-stage loop: Fetch → Decode → Execute → Memory → WriteBack
   │── Control Signals: RegWrite, ALUSrc, ALUOp, Branch, MemRead, MemWrite, MemToReg
   └── Multiplexer routing in software
            │
            ▼
Level 4: Execution Engine & Memory Subsystem
   │── Complete RV32I ALU operations (10 core ops)
   │── Branch condition evaluation (Signed vs Unsigned)
   │── Byte/Halfword/Word loads and stores with sign/zero extension
   └── Bus interconnect & MMIO (UART console output)
            │
            ▼
Level 5: Verification, Debugging & Pipelining
   │── Single-step execution & state inspection
   │── Common bug patterns & fault isolation
   └── Introduction to Pipelining hazards (Data & Control)
```

---

## 3. Targeted Roadmap for This Project

1. **Master the Bit-Level Mechanics**:
   - Understand why instruction fields are placed where they are.
   - Practice unpacking immediate values using C bit shifts.
2. **Implement the Clean Bus & Memory Interface**:
   - 64KB RAM starting at `0x00000000`.
   - MMIO UART TX port at `0x10000000` (writing a byte prints to stdout).
3. **Build the Single-Cycle Core in C**:
   - Struct-based CPU model with PC, 32 registers, and memory bus pointer.
   - Exact 5-stage step function.
4. **Interactive Simulation & Debugging**:
   - Visual inspection of registers, buses, and control lines on every clock cycle.
   - Self-test exercises to cement understanding before looking at complex code.
