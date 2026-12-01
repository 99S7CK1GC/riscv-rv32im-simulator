/**
 * 8-Bit Educational CPU + Assembler + 5-Phase Micro-Step Engine (ES Module)
 *
 * Registers: R0 (hardwired 0), R1..R6 (general purpose), R7 (SP, init 0xDF)
 * RAM: 256 bytes (0x00..0xFF), 16-bit fixed instructions (big/little-endian? little-endian!)
 * MMIO:
 *   0xF0: 7-Segment / LED numeric output register
 *   0xF1: UART ASCII character TX output
 */

export const REG8_NAMES = ["R0", "R1", "R2", "R3", "R4", "R5", "R6", "SP"];
export const MMIO_LED_ADDR = 0xF0;
export const MMIO_UART_ADDR = 0xF1;

const REG8_ALIASES = {
    r0: 0, zero: 0,
    r1: 1, r2: 2, r3: 3, r4: 4, r5: 5, r6: 6,
    r7: 7, sp: 7,
};

function s8(val) {
    const v = val & 0xFF;
    return v & 0x80 ? v - 256 : v;
}

function sext6(val) {
    const v = val & 0x3F;
    return v & 0x20 ? v - 64 : v;
}

export function fmtBin8(val) {
    return (val & 0xFF).toString(2).padStart(8, "0");
}

export function fmtHex(val, digits = 2) {
    return "0x" + ((val >>> 0) & ((1 << (digits * 4)) - 1)).toString(16).toUpperCase().padStart(digits, "0");
}

function parseReg8(tok) {
    const k = tok.trim().toLowerCase();
    if (k in REG8_ALIASES) return REG8_ALIASES[k];
    throw new Error(`Unknown 8-bit register '${tok}'`);
}

function parseNum8(tok, labels) {
    const s = tok.trim();
    if (labels && s in labels) return labels[s];
    if (s.startsWith("'") && s.endsWith("'") && s.length === 3) return s.charCodeAt(1);
    const n = Number(s);
    if (!Number.isFinite(n)) throw new Error(`Invalid immediate/label '${tok}'`);
    return n | 0;
}

