import assert from "node:assert/strict";
import fs from "node:fs";
import { CPU8, CPU8_PRESETS, assemble8Bit } from "../visual-cpu-lab/cpu8.js";
import { RV32VisualCPU, RV32_PRESETS } from "../visual-cpu-lab/rv32.js";

function run8(code) {
    const cpu = new CPU8();
    cpu.loadProgram(assemble8Bit(code));
    let steps = 0;
    while (!cpu.halted && steps < 500) {
        cpu.stepInstruction();
        steps++;
    }
    assert.equal(cpu.halted, true, "8-bit CPU did not halt");
    return cpu;
}

// 1. Test 8-bit micro-step progression + R0 invariant
{
    const cpu = new CPU8();
    cpu.loadProgram(assemble8Bit("LDI R0, 99\nLDI R1, 42\nHLT"));
    assert.equal(cpu.phaseName(), "FETCH");
    cpu.microStep(); assert.equal(cpu.phaseName(), "DECODE");
    cpu.microStep(); assert.equal(cpu.phaseName(), "EXECUTE");
    cpu.microStep(); assert.equal(cpu.phaseName(), "MEMORY");
    cpu.microStep(); assert.equal(cpu.phaseName(), "WRITEBACK");
    cpu.microStep(); assert.equal(cpu.phaseName(), "FETCH");
    assert.equal(cpu.regs[0], 0, "R0 must remain hardwired 0");
    cpu.stepInstruction();
    assert.equal(cpu.regs[1], 42);
    cpu.stepInstruction();
    assert.equal(cpu.halted, true);
}

// 2. Test 8-bit presets (counter, fibonacci, subroutine/stack)
{
    const c1 = run8(CPU8_PRESETS.counter.code);
    assert.equal(c1.ledValue, 5);
    assert.equal(c1.uart, "OK");

    const c2 = run8(CPU8_PRESETS.fibonacci.code);
    assert.equal(c2.ledValue, 13);

    const c3 = run8(CPU8_PRESETS.subroutine.code);
    assert.equal(c3.ledValue, 14);
    assert.equal(c3.regs[7], 0xDF, "SP must return to 0xDF after RET");
}

// 3. Test 8-bit LD/ST + Carry/Negative flags
{
    const c = run8(`
        LDI R1, 0xFF
        ADDI R2, R1, 1     # 0xFF + 1 = 0x00, Z=1, C=1
        JC  carry_ok
        HLT
    carry_ok:
        LDI R4, 0xA0
        ST  R2, 0(R4)
        LDI R3, 77
        ST  R3, 1(R4)
        LD  R5, 1(R4)
        LDI R6, 0xF0
        ST  R5, 0(R6)
        HLT
    `);
    assert.equal(c.ledValue, 77);
}

// 4. Test RV32VisualCPU presets + real tests/fibonacci.hex
{
    const r1 = new RV32VisualCPU();
    r1.loadHex(RV32_PRESETS.fibonacci.hex);
    for (let i = 0; i < 500 && !r1.halted; i++) r1.stepInstruction();
    assert.equal(r1.halted, true);
    assert.equal(r1.uart, "OK\n");
    assert.equal(r1.regs[5], 13);

    const r2 = new RV32VisualCPU();
    r2.loadHex(RV32_PRESETS.rv32m.hex);
    for (let i = 0; i < 500 && !r2.halted; i++) r2.stepInstruction();
    assert.equal(r2.halted, true);
    assert.equal(r2.uart, "-21\n");
    assert.equal(r2.regs[13] | 0, -2);
    assert.equal(r2.regs[14] | 0, -1);

    const fibHex = fs.readFileSync("tests/fibonacci.hex", "utf8");
    const r3 = new RV32VisualCPU();
    r3.loadHex(fibHex);
    for (let i = 0; i < 500 && !r3.halted; i++) r3.stepInstruction();
    assert.equal(r3.uart, "OK\n");
    assert.equal(r3.regs[5], 13);
}

console.log("All visual-cpu-lab (8-bit + RV32IM) unit tests passed.");
