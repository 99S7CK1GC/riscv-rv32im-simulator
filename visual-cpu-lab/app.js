import { CPU8, CPU8_PRESETS, REG8_NAMES, assemble8Bit, fmtBin8, fmtHex } from "./cpu8.js";
import { ABI32_NAMES, RV32VisualCPU, RV32_PRESETS } from "./rv32.js";

let mode = "cpu8"; // "cpu8" | "rv32"
const cpu8 = new CPU8();
const rv32 = new RV32VisualCPU();
let runTimer = null;

const el = (id) => document.getElementById(id);

const PHASE_NOTES = [
    "T1 FETCH: PC drives address bus -> RAM outputs instruction into IR.",
    "T2 DECODE: IR feeds Control Unit, Register File (rs1/rs2), and Imm Extender.",
    "T3 EXECUTE: ALUSrc MUX feeds ALU -> computes result, flags & branch target.",
    "T4 MEMORY: If MemRead/MemWrite/Stack active, ALU address accesses RAM or MMIO.",
    "T5 WRITEBACK: MemToReg MUX writes result to rd (if RegWrite) and updates PC.",
];

function activeCpu() {
    return mode === "cpu8" ? cpu8 : rv32;
}

function stopAutoRun() {
    if (runTimer) {
        clearInterval(runTimer);
        runTimer = null;
        el("btn-run").textContent = "Run";
    }
}

function populatePresets() {
    const sel = el("preset-select");
    sel.innerHTML = "";
    const map = mode === "cpu8" ? CPU8_PRESETS : RV32_PRESETS;
    for (const [key, item] of Object.entries(map)) {
        const opt = document.createElement("option");
        opt.value = key;
        opt.textContent = item.name;
        sel.appendChild(opt);
    }
    const first = Object.values(map)[0];
    el("code-editor").value = mode === "cpu8" ? first.code : first.hex;
    el("editor-title").textContent = mode === "cpu8" ? "8-Bit Assembly" : "RV32IM Hex Words";
    el("btn-load").textContent = mode === "cpu8" ? "Assemble & Load" : "Load .hex";
    el("reg-note").textContent = mode === "cpu8"
        ? "R0 hardwired 0 · SP=0xDF"
        : "x0 hardwired 0 · sp=0x00010000";
}

function loadEditorIntoCpu() {
    stopAutoRun();
    el("asm-error").classList.add("hidden");
    try {
        if (mode === "cpu8") {
            const out = assemble8Bit(el("code-editor").value);
            cpu8.loadProgram(out);
        } else {
            rv32.loadHex(el("code-editor").value);
        }
        render();
    } catch (err) {
        el("asm-error").textContent = err.message;
        el("asm-error").classList.remove("hidden");
    }
}

function setWire(id, active, isCtrl = false) {
    const node = el(id);
    if (!node) return;
    node.classList.remove("active", "ctrl-active");
    if (active) {
        node.classList.add(isCtrl ? "ctrl-active" : "active");
        node.setAttribute("marker-end", isCtrl ? "url(#arrow-ctrl)" : "url(#arrow-active)");
    } else {
        node.setAttribute("marker-end", "url(#arrow-dim)");
    }
}

function setBlk(id, active, isCtrl = false) {
    const node = el(id);
    if (!node) return;
    node.classList.remove("active", "ctrl-active");
    if (active) node.classList.add(isCtrl ? "ctrl-active" : "active");
}

