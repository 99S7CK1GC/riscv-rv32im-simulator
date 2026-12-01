#include <stdio.h>
#include <string.h>
#include "cpu.h"

void cpu_init(CPU *cpu, Bus *bus) {
    memset(cpu, 0, sizeof(CPU));
    cpu->bus = bus;
    cpu->pc = 0x00000000;
    cpu->halted = false;
    cpu->cycle_count = 0;
    cpu->trace_mode = false;
}

void cpu_reset(CPU *cpu, uint32_t start_pc) {
    memset(cpu->regs, 0, sizeof(cpu->regs));
    cpu->pc = start_pc;
    cpu->halted = false;
    cpu->cycle_count = 0;
}

static uint32_t execute_alu(const char *op, uint32_t in_a, uint32_t in_b) {
    if (strcmp(op, "ADD") == 0)   return in_a + in_b;
    if (strcmp(op, "SUB") == 0)   return in_a - in_b;
    if (strcmp(op, "SLL") == 0)   return in_a << (in_b & 0x1F);
    if (strcmp(op, "SLT") == 0)   return ((int32_t)in_a < (int32_t)in_b) ? 1 : 0;
    if (strcmp(op, "SLTU") == 0)  return (in_a < in_b) ? 1 : 0;
    if (strcmp(op, "XOR") == 0)   return in_a ^ in_b;
    if (strcmp(op, "SRL") == 0)   return in_a >> (in_b & 0x1F);
    if (strcmp(op, "SRA") == 0)   return (uint32_t)(((int32_t)in_a) >> (in_b & 0x1F));
    if (strcmp(op, "OR") == 0)    return in_a | in_b;
    if (strcmp(op, "AND") == 0)   return in_a & in_b;
    if (strcmp(op, "LUI") == 0)   return in_b;
    return 0;
}

bool cpu_step(CPU *cpu) {
    if (cpu->halted || cpu->bus->halt_requested) {
        cpu->halted = true;
        return false;
    }

    uint32_t current_pc = cpu->pc;

    // 1. FETCH
    uint32_t raw_inst = bus_read32(cpu->bus, current_pc);

    // Halt if all zeroes or ecall
    if (raw_inst == 0x00000000 || raw_inst == 0x00000073) {
        cpu->halted = true;
        return false;
    }

    // 2. DECODE
    DecodedInst dec;
    decode_instruction(raw_inst, current_pc, &dec);

    uint32_t rdata1 = cpu->regs[dec.rs1];
    uint32_t rdata2 = cpu->regs[dec.rs2];
    uint32_t next_pc = current_pc + 4;

    // 3. EXECUTE
    uint32_t alu_in_a = (dec.opcode == OPCODE_AUIPC) ? current_pc : rdata1;
    uint32_t alu_in_b = (dec.ctrl.alusrc == 1) ? (uint32_t)dec.imm : rdata2;
    uint32_t alu_out = 0;

    if (dec.opcode == OPCODE_AUIPC) {
        alu_out = current_pc + dec.imm;
    } else {
        alu_out = execute_alu(dec.ctrl.alu_op, alu_in_a, alu_in_b);
    }

    // Evaluate Branches
    bool take_branch = false;
    if (dec.ctrl.branch) {
        switch (dec.funct3) {
            case 0x0: take_branch = (rdata1 == rdata2); break;                  // BEQ
            case 0x1: take_branch = (rdata1 != rdata2); break;                  // BNE
            case 0x4: take_branch = ((int32_t)rdata1 < (int32_t)rdata2); break; // BLT
            case 0x5: take_branch = ((int32_t)rdata1 >= (int32_t)rdata2); break;// BGE
            case 0x6: take_branch = (rdata1 < rdata2); break;                   // BLTU
            case 0x7: take_branch = (rdata1 >= rdata2); break;                  // BGEU
            default: break;
        }
        if (take_branch) {
            next_pc = current_pc + dec.imm;
        }
    }

    // Evaluate Jumps
    if (dec.opcode == OPCODE_JAL) {
        next_pc = current_pc + dec.imm;
    } else if (dec.opcode == OPCODE_JALR) {
        next_pc = (rdata1 + dec.imm) & ~1; // Bit 0 masked out per specification
    }

    // 4. MEMORY
    uint32_t mem_rdata = 0;
    if (dec.ctrl.mem_read) {
        switch (dec.funct3) {
            case 0x0: mem_rdata = (uint32_t)sign_extend((int32_t)bus_read8(cpu->bus, alu_out), 8); break;   // LB
            case 0x1: mem_rdata = (uint32_t)sign_extend((int32_t)bus_read16(cpu->bus, alu_out), 16); break;// LH
            case 0x2: mem_rdata = bus_read32(cpu->bus, alu_out); break;                                     // LW
            case 0x4: mem_rdata = (uint32_t)bus_read8(cpu->bus, alu_out); break;                            // LBU
            case 0x5: mem_rdata = (uint32_t)bus_read16(cpu->bus, alu_out); break;                           // LHU
            default: break;
        }
    }

    if (dec.ctrl.mem_write) {
        switch (dec.funct3) {
            case 0x0: bus_write8(cpu->bus, alu_out, (uint8_t)(rdata2 & 0xFF)); break;        // SB
            case 0x1: bus_write16(cpu->bus, alu_out, (uint16_t)(rdata2 & 0xFFFF)); break;    // SH
            case 0x2: bus_write32(cpu->bus, alu_out, rdata2); break;                         // SW
            default: break;
        }
    }

    // 5. WRITE-BACK
    uint32_t wb_val = 0;
    if (dec.ctrl.reg_write && dec.rd != 0) {
        if (dec.ctrl.mem_to_reg == 0) {
            wb_val = alu_out;
        } else if (dec.ctrl.mem_to_reg == 1) {
            wb_val = mem_rdata;
        } else if (dec.ctrl.mem_to_reg == 2) {
            wb_val = current_pc + 4; // Return address
        }
        cpu->regs[dec.rd] = wb_val;
    }

    // Enforce invariant: x0 is ALWAYS 0
    cpu->regs[0] = 0;

    // Trace printing
    if (cpu->trace_mode) {
        printf("[Cycle %04lu] PC:0x%08X  Inst:0x%08X  %-28s",
               cpu->cycle_count + 1, current_pc, raw_inst, dec.disasm);
        if (dec.ctrl.reg_write && dec.rd != 0) {
            printf(" | %s <= 0x%08X", ABI_REG_NAMES[dec.rd], wb_val);
        }
        if (take_branch) {
            printf(" | [BRANCH TAKEN -> 0x%08X]", next_pc);
        }
        printf("\n");
    }

    cpu->pc = next_pc;
    cpu->cycle_count++;
    return true;
}

void cpu_run(CPU *cpu, uint64_t max_cycles) {
    while (!cpu->halted) {
        if (max_cycles > 0 && cpu->cycle_count >= max_cycles) {
            break;
        }
        if (!cpu_step(cpu)) {
            break;
        }
    }
}

void cpu_dump_registers(const CPU *cpu) {
    printf("\n============================= REGISTER DUMP =============================\n");
    printf("PC: 0x%08X  |  Total Cycles: %lu\n", cpu->pc, cpu->cycle_count);
    printf("-------------------------------------------------------------------------\n");
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 8; col++) {
            int idx = row * 8 + col;
            printf("x%02d(%s):%08X ", idx, ABI_REG_NAMES[idx], cpu->regs[idx]);
        }
        printf("\n");
    }
    printf("=========================================================================\n\n");
}
