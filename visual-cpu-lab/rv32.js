/**
 * Browser-Side RV32IM Simulator Engine (matches C core in src/cpu.c & src/instruction.c)
 * Accepts 32-bit .hex word lists output by tools/assembler.py and provides
 * 5-phase micro-stepping (FETCH -> DECODE -> EXECUTE -> MEMORY -> WRITEBACK)
 * for visual datapath education.
 */

export const ABI32_NAMES = [
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0",   "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6",   "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8",   "s9", "s10","s11","t3", "t4", "t5", "t6",
];

function sext(val, bits) {
    const mask = (1 << bits) - 1;
    const sign = 1 << (bits - 1);
    const m = val & mask;
    return m & sign ? (m | ~mask) : m;
}

function s32(v) {
    return v | 0;
}

function u32(v) {
    return v >>> 0;
}

export function parseHexWords(text) {
    const words = [];
    for (const rawLine of text.split(/\r?\n/)) {
        const line = rawLine.replace(/#.*$/, "").replace(/\/\/.*$/, "").trim();
        if (!line || line.startsWith("@")) continue;
        for (const tok of line.split(/\s+/)) {
            if (!tok || tok.startsWith("#") || tok.startsWith("//")) break;
            const w = parseInt(tok, 16);
            if (Number.isNaN(w)) throw new Error(`Invalid hex word '${tok}'`);
            words.push(w >>> 0);
        }
    }
    return words;
}

export const RV32_PRESETS = {
    fibonacci: {
        name: "Fibonacci(7) = 13 (tests/fibonacci.hex)",
        hex: [
            "00000293", "00100313", "00700393", "00000413",
            "00740C63", "00628833", "00030293", "00080313",
            "00140413", "FE0006E3", "10000937", "04F00893",
            "01190023", "04B00893", "01190023", "00A00893",
            "01190023", "00000073",
        ].join("\n"),
    },
    rv32m: {
        name: "RV32M Multiply/Divide + Print",
        hex: [
            "FF900513", // addi a0, zero, -7
            "00300593", // addi a1, zero, 3
            "02B50633", // mul a2, a0, a1 (-21)
            "02B546B3", // div a3, a0, a1 (-2)
            "02B56733", // rem a4, a0, a1 (-1)
            "00060513", // addi a0, a2, 0
            "00100893", // addi a7, zero, 1 (print_int)
            "00000073", // ecall
            "00A00513", // addi a0, zero, 10
            "00B00893", // addi a7, zero, 11 (print_char)
            "00000073", // ecall
            "00000513", // addi a0, zero, 0
            "05D00893", // addi a7, zero, 93 (exit)
            "00000073", // ecall
        ].join("\n"),
    },
};

export class RV32VisualCPU {
    constructor(ramSize = 64 * 1024) {
        this.ramSize = ramSize;
        this.reset();
    }

    reset() {
        this.ram = new Uint8Array(this.ramSize);
        this.regs = new Uint32Array(32);
        this.regs[2] = this.ramSize; // sp
        this.pc = 0;
        this.ir = 0;
        this.mar = 0;
        this.mdr = 0;
        this.phase = 0;
        this.cycle = 0;
        this.halted = false;
        this.exitCode = 0;
        this.uart = "";
        this.ledValue = 0;
        this.lastChangedReg = -1;
        this.lastMemAddr = -1;
        this.cur = this._emptyCur();
    }

    _emptyCur() {
        return {
            pc: 0,
            raw: 0,
            asm: "idle",
            fmt: "R",
            op: 0,
            rd: 0,
            rs1: 0,
            rs2: 0,
            funct3: 0,
            funct7: 0,
            imm: 0,
            busA: 0,
            busB: 0,
            aluInA: 0,
            aluInB: 0,
            aluOp: "ADD",
            aluOut: 0,
            memData: 0,
            nextPc: 0,
            branchTaken: false,
            ctrl: {
                regWrite: false,
                aluSrc: 0,
                memRead: false,
                memWrite: false,
                memToReg: 0,
                branch: false,
                jump: false,
                halt: false,
                ecall: false,
            },
        };
    }

    loadHex(text) {
        const words = parseHexWords(text);
        this.reset();
        for (let i = 0; i < words.length; i++) {
            this.write32(i * 4, words[i]);
        }
    }

    read8(addr) {
        return addr < this.ramSize ? this.ram[addr] : 0;
    }

    read16(addr) {
        if (addr + 1 < this.ramSize) {
            return this.ram[addr] | (this.ram[addr + 1] << 8);
        }
        return 0;
    }

    read32(addr) {
        if (addr + 3 < this.ramSize) {
            return (
                this.ram[addr] |
                (this.ram[addr + 1] << 8) |
                (this.ram[addr + 2] << 16) |
                (this.ram[addr + 3] << 24)
            ) >>> 0;
        }
        return 0;
    }

    write8(addr, val) {
        if (addr === 0x10000000) {
            this.uart += String.fromCharCode(val & 0xFF);
            this.ledValue = val & 0xFF;
            return;
        }
        if (addr === 0x10000008) {
            this.halted = true;
            this.exitCode = val & 0xFF;
            return;
        }
        if (addr < this.ramSize) this.ram[addr] = val & 0xFF;
    }

    write16(addr, val) {
        if (addr === 0x10000000 || addr === 0x10000008) {
            this.write8(addr, val & 0xFF);
            return;
        }
        if (addr + 1 < this.ramSize) {
            this.ram[addr] = val & 0xFF;
            this.ram[addr + 1] = (val >> 8) & 0xFF;
        }
    }

    write32(addr, val) {
        if (addr === 0x10000000) {
            this.uart += String.fromCharCode(val & 0xFF);
            this.ledValue = val & 0xFF;
            return;
        }
        if (addr === 0x10000008) {
            this.halted = true;
            this.exitCode = s32(val);
            return;
        }
        if (addr + 3 < this.ramSize) {
            this.ram[addr] = val & 0xFF;
            this.ram[addr + 1] = (val >> 8) & 0xFF;
            this.ram[addr + 2] = (val >> 16) & 0xFF;
            this.ram[addr + 3] = (val >> 24) & 0xFF;
        }
    }

    phaseName() {
        return ["FETCH", "DECODE", "EXECUTE", "MEMORY", "WRITEBACK"][this.phase] || "HALT";
    }

    microStep() {
        if (this.halted) return false;
        this.lastChangedReg = -1;
        this.lastMemAddr = -1;

        if (this.phase === 0) {
            this.mar = this.pc;
            this.ir = this.read32(this.pc);
            this.mdr = this.ir;
            this.cur = this._emptyCur();
            this.cur.pc = this.pc;
            this.cur.raw = this.ir;
            this.cur.nextPc = u32(this.pc + 4);
            this.phase = 1;
            return true;
        }

        if (this.phase === 1) {
            const raw = this.ir;
            const c = this.cur;
            c.op = raw & 0x7F;
            c.rd = (raw >> 7) & 0x1F;
            c.funct3 = (raw >> 12) & 0x07;
            c.rs1 = (raw >> 15) & 0x1F;
            c.rs2 = (raw >> 20) & 0x1F;
            c.funct7 = (raw >> 25) & 0x7F;
            c.busA = this.regs[c.rs1];
            c.busB = this.regs[c.rs2];

            if (raw === 0x00000000) {
                c.ctrl.halt = true;
                c.asm = "halt (0x00000000)";
            } else if (raw === 0x00000073) {
                c.ctrl.ecall = true;
                c.asm = `ecall (a7=${this.regs[17]})`;
            } else if (c.op === 0x33) {
                c.fmt = "R";
                c.ctrl.regWrite = true;
                if (c.funct7 === 0x01) {
                    const m = ["MUL", "MULH", "MULHSU", "MULHU", "DIV", "DIVU", "REM", "REMU"];
                    c.aluOp = m[c.funct3];
                } else if (c.funct3 === 0x0 && c.funct7 === 0x20) {
                    c.aluOp = "SUB";
                } else if (c.funct3 === 0x5 && c.funct7 === 0x20) {
                    c.aluOp = "SRA";
                } else {
                    c.aluOp = ["ADD", "SLL", "SLT", "SLTU", "XOR", "SRL", "OR", "AND"][c.funct3];
                }
                c.asm = `${c.aluOp.toLowerCase()} ${ABI32_NAMES[c.rd]}, ${ABI32_NAMES[c.rs1]}, ${ABI32_NAMES[c.rs2]}`;
            } else if (c.op === 0x13) {
                c.fmt = "I";
                c.imm = sext(raw >>> 20, 12);
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                const shamt = (raw >>> 20) & 0x1F;
                if (c.funct3 === 0x1) {
                    c.aluOp = "SLL"; c.imm = shamt;
                } else if (c.funct3 === 0x5) {
                    c.aluOp = c.funct7 === 0x20 ? "SRA" : "SRL"; c.imm = shamt;
                } else {
                    c.aluOp = { 0: "ADD", 2: "SLT", 3: "SLTU", 4: "XOR", 6: "OR", 7: "AND" }[c.funct3];
                }
                c.asm = `${c.aluOp.toLowerCase()}i ${ABI32_NAMES[c.rd]}, ${ABI32_NAMES[c.rs1]}, ${c.imm}`;
            } else if (c.op === 0x03) {
                c.fmt = "I";
                c.imm = sext(raw >>> 20, 12);
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                c.ctrl.memRead = true;
                c.ctrl.memToReg = 1;
                const names = { 0: "lb", 1: "lh", 2: "lw", 4: "lbu", 5: "lhu" };
                c.asm = `${names[c.funct3] || "load"} ${ABI32_NAMES[c.rd]}, ${c.imm}(${ABI32_NAMES[c.rs1]})`;
            } else if (c.op === 0x23) {
                c.fmt = "S";
                c.imm = sext(((raw >>> 25) << 5) | ((raw >>> 7) & 0x1F), 12);
                c.ctrl.aluSrc = 1;
                c.ctrl.memWrite = true;
                const names = { 0: "sb", 1: "sh", 2: "sw" };
                c.asm = `${names[c.funct3] || "store"} ${ABI32_NAMES[c.rs2]}, ${c.imm}(${ABI32_NAMES[c.rs1]})`;
            } else if (c.op === 0x63) {
                c.fmt = "B";
                const rawImm =
                    (((raw >>> 31) & 1) << 12) |
                    (((raw >>> 7) & 1) << 11) |
                    (((raw >>> 25) & 0x3F) << 5) |
                    (((raw >>> 8) & 0xF) << 1);
                c.imm = sext(rawImm, 13);
                c.ctrl.branch = true;
                const names = { 0: "beq", 1: "bne", 4: "blt", 5: "bge", 6: "bltu", 7: "bgeu" };
                c.asm = `${names[c.funct3] || "br"} ${ABI32_NAMES[c.rs1]}, ${ABI32_NAMES[c.rs2]}, ${c.imm}`;
            } else if (c.op === 0x37 || c.op === 0x17) {
                c.fmt = "U";
                c.imm = (raw & 0xFFFFF000) | 0;
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                c.aluOp = c.op === 0x37 ? "LUI" : "AUIPC";
                c.asm = `${c.aluOp.toLowerCase()} ${ABI32_NAMES[c.rd]}, 0x${((c.imm >>> 12) & 0xFFFFF).toString(16).toUpperCase()}`;
            } else if (c.op === 0x6F) {
                c.fmt = "J";
                const rawImm =
                    (((raw >>> 31) & 1) << 20) |
                    (((raw >>> 12) & 0xFF) << 12) |
                    (((raw >>> 20) & 1) << 11) |
                    (((raw >>> 21) & 0x3FF) << 1);
                c.imm = sext(rawImm, 21);
                c.ctrl.regWrite = true;
                c.ctrl.jump = true;
                c.ctrl.memToReg = 2;
                c.asm = `jal ${ABI32_NAMES[c.rd]}, ${c.imm}`;
            } else if (c.op === 0x67) {
                c.fmt = "I";
                c.imm = sext(raw >>> 20, 12);
                c.ctrl.regWrite = true;
                c.ctrl.jump = true;
                c.ctrl.aluSrc = 1;
                c.ctrl.memToReg = 2;
                c.asm = `jalr ${ABI32_NAMES[c.rd]}, ${c.imm}(${ABI32_NAMES[c.rs1]})`;
            }
            this.phase = 2;
            return true;
        }

        if (this.phase === 2) {
            const c = this.cur;
            c.aluInA = c.aluOp === "AUIPC" ? c.pc : c.busA;
            c.aluInB = c.ctrl.aluSrc ? u32(c.imm) : c.busB;

            const a = c.aluInA >>> 0;
            const b = c.aluInB >>> 0;
            const sa = s32(a);
            const sb = s32(b);
            let out = 0;

            switch (c.aluOp) {
                case "ADD": out = u32(a + b); break;
                case "SUB": out = u32(a - b); break;
                case "SLL": out = u32(a << (b & 0x1F)); break;
                case "SLT": out = sa < sb ? 1 : 0; break;
                case "SLTU": out = a < b ? 1 : 0; break;
                case "XOR": out = u32(a ^ b); break;
                case "SRL": out = u32(a >>> (b & 0x1F)); break;
                case "SRA": out = u32(sa >> (b & 0x1F)); break;
                case "OR": out = u32(a | b); break;
                case "AND": out = u32(a & b); break;
                case "LUI": out = b; break;
                case "AUIPC": out = u32(c.pc + b); break;
                case "MUL": out = u32(Math.imul(sa, sb)); break;
                case "MULH": out = Number((BigInt(sa) * BigInt(sb)) >> 32n) >>> 0; break;
                case "MULHSU": out = Number((BigInt(sa) * BigInt(b)) >> 32n) >>> 0; break;
                case "MULHU": out = Number((BigInt(a) * BigInt(b)) >> 32n) >>> 0; break;
                case "DIV":
                    out = sb === 0 ? 0xFFFFFFFF : (sa === -2147483648 && sb === -1 ? 0x80000000 : u32((sa / sb) | 0));
                    break;
                case "DIVU": out = b === 0 ? 0xFFFFFFFF : u32(Math.floor(a / b)); break;
                case "REM":
                    out = sb === 0 ? a : (sa === -2147483648 && sb === -1 ? 0 : u32(sa % sb));
                    break;
                case "REMU": out = b === 0 ? a : u32(a % b); break;
                default: out = 0;
            }
            c.aluOut = out;

            if (c.ctrl.branch) {
                const rsa = s32(c.busA);
                const rsb = s32(c.busB);
                let taken = false;
                if (c.funct3 === 0x0) taken = c.busA === c.busB;
                else if (c.funct3 === 0x1) taken = c.busA !== c.busB;
                else if (c.funct3 === 0x4) taken = rsa < rsb;
                else if (c.funct3 === 0x5) taken = rsa >= rsb;
                else if (c.funct3 === 0x6) taken = c.busA < c.busB;
                else if (c.funct3 === 0x7) taken = c.busA >= c.busB;
                c.branchTaken = taken;
                if (taken) c.nextPc = u32(c.pc + c.imm);
            } else if (c.op === 0x6F) {
                c.branchTaken = true;
                c.nextPc = u32(c.pc + c.imm);
            } else if (c.op === 0x67) {
                c.branchTaken = true;
                c.nextPc = u32((c.busA + c.imm) & ~1);
            }

            this.phase = 3;
            return true;
        }

        if (this.phase === 3) {
            const c = this.cur;
            if (c.ctrl.memRead) {
                this.mar = c.aluOut;
                this.lastMemAddr = c.aluOut;
                if (c.funct3 === 0) c.memData = u32(sext(this.read8(c.aluOut), 8));
                else if (c.funct3 === 1) c.memData = u32(sext(this.read16(c.aluOut), 16));
                else if (c.funct3 === 2) c.memData = this.read32(c.aluOut);
                else if (c.funct3 === 4) c.memData = this.read8(c.aluOut);
                else if (c.funct3 === 5) c.memData = this.read16(c.aluOut);
                this.mdr = c.memData;
            } else if (c.ctrl.memWrite) {
                this.mar = c.aluOut;
                this.mdr = c.busB;
                this.lastMemAddr = c.aluOut;
                if (c.funct3 === 0) this.write8(c.aluOut, c.busB & 0xFF);
                else if (c.funct3 === 1) this.write16(c.aluOut, c.busB & 0xFFFF);
                else if (c.funct3 === 2) this.write32(c.aluOut, c.busB);
            }
            this.phase = 4;
            return true;
        }

        // T5: WRITEBACK
        const c = this.cur;
        if (c.ctrl.halt) {
            this.halted = true;
            this.cycle++;
            this.phase = 0;
            return false;
        }
        if (c.ctrl.ecall) {
            const a7 = this.regs[17];
            const a0 = this.regs[10];
            if (a7 === 1) {
                this.uart += String(s32(a0));
            } else if (a7 === 4) {
                let ptr = a0;
                for (let i = 0; i < 4096; i++) {
                    const ch = this.read8(ptr++);
                    if (ch === 0) break;
                    this.uart += String.fromCharCode(ch);
                }
            } else if (a7 === 11) {
                this.uart += String.fromCharCode(a0 & 0xFF);
            } else {
                this.halted = true;
                this.exitCode = a7 === 93 ? s32(a0) : 0;
                this.cycle++;
                this.phase = 0;
                return false;
            }
            this.pc = u32(c.pc + 4);
            this.cycle++;
            this.phase = 0;
            return true;
        }

        if (c.ctrl.regWrite && c.rd !== 0) {
            const val = c.ctrl.memToReg === 1 ? c.memData : c.ctrl.memToReg === 2 ? u32(c.pc + 4) : c.aluOut;
            this.regs[c.rd] = u32(val);
            this.lastChangedReg = c.rd;
        }
        this.regs[0] = 0;
        this.pc = c.nextPc;
        this.cycle++;
        this.phase = 0;
        return true;
    }

    stepInstruction() {
        if (this.halted) return false;
        do {
            const keep = this.microStep();
            if (!keep && this.halted) return false;
        } while (this.phase !== 0 && !this.halted);
        return true;
    }
}