export function assemble8Bit(source) {
    const lines = source.split(/\r?\n/);
    const labels = {};
    const items = [];
    let pc = 0;

    for (let idx = 0; idx < lines.length; idx++) {
        let line = lines[idx].replace(/#.*$/, "").replace(/\/\/.*$/, "").trim();
        if (!line) continue;

        while (line.includes(":")) {
            const colon = line.indexOf(":");
            const lbl = line.slice(0, colon).trim();
            if (!/^[A-Za-z_.$][A-Za-z0-9_.$]*$/.test(lbl)) break;
            labels[lbl] = pc;
            line = line.slice(colon + 1).trim();
        }
        if (!line) continue;

        if (line.toLowerCase().startsWith(".byte")) {
            const args = line.slice(5).split(",").map((s) => s.trim()).filter(Boolean);
            for (const a of args) {
                items.push({ pc, kind: "byte", expr: a, lineno: idx + 1 });
                pc += 1;
            }
            continue;
        }
        if (line.toLowerCase().startsWith(".org")) {
            const target = parseNum8(line.slice(4), labels);
            if (target < pc) throw new Error(`Line ${idx + 1}: .org moves backwards`);
            while (pc < target) {
                items.push({ pc, kind: "byte", expr: "0", lineno: idx + 1 });
                pc += 1;
            }
            continue;
        }

        items.push({ pc, kind: "inst", line, lineno: idx + 1 });
        pc += 2;
    }

    const bytes = new Uint8Array(256);
    const sourceMap = {};

    for (const item of items) {
        if (item.pc >= 0xF0) throw new Error(`Program reaches MMIO area at 0x${item.pc.toString(16)}`);
        if (item.kind === "byte") {
            bytes[item.pc] = parseNum8(item.expr, labels) & 0xFF;
            continue;
        }

        sourceMap[item.pc] = item.line;
        const parts = item.line.split(/\s+/, 1);
        const mnem = parts[0].toLowerCase();
        const rest = item.line.slice(parts[0].length).trim();
        const args = rest ? rest.split(",").map((s) => s.trim()).filter(Boolean) : [];

        let word = 0;
        if (mnem === "nop") {
            word = 0x0000;
        } else if (mnem === "hlt" || mnem === "halt") {
            word = 0xF000;
        } else if (mnem === "ret") {
            word = 0x7000;
        } else if (mnem === "ldi") {
            const rd = parseReg8(args[0]);
            const imm = parseNum8(args[1], labels) & 0xFF;
            word = (0x1 << 12) | (rd << 9) | imm;
        } else if (mnem === "mov" || mnem === "mv") {
            const rd = parseReg8(args[0]);
            const rs1 = parseReg8(args[1]);
            word = (0x2 << 12) | (rd << 9) | (rs1 << 6);
        } else if (mnem === "addi") {
            const rd = parseReg8(args[0]);
            const rs1 = parseReg8(args[1]);
            const imm = parseNum8(args[2], labels) & 0x3F;
            word = (0x2 << 12) | (rd << 9) | (rs1 << 6) | imm;
        } else if (["add", "sub", "and", "or", "xor", "shl", "shr", "cmp"].includes(mnem)) {
            const funct = { add: 0, sub: 1, and: 2, or: 3, xor: 4, shl: 5, shr: 6, cmp: 7 }[mnem];
            if (mnem === "cmp") {
                const rs1 = parseReg8(args[0]);
                const rs2 = parseReg8(args[1]);
                word = (0x3 << 12) | (0 << 9) | (rs1 << 6) | (rs2 << 3) | funct;
            } else {
                const rd = parseReg8(args[0]);
                const rs1 = parseReg8(args[1]);
                const rs2 = parseReg8(args[2]);
                word = (0x3 << 12) | (rd << 9) | (rs1 << 6) | (rs2 << 3) | funct;
            }
        } else if (mnem === "ld" || mnem === "st") {
            const op = mnem === "ld" ? 0x4 : 0x5;
            const r = parseReg8(args[0]);
            const m = args[1].match(/^(-?\d+|0x[0-9a-fA-F]+)?\s*\(([^)]+)\)$/);
            if (m) {
                const off = m[1] ? parseNum8(m[1], labels) & 0x3F : 0;
                const rs1 = parseReg8(m[2]);
                word = (op << 12) | (r << 9) | (rs1 << 6) | off;
            } else {
                const addr = parseNum8(args[1], labels);
                if (addr < -32 || addr > 31) {
                    throw new Error(`Line ${item.lineno}: direct offset ${addr} out of 6-bit range (-32..31); use LDI + off(reg)`);
                }
                word = (op << 12) | (r << 9) | (0 << 6) | (addr & 0x3F);
            }
        } else if (["jmp", "jz", "jnz", "jc", "jn", "call"].includes(mnem)) {
            const cond = { jmp: 0, jz: 1, jnz: 2, jc: 3, jn: 4, call: 5 }[mnem];
            const addr = parseNum8(args[0], labels) & 0xFF;
            word = (0x6 << 12) | (cond << 9) | addr;
        } else {
            throw new Error(`Line ${item.lineno}: unknown mnemonic '${mnem}'`);
        }

        bytes[item.pc] = word & 0xFF;
        bytes[item.pc + 1] = (word >> 8) & 0xFF;
    }

    return { bytes, length: pc, labels, sourceMap };
}

