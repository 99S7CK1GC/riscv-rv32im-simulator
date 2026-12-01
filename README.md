# RISC-V (`RV32IM + Zicsr`) CPU Simulator, Visual CPU Lab & Learning Suite

A complete, dependency-free **RISC-V (`RV32IM + Zicsr`) simulator, two-pass assembler, `ELF32` loader, GDB-style debugger, Python educational TUI, browser-based visual 8-bit & RV32IM CPU schematic lab, and 4-part PDF curriculum** for learning computer architecture from absolute zero up to bare-metal traps and syscalls.

---

## Architecture Overview

```text
   Assembly (.s) / C -> RV32 ELF (.elf) / Raw Image (.bin, .hex)
          │
          ├──▶ tools/assembler.py (Two-Pass RV32IM + Zicsr Assembler)
          │
          ├──▶ build/riscv-sim (C11 Core Simulator + GDB-Style Debugger)
          │       ├── 1 MiB RAM + MMIO (UART TX/RX, CLINT mtime, Halt)
          │       ├── Full RV32I + RV32M + Zicsr + Traps/MRET + Syscalls
          │       └── Auto-detects .bin, .hex (@addr), and ELF32 binaries
          │
          ├──▶ interactive_sim.py (Python Terminal Educational Lab)
          │       ├── --step    : ANSI datapath, control signals & breakpoints
          │       ├── --predict : Predict-the-next-state interactive quiz
          │       └── --bug     : Hardware fault injection lab (4 CPU bugs)
          │
          └──▶ visual-cpu-lab/ (Browser SVG Hardware Visualizer)
                  ├── 8-Bit Full Educational CPU (T1..T5 micro-stepping)
                  └── RV32IM .hex Mode (compatible with tools/assembler.py)
```

---

## Quick Start

### 1. Build & Run Full Verification Suite
Requires `gcc` (C11), `python3`, and `node` (for `visual-cpu-lab` engine tests):

```bash
make test
```

`make test` compiles `./build/riscv-sim` (`-std=c11 -O2 -Wall -Wextra -Werror`), runs all **6 C unit tests** (`tests/test_cpu.c`), validates Python syntax, verifies `tests/fibonacci.s` assembles byte-for-byte identical to `tests/fibonacci.bin`, assembles and executes `test_rv32im.s`, `test_recursion.s`, and `test_strings.s`, and runs the Node.js **8-bit + RV32IM visual CPU test suite** (`tests/test_visual_cpu.mjs`).

### 2. Assemble & Execute Your Own Program
```bash
python3 tools/assembler.py tests/test_strings.s build/test_strings.bin build/test_strings.hex
./build/riscv-sim -t -r -s build/test_strings.bin
```

---

## Components in Detail

### 1. C11 Core Simulator (`build/riscv-sim`)
Implemented across `include/{bus,cpu,elf_loader,instruction}.h` and `src/{bus,cpu,elf_loader,instruction,main}.c`.

- **ISA Coverage:**
  - **RV32I Base Integer:** All R, I, S, B, U, J instructions (`add`, `sub`, `sll`, `slt`, `sltu`, `xor`, `srl`, `sra`, `or`, `and`, `addi`, `slti`, `sltiu`, `xori`, `ori`, `andi`, `slli`, `srli`, `srai`, `lb`, `lh`, `lw`, `lbu`, `lhu`, `sb`, `sh`, `sw`, `beq`, `bne`, `blt`, `bge`, `bltu`, `bgeu`, `lui`, `auipc`, `jal`, `jalr`, `fence`, `fence.i`).
  - **RV32M Multiply/Divide:** `mul`, `mulh`, `mulhsu`, `mulhu`, `div`, `divu`, `rem`, `remu` — including spec-compliant divide-by-zero (`-1` / dividend) and `INT32_MIN / -1` handling.
  - **Zicsr & System:** `csrrw`, `csrrs`, `csrrc`, `csrrwi`, `csrrsi`, `csrrci`, `ecall`, `ebreak`, `mret`, `wfi`.
  - **Implemented CSRs:** `mstatus` (`0x300`), `misa` (`0x301` = `0x40001100`), `mtvec` (`0x305`), `mscratch` (`0x340`), `mepc` (`0x341`), `mcause` (`0x342`), `mtval` (`0x343`), `mhartid` (`0xF14`), and 64-bit `cycle`/`time`/`instret` counters (`0xB00`/`0xC00` + `*H`).
- **Loaders:** Auto-detects raw `.bin`, `.hex` (little-endian 32-bit hex words + `@addr` directives), and little-endian `RV32` `ELF32` binaries (`--bin`, `--hex`, `--elf` overrides available).