function renderSchematic(cpu) {
    const digits = mode === "cpu8" ? 2 : 8;
    const c = cpu.cur;
    const ph = cpu.halted ? -1 : cpu.phase;

    el("svg-pc-val").textContent = fmtHex(cpu.pc, digits);
    el("svg-nextpc-val").textContent = `next: ${fmtHex(c.nextPc, digits)}`;
    el("svg-mar-val").textContent = `MAR: ${fmtHex(cpu.mar, digits)}`;
    el("svg-imem-val").textContent = fmtHex(cpu.ir, mode === "cpu8" ? 4 : 8);
    el("svg-ir-val").textContent = fmtHex(cpu.ir, mode === "cpu8" ? 4 : 8);
    el("svg-asm-val").textContent = c.asm.slice(0, 18);

    const ct = c.ctrl;
    el("svg-ctrl-1").textContent = `RegW:${ct.regWrite ? 1 : 0} ALUSrc:${ct.aluSrc}`;
    el("svg-ctrl-2").textContent = `MemR:${ct.memRead ? 1 : 0} MemW:${ct.memWrite ? 1 : 0}`;
    el("svg-ctrl-3").textContent = `Op:${c.aluOp} Br:${ct.branch ? 1 : 0}`;

    const regNames = mode === "cpu8" ? REG8_NAMES : ABI32_NAMES;
    el("svg-reg-a").textContent = `A: ${regNames[c.rs1]} = ${fmtHex(c.busA, digits)}`;
    el("svg-reg-b").textContent = `B: ${regNames[c.rs2]} = ${fmtHex(c.busB, digits)}`;
    el("svg-reg-wb").textContent = ct.regWrite ? `WB: ${regNames[c.rd]}` : "WB: -";

    el("svg-imm-val").textContent = String(c.imm);
    el("svg-mux-alu").textContent = ct.aluSrc ? "Imm" : "BusB";
    el("svg-alu-op").textContent = c.aluOp;
    el("svg-alu-out").textContent = fmtHex(c.aluOut, digits);
    el("svg-br-val").textContent = c.branchTaken ? `TAKEN -> ${fmtHex(c.nextPc, digits)}` : "seq";

    el("svg-dmem-addr").textContent = (ct.memRead || ct.memWrite || ct.stackOp) ? `Addr: ${fmtHex(cpu.mar, digits)}` : "Addr: -";
    el("svg-dmem-val").textContent = (ct.memRead || ct.memWrite || ct.stackOp) ? `Data: ${fmtHex(cpu.mdr, 2)}` : "Data: -";
    el("svg-mux-wb").textContent = ct.memToReg === 1 ? "RAM" : ct.memToReg === 2 ? "PC+4" : "ALU";

    // Highlight active blocks & wires per micro-step phase
    setWire("wire-pc-imem", ph === 0);
    setWire("wire-imem-ir", ph === 0);
    setWire("wire-ir-ctrl", ph === 1, true);
    setWire("wire-ir-reg", ph === 1);
    setWire("wire-ir-imm", ph === 1 || (ph === 2 && ct.aluSrc === 1));
    setWire("wire-reg-aluA", ph === 2);
    setWire("wire-reg-mux", ph === 2 && ct.aluSrc === 0);
    setWire("wire-mux-aluB", ph === 2);
    setWire("wire-pc-next", ph === 2 && (c.branchTaken || ct.branch));
    setWire("wire-alu-mem", ph === 3 && (ct.memRead || ct.memWrite));
    setWire("wire-reg-memW", ph === 3 && ct.memWrite);
    setWire("wire-alu-wb", ph === 4 && ct.regWrite && ct.memToReg === 0);
    setWire("wire-mem-wb", ph === 4 && ct.regWrite && ct.memToReg === 1);
    setWire("wire-wb-reg", ph === 4 && ct.regWrite && c.rd !== 0);

    setBlk("blk-pc", ph === 0 || ph === 4);
    setBlk("blk-imem", ph === 0);
    setBlk("blk-ir", ph === 0 || ph === 1);
    setBlk("blk-ctrl", ph === 1, true);
    setBlk("blk-regs", ph === 1 || (ph === 4 && ct.regWrite));
    setBlk("blk-imm", ph === 1 || (ph === 2 && ct.aluSrc === 1));
    setBlk("blk-mux-alu", ph === 2);
    setBlk("blk-alu", ph === 2);
    setBlk("blk-br", ph === 2 && (ct.branch || ct.jump));
    setBlk("blk-dmem", ph === 3 && (ct.memRead || ct.memWrite || ct.stackOp));
    setBlk("blk-mux-wb", ph === 4 && ct.regWrite);
}

function renderAluPanel(cpu) {
    const c = cpu.cur;
    const is8 = mode === "cpu8";
    const binFmt = (v) => is8
        ? fmtBin8(v)
        : (v >>> 0).toString(2).padStart(32, "0").replace(/(.{8})/g, "$1 ").trim();
    const digits = is8 ? 2 : 8;

    el("alu-a-hex").textContent = `${fmtHex(c.aluInA, digits)} (${c.aluInA >>> 0})`;
    el("alu-a-bin").textContent = binFmt(c.aluInA);
    el("alu-op-badge").textContent = c.aluOp;
    el("alu-b-hex").textContent = `${fmtHex(c.aluInB, digits)} (${c.aluInB >>> 0})`;
    el("alu-b-bin").textContent = binFmt(c.aluInB);
    el("alu-out-hex").textContent = `${fmtHex(c.aluOut, digits)} (${c.aluOut >>> 0})`;
    el("alu-out-bin").textContent = binFmt(c.aluOut);

    const flagsBox = el("flags-box");
    flagsBox.classList.toggle("hidden", !is8);
    if (is8) {
        for (const k of ["Z", "C", "N", "V"]) {
            const f = el(`flag-${k}`);
            f.textContent = `${k}:${cpu.flags[k] ? 1 : 0}`;
            f.classList.toggle("on", cpu.flags[k]);
        }
    }
}