export const CPU8_PRESETS = {
    counter: {
        name: "1. Count, Loop & LED (8-bit)",
        code: `# Count 1..5, show on LED (0xF0), print 'O','K' to UART (0xF1)
start:
    LDI R1, 1         # R1 = counter = 1
    LDI R2, 6         # R2 = limit = 6
    LDI R5, 0xF0      # R5 = MMIO base (0xF0=LED, 0xF1=UART)
loop:
    CMP R1, R2        # flags from R1 - R2
    JZ  done          # if R1 == 6, exit loop
    ST  R1, 0(R5)     # write R1 to LED register (0xF0)
    ADDI R1, R1, 1    # R1++
    JMP loop
done:
    LDI R3, 'O'
    ST  R3, 1(R5)     # write 'O' to UART (0xF1)
    LDI R3, 'K'
    ST  R3, 1(R5)     # write 'K' to UART (0xF1)
    HLT`,
    },
    fibonacci: {
        name: "2. 8-Bit Fibonacci (0..13)",
        code: `# Compute Fibonacci sequence up to 13 and display on LED (0xF0)
    LDI R1, 0         # a = 0
    LDI R2, 1         # b = 1
    LDI R4, 8         # count = 8 (0,1,1,2,3,5,8,13)
    LDI R5, 0xF0      # LED MMIO
fib:
    ST  R1, 0(R5)     # show current fib(i) on LED
    ADD R3, R1, R2    # next = a + b
    MOV R1, R2        # a = b
    MOV R2, R3        # b = next
    ADDI R4, R4, -1   # count--
    JNZ fib           # repeat while count != 0
    HLT`,
    },
    subroutine: {
        name: "3. Stack CALL & RET",
        code: `# Demonstrates SP (R7), CALL, RET, and ALU shift
    LDI R1, 7         # input = 7
    CALL double_it    # pushes return PC onto stack, jumps
    LDI R5, 0xF0
    ST  R2, 0(R5)     # LED = 14 (0x0E)
    HLT

double_it:
    LDI R3, 1
    SHL R2, R1, R3    # R2 = R1 << 1
    RET               # pops return PC from stack`,
    },
};

export class CPU8 {
    constructor() {
        this.reset();
    }

    reset() {
        this.ram = new Uint8Array(256);
        this.regs = new Uint8Array(8);
        this.regs[7] = 0xDF; // Stack pointer below MMIO (0xF0..0xFF)
        this.pc = 0;
        this.ir = 0;
        this.mar = 0;
        this.mdr = 0;
        this.flags = { Z: false, C: false, N: false, V: false };
        this.phase = 0; // 0:FETCH, 1:DECODE, 2:EXECUTE, 3:MEMORY, 4:WRITEBACK
        this.cycle = 0;
        this.halted = false;
        this.ledValue = 0;
        this.uart = "";
        this.lastChangedReg = -1;
        this.lastMemAddr = -1;
        this.sourceMap = {};
        this.cur = this._emptyCur();
    }

