# Tiny RISC-V (RV32IM + Zicsr) CPU Simulator

A clean, dependency-free C11 + Python RISC-V simulator, assembler, ELF32 loader, and interactive debugger.

## Features
- **ISA:** Full `RV32I` + `RV32M` (`mul`, `mulh`, `mulhsu`, `mulhu`, `div`, `divu`, `rem`, `remu` with spec edge cases) + `Zicsr` (`csrrw/s/c`, `csrrwi/si/ci`, `mret`, `ecall`, `ebreak`, `fence`).
- **Memory & MMIO (`1 MiB` RAM):**
  - `0x00000000 – 0x000FFFFF`: RAM (default `sp = 0x00100000`)
  - `0x10000000`: UART TX (byte/half/word writes)
  - `0x10000004` / `0x1000000C`: UART RX & status
  - `0x10000008`: Simulation halt + exit code
  - `0x0200BFF8` / `0x0200BFF8+4`: CLINT `mtime` 64-bit cycle counter
- **Loaders:** Auto-detects raw `.bin`, `.hex` word images, and little-endian `RV32` `ELF32` binaries.
- **Interactive Debugger (`./build/riscv-sim --debug`):** Step (`s`), continue (`c`), breakpoints (`b`, `del`, `bl`), memory hex dump (`x`), disassembler (`dis`), register/CSR/stats inspection (`r`, `csr`, `stats`).
- **Two-Pass Assembler ([tools/assembler.py](tools/assembler.py)):** Sections (`.text`, `.data`, `.rodata`, `.bss`), directives (`.word`, `.half`, `.byte`, `.asciz`, `.string`, `.ascii`, `.space`, `.align`, `.org`, `.equ`), `RV32IM` + `Zicsr`, and pseudo-instructions (`li`, `la`, `call`, `ret`, `mv`, `beqz`, etc.).
- **Interactive Lab ([interactive_sim.py](interactive_sim.py)):** Step visualizer with datapath buses, breakpoints, predict-the-next-state quiz (`--predict`), and hardware bug injection lab (`--bug`).
- **Visual 8-Bit & RV32IM CPU Lab ([visual-cpu-lab/](visual-cpu-lab/README.md)):** Browser-based SVG schematic animating `PC`, `IR`, Control Unit, Register File, `ALUSrc` MUX, ALU bits/flags (`Z/C/N/V`), RAM, and MMIO across `T1 FETCH` → `T5 WRITEBACK`.
- **RISC-V From Absolute Zero PDFs ([docs/guides/](docs/guides/)):** 4 progressive LaTeX-compiled study guides (`01` Foundations, `02` Arithmetic/RV32M/Branches, `03` Memory/Stack/Functions, `04` MMIO/Syscalls/CSRs/Traps + Cheat Sheet) using this simulator as the hands-on lab.

## Build & Run

```bash
make test
./build/riscv-sim --trace --dump-regs --stats tests/fibonacci.bin
./build/riscv-sim --debug build/test_recursion.bin
python3 interactive_sim.py --step build/test_rv32im.bin
cd visual-cpu-lab && python3 -m http.server 8080
```