function renderRegisters(cpu) {
    const grid = el("reg-grid");
    grid.innerHTML = "";
    const count = mode === "cpu8" ? 8 : 32;
    const names = mode === "cpu8" ? REG8_NAMES : ABI32_NAMES;
    const digits = mode === "cpu8" ? 2 : 8;

    for (let i = 0; i < count; i++) {
        const val = cpu.regs[i];
        const card = document.createElement("div");
        card.className = "reg-item" + (cpu.lastChangedReg === i ? " changed" : "");
        card.innerHTML = `
          <div class="reg-top"><span>${names[i]}</span><span>x${i}</span></div>
          <div class="reg-val">${fmtHex(val, digits)} <span class="muted">(${val >>> 0})</span></div>
          ${mode === "cpu8" ? `<div class="reg-bin">${fmtBin8(val)}</div>` : ""}
        `;
        grid.appendChild(card);
    }
}

function renderMemory(cpu) {
    const grid = el("mem-grid");
    grid.innerHTML = "";
    const limit = 256; // Show first 256 bytes cleanly
    const bytesPerInst = mode === "cpu8" ? 2 : 4;

    for (let base = 0; base < limit; base += 8) {
        const row = document.createElement("div");
        row.className = "mem-row";
        let html = `<span class="mem-addr">0x${base.toString(16).toUpperCase().padStart(2, "0")}:</span>`;
        for (let i = 0; i < 8; i++) {
            const addr = base + i;
            const b = cpu.ram[addr];
            const isPc = addr >= cpu.pc && addr < cpu.pc + bytesPerInst;
            const isRw = addr === cpu.lastMemAddr;
            const cls = isRw ? "mem-byte rw" : isPc ? "mem-byte pc" : "mem-byte";
            html += `<span class="${cls}">${b.toString(16).toUpperCase().padStart(2, "0")}</span>`;
        }
        row.innerHTML = html;
        grid.appendChild(row);
    }
}

function render() {
    const cpu = activeCpu();
    const digits = mode === "cpu8" ? 2 : 8;

    document.querySelectorAll(".pill").forEach((p) => {
        p.classList.toggle("active", !cpu.halted && Number(p.dataset.phase) === cpu.phase);
    });

    el("stat-cycle").textContent = String(cpu.cycle);
    el("stat-pc").textContent = fmtHex(cpu.pc, digits);
    el("stat-asm").textContent = cpu.halted ? "HALTED" : cpu.cur.asm;
    el("phase-explain").textContent = cpu.halted
        ? `Halted after ${cpu.cycle} cycles.`
        : PHASE_NOTES[cpu.phase];

    el("led-dec").textContent = String(cpu.ledValue);
    el("led-hex").textContent = `${fmtHex(cpu.ledValue, 2)} · ${fmtBin8(cpu.ledValue)}`;
    el("uart-out").textContent = cpu.uart || "(empty)";

    renderSchematic(cpu);
    renderAluPanel(cpu);
    renderRegisters(cpu);
    renderMemory(cpu);
}

// Event listeners
el("btn-mode-8").addEventListener("click", () => {
    mode = "cpu8";
    el("btn-mode-8").classList.add("active");
    el("btn-mode-32").classList.remove("active");
    populatePresets();
    loadEditorIntoCpu();
});

el("btn-mode-32").addEventListener("click", () => {
    mode = "rv32";
    el("btn-mode-32").classList.add("active");
    el("btn-mode-8").classList.remove("active");
    populatePresets();
    loadEditorIntoCpu();
});

el("preset-select").addEventListener("change", (e) => {
    const map = mode === "cpu8" ? CPU8_PRESETS : RV32_PRESETS;
    const item = map[e.target.value];
    el("code-editor").value = mode === "cpu8" ? item.code : item.hex;
    loadEditorIntoCpu();
});

el("btn-load").addEventListener("click", loadEditorIntoCpu);

el("file-hex").addEventListener("change", async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const text = await file.text();
    if (mode !== "rv32") {
        mode = "rv32";
        el("btn-mode-32").classList.add("active");
        el("btn-mode-8").classList.remove("active");
        populatePresets();
    }
    el("code-editor").value = text;
    loadEditorIntoCpu();
});

el("btn-micro").addEventListener("click", () => {
    stopAutoRun();
    activeCpu().microStep();
    render();
});

el("btn-step").addEventListener("click", () => {
    stopAutoRun();
    activeCpu().stepInstruction();
    render();
});

el("btn-reset").addEventListener("click", loadEditorIntoCpu);

el("btn-run").addEventListener("click", () => {
    if (runTimer) {
        stopAutoRun();
        return;
    }
    const hz = Number(el("speed-slider").value);
    const intervalMs = Math.max(40, Math.round(1000 / hz));
    el("btn-run").textContent = "Pause";
    runTimer = setInterval(() => {
        const cpu = activeCpu();
        if (cpu.halted) {
            stopAutoRun();
            render();
            return;
        }
        cpu.microStep();
        render();
    }, intervalMs);
});

populatePresets();
loadEditorIntoCpu();