    _emptyCur() {
        return {
            pc: 0,
            raw: 0,
            asm: "idle",
            op: 0,
            rd: 0,
            rs1: 0,
            rs2: 0,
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
                stackOp: false,
                halt: false,
            },
        };
    }

    loadProgram(assembled) {
        this.reset();
        this.ram.set(assembled.bytes);
        this.sourceMap = assembled.sourceMap || {};
    }

    phaseName() {
        return ["FETCH", "DECODE", "EXECUTE", "MEMORY", "WRITEBACK"][this.phase] || "HALT";
    }

    microStep() {
        if (this.halted) return false;
        this.lastChangedReg = -1;
        this.lastMemAddr = -1;

        if (this.phase === 0) {
            // T1: FETCH
            this.mar = this.pc;
            const lo = this.ram[this.pc & 0xFF];
            const hi = this.ram[(this.pc + 1) & 0xFF];
            this.ir = lo | (hi << 8);
            this.mdr = this.ir & 0xFF;
            this.cur = this._emptyCur();
            this.cur.pc = this.pc;
            this.cur.raw = this.ir;
            this.cur.nextPc = (this.pc + 2) & 0xFF;
            this.phase = 1;
            return true;
        }

        if (this.phase === 1) {
            // T2: DECODE
            const w = this.ir;
            const op = (w >> 12) & 0xF;
            const rd = (w >> 9) & 0x7;
            const rs1 = (w >> 6) & 0x7;
            const rs2 = (w >> 3) & 0x7;
            const funct = w & 0x7;
            const imm8 = w & 0xFF;
            const imm6 = sext6(w & 0x3F);

            const c = this.cur;
            c.op = op;
            c.rd = rd;
            c.rs1 = rs1;
            c.rs2 = rs2;
            c.busA = this.regs[rs1];
            c.busB = this.regs[rs2];

            if (op === 0x0) {
                c.asm = "NOP";
            } else if (op === 0x1) {
                c.imm = imm8;
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                c.aluOp = "PASS_B";
                c.asm = `LDI ${REG8_NAMES[rd]}, ${fmtHex(imm8)}`;
            } else if (op === 0x2) {
                c.imm = imm6;
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                c.aluOp = "ADD";
                c.asm = `ADDI ${REG8_NAMES[rd]}, ${REG8_NAMES[rs1]}, ${imm6}`;
            } else if (op === 0x3) {
                const ops = ["ADD", "SUB", "AND", "OR", "XOR", "SHL", "SHR", "CMP"];
                c.aluOp = ops[funct];
                c.ctrl.regWrite = funct !== 7;
                c.ctrl.aluSrc = 0;
                c.asm = funct === 7
                    ? `CMP ${REG8_NAMES[rs1]}, ${REG8_NAMES[rs2]}`
                    : `${c.aluOp} ${REG8_NAMES[rd]}, ${REG8_NAMES[rs1]}, ${REG8_NAMES[rs2]}`;
            } else if (op === 0x4) {
                c.imm = imm6;
                c.ctrl.regWrite = true;
                c.ctrl.aluSrc = 1;
                c.ctrl.memRead = true;
                c.ctrl.memToReg = 1;
                c.aluOp = "ADD";
                c.asm = `LD ${REG8_NAMES[rd]}, ${imm6}(${REG8_NAMES[rs1]})`;
            } else if (op === 0x5) {
                c.imm = imm6;
                c.busB = this.regs[rd]; // Stored register encoded in [11:9]
                c.rs2 = rd;
                c.ctrl.aluSrc = 1;
                c.ctrl.memWrite = true;
                c.aluOp = "ADD";
                c.asm = `ST ${REG8_NAMES[rd]}, ${imm6}(${REG8_NAMES[rs1]})`;
            } else if (op === 0x6) {
                const conds = ["JMP", "JZ", "JNZ", "JC", "JN", "CALL"];
                c.imm = imm8;
                c.ctrl.branch = true;
                c.ctrl.stackOp = rd === 5;
                c.aluOp = "ADDR";
                c.asm = `${conds[rd] || "JMP"} ${fmtHex(imm8)}`;
            } else if (op === 0x7) {
                c.ctrl.branch = true;
                c.ctrl.memRead = true;
                c.ctrl.stackOp = true;
                c.aluOp = "RET";
                c.asm = "RET";
            } else if (op === 0xF) {
                c.ctrl.halt = true;
                c.asm = "HLT";
            }
            this.phase = 2;
            return true;
        }

        if (this.phase === 2) {
            // T3: EXECUTE (ALU + Flags + Branch Eval)
            const c = this.cur;
            c.aluInA = c.busA;
            c.aluInB = c.ctrl.aluSrc ? (c.imm & 0xFF) : c.busB;

            let res = 0;
            let carry = this.flags.C;
            let overflow = this.flags.V;
            let updateFlags = false;

            if (c.aluOp === "PASS_B") {
                res = c.aluInB & 0xFF;
            } else if (c.aluOp === "ADD") {
                const sum = c.aluInA + c.aluInB;
                res = sum & 0xFF;
                if (c.op === 0x2 || c.op === 0x3) {
                    updateFlags = true;
                    carry = sum > 0xFF;
                    overflow = ((~(c.aluInA ^ c.aluInB) & (c.aluInA ^ res)) & 0x80) !== 0;
                }
            } else if (c.aluOp === "SUB" || c.aluOp === "CMP") {
                const diff = c.aluInA - c.aluInB;
                res = diff & 0xFF;
                updateFlags = true;
                carry = c.aluInA < c.aluInB; // Borrow flag
                overflow = (((c.aluInA ^ c.aluInB) & (c.aluInA ^ res)) & 0x80) !== 0;
            } else if (c.aluOp === "AND") {
                res = c.aluInA & c.aluInB;
                updateFlags = true;
            } else if (c.aluOp === "OR") {
                res = c.aluInA | c.aluInB;
                updateFlags = true;
            } else if (c.aluOp === "XOR") {
                res = c.aluInA ^ c.aluInB;
                updateFlags = true;
            } else if (c.aluOp === "SHL") {
                const sh = c.aluInB & 0x7;
                carry = sh > 0 ? ((c.aluInA >> (8 - sh)) & 1) === 1 : false;
                res = (c.aluInA << sh) & 0xFF;
                updateFlags = true;
            } else if (c.aluOp === "SHR") {
                const sh = c.aluInB & 0x7;
                carry = sh > 0 ? ((c.aluInA >> (sh - 1)) & 1) === 1 : false;
                res = (c.aluInA >>> sh) & 0xFF;
                updateFlags = true;
            } else if (c.aluOp === "ADDR") {
                res = c.imm & 0xFF;
            }

            if (updateFlags) {
                this.flags = {
                    Z: res === 0,
                    C: carry,
                    N: (res & 0x80) !== 0,
                    V: overflow,
                };
            }

            if (c.op === 0x6) {
                const cond = c.rd;
                let taken = false;
                if (cond === 0 || cond === 5) taken = true;
                else if (cond === 1) taken = this.flags.Z;
                else if (cond === 2) taken = !this.flags.Z;
                else if (cond === 3) taken = this.flags.C;
                else if (cond === 4) taken = this.flags.N;
                c.branchTaken = taken;
                if (taken) c.nextPc = c.imm & 0xFF;
            }

            c.aluOut = res;
            this.phase = 3;
            return true;
        }

        if (this.phase === 3) {
            // T4: MEMORY / STACK / MMIO
            const c = this.cur;
            if (c.op === 0x4) {
                const addr = c.aluOut & 0xFF;
                this.mar = addr;
                this.mdr = addr === MMIO_LED_ADDR ? this.ledValue : this.ram[addr];
                c.memData = this.mdr;
                this.lastMemAddr = addr;
            } else if (c.op === 0x5) {
                const addr = c.aluOut & 0xFF;
                const val = c.busB & 0xFF;
                this.mar = addr;
                this.mdr = val;
                this.lastMemAddr = addr;
                if (addr === MMIO_LED_ADDR) {
                    this.ledValue = val;
                } else if (addr === MMIO_UART_ADDR) {
                    this.uart += String.fromCharCode(val);
                } else {
                    this.ram[addr] = val;
                }
            } else if (c.op === 0x6 && c.rd === 5) {
                // CALL: push return PC onto stack
                this.regs[7] = (this.regs[7] - 1) & 0xFF;
                this.mar = this.regs[7];
                this.mdr = (this.pc + 2) & 0xFF;
                this.ram[this.mar] = this.mdr;
                this.lastMemAddr = this.mar;
            } else if (c.op === 0x7) {
                // RET: pop return PC from stack
                this.mar = this.regs[7];
                this.mdr = this.ram[this.mar];
                c.nextPc = this.mdr;
                c.branchTaken = true;
                this.regs[7] = (this.regs[7] + 1) & 0xFF;
                this.lastMemAddr = this.mar;
            }
            this.phase = 4;
            return true;
        }

        // T5: WRITE-BACK & PC UPDATE
        const c = this.cur;
        if (c.ctrl.halt) {
            this.halted = true;
            this.cycle++;
            this.phase = 0;
            return false;
        }
        if (c.ctrl.regWrite && c.rd !== 0) {
            const val = c.ctrl.memToReg === 1 ? c.memData : c.aluOut;
            this.regs[c.rd] = val & 0xFF;
            this.lastChangedReg = c.rd;
        }
        this.regs[0] = 0;
        this.pc = c.nextPc & 0xFF;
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