#### CLI Flags
| Flag | Description |
| :--- | :--- |
| `-t`, `--trace` | Print cycle-by-cycle `PC`, raw word, disassembly, register write-back, and branches |
| `-d`, `--debug` | Launch the interactive GDB-style debugger REPL |
| `-r`, `--dump-regs` | Dump all 32 registers (`x0`–`x31`) on exit |
| `-s`, `--stats` | Print cycles, retired instructions, CPI, branch rate, memory ops, RV32M ops, and traps |
| `-m <N>`, `--max-cycles <N>` | Stop after `N` cycles (`0` = unlimited) |
| `-l <hex>`, `--load-addr <hex>` | Override base load address for `.bin`/`.hex` (default: `0x0`) |
| `--strict-align` | Trap (`CAUSE_LOAD_MISALIGNED` / `CAUSE_STORE_MISALIGNED`) on unaligned 16/32-bit accesses |

#### Interactive Debugger Commands (`./build/riscv-sim --debug <prog>`)
| Command | Action |
| :--- | :--- |
| `s` / `step [N]` | Step 1 instruction (or `N` instructions) |
| `c` / `continue` | Run until breakpoint, `ebreak`, or halt |
| `b <hex>` / `del <hex>` / `bl` | Set, remove, or list breakpoints (up to 64) |
| `r` / `regs` | Dump `PC`, cycle count, exit code, and `x0`–`x31` |
| `csr` | Dump machine CSRs (`mstatus`, `mtvec`, `mepc`, `mcause`, `cycle`, etc.) |
| `stats` | Print live execution counters and CPI |
| `x <hex> [bytes]` | Examine RAM in hex + ASCII (default 64 bytes) |
| `dis [hex] [count]` | Disassemble instructions from address (default `PC`, 8 instructions) |
| `reset` / `h` / `q` | Reset CPU to entry PC / help / quit |

---

### 2. Memory Map, MMIO & Syscall ABI

#### Memory & MMIO Map
| Address Range | Resource | Behavior |
| :--- | :--- | :--- |
| `0x00000000 – 0x000FFFFF` | Main RAM (`1 MiB`) | Instruction & data memory; `sp` (`x2`) initializes to `0x00100000` |
| `0x0200BFF8` / `0x0200BFFC` | CLINT `mtime` | Read-only low/high 32 bits of cycle timer |
| `0x10000000` | `UART_TX_ADDR` | Write (`sb`/`sh`/`sw`) emits character to UART stdout / capture buffer |
| `0x10000004` | `UART_RX_ADDR` | Read returns next queued input byte (`-1` if empty) |
| `0x10000008` | `SIM_HALT_ADDR` | Write sets exit code and halts simulation |
| `0x1000000C` | `UART_STATUS_ADDR` | Bit 0 = RX ready, Bit 1 = TX ready |

#### `ecall` Behavior
- When **`mtvec != 0`**: `ecall` traps synchronously to machine mode (`mepc = PC`, `mcause = 11`, jumps to `mtvec`), returning via `mret`.
- When **`mtvec == 0`** (default): handles ABI syscalls via `a7`:

| `a7` | Syscall | Arguments / Behavior |
| :--- | :--- | :--- |
| `1` | `print_int` | Prints signed 32-bit integer in `a0` |
| `4` | `print_string` | Prints NUL-terminated string starting at RAM address `a0` |
| `11` | `print_char` | Prints low 8 bits of `a0` as ASCII |
| `64` | Linux `write` | `write(fd=a0, buf=a1, len=a2)` for `fd` 1/2; returns bytes written in `a0` |
| `10` / `93` / `0` | Exit / Halt | Halts simulation (`a7=93` uses `(int32_t)a0` as process exit code) |

---

### 3. Two-Pass Assembler (`tools/assembler.py`)
Standalone zero-dependency Python assembler supporting:
- **Instructions:** All `RV32I`, `RV32M`, and `Zicsr` (`csrr`, `csrw`, `csrs`, `csrc`, `csrrw/s/c`, `csrrwi/si/ci`, `mret`, `wfi`, `fence`, `fence.i`).
- **Pseudo-instructions:** `nop`, `mv`, `not`, `neg`, `seqz`, `snez`, `sltz`, `sgtz`, `beqz`, `bnez`, `blez`, `bgez`, `bltz`, `bgtz`, `bgt`, `ble`, `bgtu`, `bleu`, `j`, `jr`, `ret`, `call`, `li` (12-bit or 32-bit `lui + addi` with bit-11 carry), `la` (`auipc + addi`).
- **Sections & Directives:** `.text`, `.data`, `.rodata`, `.bss`, `.word`, `.half`, `.byte`, `.asciz`, `.string`, `.ascii` (with escape sequences), `.space`, `.zero`, `.align`, `.p2align`, `.balign`, `.org`, `.equ`, `.set`, `.globl`.

```bash
python3 tools/assembler.py <input.s> [output.bin] [output.hex]
```

---

### 4. Interactive Visual CPU Lab (`visual-cpu-lab/`)
A zero-dependency browser application (`HTML5 + SVG + Vanilla ES Modules`) that animates internal CPU wires, multiplexers, control signals, bit-level ALU inputs/outputs, registers, and RAM across all 5 micro-steps (**`T1 FETCH` → `T2 DECODE` → `T3 EXECUTE` → `T4 MEMORY` → `T5 WRITEBACK`**).

- **8-Bit Full Educational CPU (`visual-cpu-lab/cpu8.js`):** Built-in assembler, `R0` (`0`) + `R1`–`R6` + `SP`, `Z/C/N/V` flags, `CALL`/`RET` stack pointer animation, `0xF0` LED + `0xF1` UART output, and presets (*Count & LED*, *8-Bit Fibonacci*, *Stack CALL/RET*).
- **RISC-V RV32IM Mode (`visual-cpu-lab/rv32.js`):** Paste or load any `.hex` file generated by `tools/assembler.py` (including `tests/fibonacci.hex` and `build/test_rv32im.hex`) and micro-step through the 32-bit datapath.

```bash
cd visual-cpu-lab
python3 -m http.server 8080
# Open http://localhost:8080
```

See [visual-cpu-lab/README.md](visual-cpu-lab/README.md) for ISA details.

---

### 5. Python Terminal Educational Lab (`interactive_sim.py`)
```bash
python3 interactive_sim.py --step build/test_rv32im.bin     # Datapath & control-signal TUI (ENTER, c, r, b, bl, del, x, q)
python3 interactive_sim.py --predict tests/fibonacci.bin    # Predict-the-next-state quiz
python3 interactive_sim.py --bug tests/fibonacci.bin        # Inject hardware faults (writable x0, broken sext, corrupt ALUSrc, inverted branch)
```

---

### 6. RISC-V From Absolute Zero — PDF Study Guides (`docs/guides/`)
Compiled with Tectonic LaTeX (`docs/guides/*.tex` + `riscv_guide.sty`) with verified simulator labs, exercises, and worked solutions:

| Guide | Topic | Key Simulator Labs |
| :--- | :--- | :--- |
| [01_RISCV_From_Zero_Foundations.pdf](docs/guides/01_RISCV_From_Zero_Foundations.pdf) | Binary, hex, two's complement, little-endian, `x0`–`x31` | `--trace`, writing `lab1.s`, `--predict` quiz |
| [02_RISCV_Arithmetic_Logic_Control_Flow.pdf](docs/guides/02_RISCV_Arithmetic_Logic_Control_Flow.pdf) | Signed vs. unsigned, `lui`/`li`, `RV32M`, branches & loops | `test_rv32im.s`, `--bug` fault injection lab |
| [03_RISCV_Memory_Stack_Functions.pdf](docs/guides/03_RISCV_Memory_Stack_Functions.pdf) | `lb`/`lh`/`lw`/`sb`/`sh`/`sw`, `.data`, `sp` stack, recursion | `--debug` breakpoints & `x` RAM dumps on `fib(10)` |
| [04_RISCV_MMIO_Syscalls_CSRs_Traps.pdf](docs/guides/04_RISCV_MMIO_Syscalls_CSRs_Traps.pdf) | UART/CLINT MMIO, `ecall` syscalls, `Zicsr`, traps, `ELF32` + Cheat Sheet | Writing a `mtvec`/`mepc`/`mret` trap handler & cycle profiling |

Microarchitecture reference docs are also included at root: [01_PREREQUISITES_MAP.md](01_PREREQUISITES_MAP.md), [02_LEARNING_GUIDE.md](02_LEARNING_GUIDE.md), [04_SELF_TEST.md](04_SELF_TEST.md), [doc_guide.html](doc_guide.html), and [RISC_V_CPU_Simulator_Guide.pdf](RISC_V_CPU_Simulator_Guide.pdf).

---

## Repository Structure

```text
.
├── Makefile                    # Builds build/riscv-sim and runs full C + Python + JS test suite
├── include/                    # C headers: bus.h, cpu.h, elf_loader.h, instruction.h
├── src/                        # C11 implementation: bus.c, cpu.c, elf_loader.c, instruction.c, main.c
├── tools/assembler.py          # Two-pass RV32IM + Zicsr assembler (.bin / .hex)
├── interactive_sim.py          # Terminal educational visualizer, quiz, and bug-injection lab
├── visual-cpu-lab/             # Interactive browser SVG 8-bit + RV32IM CPU datapath visualizer
├── docs/guides/                # LaTeX sources & compiled PDFs: RISC-V From Absolute Zero (Parts 1-4)
└── tests/                      # C unit tests (test_cpu.c), JS tests (test_visual_cpu.mjs), & .s programs
```
