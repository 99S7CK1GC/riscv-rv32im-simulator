#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "cpu.h"

static void emit_uart_str(Bus *bus, const char *s, size_t len) {
    if (!bus || !s) return;
    for (size_t i = 0; i < len; i++) {
        bus_write8(bus, UART_TX_ADDR, (uint8_t)s[i]);
    }
}

void cpu_init(CPU *cpu, Bus *bus) {
    memset(cpu, 0, sizeof(CPU));
    cpu->bus = bus;
    cpu_reset(cpu, RAM_BASE);
}

void cpu_reset(CPU *cpu, uint32_t start_pc) {
    Bus *saved_bus = cpu->bus;
    bool saved_trace = cpu->trace_mode;
    bool saved_syscalls = cpu->enable_syscalls;
    uint32_t saved_bps[MAX_BREAKPOINTS];
    size_t saved_bp_count = cpu->breakpoint_count;
    memcpy(saved_bps, cpu->breakpoints, sizeof(saved_bps));

    memset(cpu, 0, sizeof(CPU));
    cpu->bus = saved_bus;
    cpu->pc = start_pc;
    cpu->regs[2] = RAM_BASE + RAM_SIZE; /* Default stack pointer at top of RAM */
    cpu->csr.misa = 0x40001100U;        /* RV32 + I + M */
    cpu->trace_mode = saved_trace;
    cpu->enable_syscalls = saved_syscalls ? saved_syscalls : true;
    cpu->breakpoint_count = saved_bp_count;
    memcpy(cpu->breakpoints, saved_bps, sizeof(saved_bps));

    if (cpu->bus) {
        bus_clear_fault(cpu->bus);
        cpu->bus->halt_requested = false;
        cpu->bus->exit_code = 0;
        cpu->bus->mtime = 0;
    }
}

static uint32_t execute_alu(AluOp op, uint32_t in_a, uint32_t in_b) {
    switch (op) {
        case ALU_ADD:   return in_a + in_b;
        case ALU_SUB:   return in_a - in_b;
        case ALU_SLL:   return in_a << (in_b & 0x1FU);
        case ALU_SLT:   return ((int32_t)in_a < (int32_t)in_b) ? 1U : 0U;
        case ALU_SLTU:  return (in_a < in_b) ? 1U : 0U;
        case ALU_XOR:   return in_a ^ in_b;
        case ALU_SRL:   return in_a >> (in_b & 0x1FU);
        case ALU_SRA: {
            uint32_t sh = in_b & 0x1FU;
            if (sh == 0U) return in_a;
            if (in_a & 0x80000000U) {
                return (in_a >> sh) | (~0U << (32U - sh));
            }
            return in_a >> sh;
        }
        case ALU_OR:    return in_a | in_b;
        case ALU_AND:   return in_a & in_b;
        case ALU_LUI:   return in_b;
        case ALU_AUIPC: return in_a + in_b;

        /* RV32M extension per RISC-V Unprivileged Specification */
        case ALU_MUL:
            return (uint32_t)((int32_t)in_a * (int32_t)in_b);
        case ALU_MULH: {
            int64_t prod = (int64_t)(int32_t)in_a * (int64_t)(int32_t)in_b;
            return (uint32_t)((uint64_t)prod >> 32);
        }
        case ALU_MULHSU: {
            int64_t prod = (int64_t)(int32_t)in_a * (int64_t)(uint64_t)in_b;
            return (uint32_t)((uint64_t)prod >> 32);
        }
        case ALU_MULHU: {
            uint64_t prod = (uint64_t)in_a * (uint64_t)in_b;
            return (uint32_t)(prod >> 32);
        }
        case ALU_DIV: {
            int32_t sa = (int32_t)in_a;
            int32_t sb = (int32_t)in_b;
            if (sb == 0) return 0xFFFFFFFFU;
            if (sa == INT32_MIN && sb == -1) return (uint32_t)INT32_MIN;
            return (uint32_t)(sa / sb);
        }
        case ALU_DIVU:
            return (in_b == 0U) ? 0xFFFFFFFFU : (in_a / in_b);
        case ALU_REM: {
            int32_t sa = (int32_t)in_a;
            int32_t sb = (int32_t)in_b;
            if (sb == 0) return in_a;
            if (sa == INT32_MIN && sb == -1) return 0U;
            return (uint32_t)(sa % sb);
        }
        case ALU_REMU:
            return (in_b == 0U) ? in_a : (in_a % in_b);
    }
    return 0;
}

static bool csr_read(const CPU *cpu, uint32_t addr, uint32_t *val) {
    switch (addr) {
        case CSR_MSTATUS:  *val = cpu->csr.mstatus; return true;
        case CSR_MISA:     *val = cpu->csr.misa; return true;
        case CSR_MTVEC:    *val = cpu->csr.mtvec; return true;
        case CSR_MSCRATCH: *val = cpu->csr.mscratch; return true;
        case CSR_MEPC:     *val = cpu->csr.mepc; return true;
        case CSR_MCAUSE:   *val = cpu->csr.mcause; return true;
        case CSR_MTVAL:    *val = cpu->csr.mtval; return true;
        case CSR_MHARTID:  *val = cpu->csr.mhartid; return true;
        case CSR_MCYCLE:
        case CSR_CYCLE:
        case CSR_TIME:
            *val = (uint32_t)(cpu->cycle_count & 0xFFFFFFFFULL);
            return true;
        case CSR_MCYCLEH:
        case CSR_CYCLEH:
        case CSR_TIMEH:
            *val = (uint32_t)((cpu->cycle_count >> 32) & 0xFFFFFFFFULL);
            return true;
        case CSR_MINSTRET:
        case CSR_INSTRET:
            *val = (uint32_t)(cpu->stats.inst_count & 0xFFFFFFFFULL);
            return true;
        case CSR_MINSTRETH:
        case CSR_INSTRETH:
            *val = (uint32_t)((cpu->stats.inst_count >> 32) & 0xFFFFFFFFULL);
            return true;
        default:
            return false;
    }
}

static bool csr_write(CPU *cpu, uint32_t addr, uint32_t val) {
    switch (addr) {
        case CSR_MSTATUS:  cpu->csr.mstatus = val; return true;
        case CSR_MTVEC:    cpu->csr.mtvec = val; return true;
        case CSR_MSCRATCH: cpu->csr.mscratch = val; return true;
        case CSR_MEPC:     cpu->csr.mepc = val; return true;
        case CSR_MCAUSE:   cpu->csr.mcause = val; return true;
        case CSR_MTVAL:    cpu->csr.mtval = val; return true;
        case CSR_MISA:
        case CSR_MHARTID:
        case CSR_CYCLE:
        case CSR_TIME:
        case CSR_INSTRET:
        case CSR_CYCLEH:
        case CSR_TIMEH:
        case CSR_INSTRETH:
            return true; /* Read-only CSRs ignore writes or trap in full priv spec */
        default:
            return false;
    }
}

static bool cpu_take_trap(CPU *cpu, uint32_t pc, uint32_t cause, uint32_t tval) {
    cpu->stats.traps++;
    cpu->csr.mepc = pc;
    cpu->csr.mcause = cause;
    cpu->csr.mtval = tval;
    if (cpu->csr.mtvec != 0U) {
        cpu->pc = cpu->csr.mtvec & ~3U;
        cpu->trap_occurred = true;
        cpu->cycle_count++;
        if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
        return true;
    }
    cpu->halted = true;
    cpu->exit_code = (int32_t)cause;
    return false;
}

static bool handle_ecall(CPU *cpu, uint32_t current_pc) {
    if (cpu->enable_syscalls && cpu->csr.mtvec == 0U) {
        uint32_t syscall_id = cpu->regs[17]; /* a7 */
        uint32_t a0 = cpu->regs[10];
        uint32_t a1 = cpu->regs[11];
        uint32_t a2 = cpu->regs[12];

        switch (syscall_id) {
            case 1U: { /* print_int(a0) */
                char buf[32];
                int n = snprintf(buf, sizeof(buf), "%d", (int32_t)a0);
                if (n > 0) emit_uart_str(cpu->bus, buf, (size_t)n);
                cpu->pc = current_pc + 4U;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
                return true;
            }
            case 4U: { /* print_string(a0) */
                for (size_t i = 0; i < 4096U; i++) {
                    uint8_t ch = bus_read8(cpu->bus, a0 + (uint32_t)i);
                    if (cpu->bus->last_fault != BUS_FAULT_NONE || ch == 0U) break;
                    bus_write8(cpu->bus, UART_TX_ADDR, ch);
                }
                cpu->pc = current_pc + 4U;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
                return true;
            }
            case 11U: { /* print_char(a0) */
                bus_write8(cpu->bus, UART_TX_ADDR, (uint8_t)(a0 & 0xFFU));
                cpu->pc = current_pc + 4U;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
                return true;
            }
            case 64U: { /* Linux write(fd=a0, buf=a1, len=a2) */
                if (a0 == 1U || a0 == 2U) {
                    uint32_t written = 0;
                    for (uint32_t i = 0; i < a2 && i < 65536U; i++) {
                        uint8_t ch = bus_read8(cpu->bus, a1 + i);
                        if (cpu->bus->last_fault != BUS_FAULT_NONE) break;
                        bus_write8(cpu->bus, UART_TX_ADDR, ch);
                        written++;
                    }
                    cpu->regs[10] = written;
                } else {
                    cpu->regs[10] = 0xFFFFFFFFU;
                }
                cpu->pc = current_pc + 4U;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
                return true;
            }
            case 10U: /* RARS exit */
                cpu->halted = true;
                cpu->exit_code = 0;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                return false;
            case 93U: /* Linux exit(a0) */
                cpu->halted = true;
                cpu->exit_code = (int32_t)a0;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                return false;
            case 0U: /* Bare-metal halt */
                cpu->halted = true;
                cpu->exit_code = 0;
                cpu->cycle_count++;
                cpu->stats.inst_count++;
                return false;
            default:
                break;
        }
    }
    return cpu_take_trap(cpu, current_pc, CAUSE_ECALL_MMODE, 0U);
}

bool cpu_step(CPU *cpu) {
    if (!cpu || !cpu->bus) return false;
    if (cpu->halted || cpu->bus->halt_requested) {
        cpu->halted = true;
        if (cpu->bus->halt_requested) {
            cpu->exit_code = cpu->bus->exit_code;
        }
        return false;
    }

    cpu->trap_occurred = false;
    bus_clear_fault(cpu->bus);

    uint32_t current_pc = cpu->pc;

    /* 1. FETCH */
    uint32_t raw_inst = bus_read32(cpu->bus, current_pc);
    if (cpu->bus->last_fault != BUS_FAULT_NONE) {
        fprintf(stderr, "Fetch fault at PC=0x%08X\n", current_pc);
        return cpu_take_trap(cpu, current_pc, CAUSE_LOAD_FAULT, current_pc);
    }

    if (raw_inst == 0x00000000U) {
        cpu->halted = true;
        return false;
    }

    /* 2. DECODE */
    DecodedInst dec;
    decode_instruction(raw_inst, current_pc, &dec);
    if (!dec.valid) {
        fprintf(stderr, "Illegal instruction 0x%08X at PC=0x%08X\n", raw_inst, current_pc);
        return cpu_take_trap(cpu, current_pc, CAUSE_ILLEGAL_INST, raw_inst);
    }

    if (dec.ctrl.is_ecall) {
        if (cpu->trace_mode) {
            printf("[Cycle %04" PRIu64 "] PC:0x%08X  Inst:0x%08X  ecall (a7=%u, a0=0x%X)\n",
                   (uint64_t)(cpu->cycle_count + 1U), current_pc, raw_inst, cpu->regs[17], cpu->regs[10]);
        }
        return handle_ecall(cpu, current_pc);
    }

    if (dec.ctrl.is_ebreak) {
        if (cpu->trace_mode) {
            printf("[Cycle %04" PRIu64 "] PC:0x%08X  Inst:0x%08X  ebreak\n",
                   (uint64_t)(cpu->cycle_count + 1U), current_pc, raw_inst);
        }
        cpu->stats.inst_count++;
        cpu->cycle_count++;
        cpu->pc = current_pc + 4U;
        cpu->debug_break = true;
        if (cpu->csr.mtvec != 0U) {
            return cpu_take_trap(cpu, current_pc, CAUSE_BREAKPOINT, current_pc);
        }
        return false;
    }

    if (dec.ctrl.is_mret) {
        cpu->pc = cpu->csr.mepc;
        cpu->stats.inst_count++;
        cpu->cycle_count++;
        if (cpu->bus) cpu->bus->mtime = cpu->cycle_count;
        return true;
    }

    uint32_t rdata1 = cpu->regs[dec.rs1];
    uint32_t rdata2 = cpu->regs[dec.rs2];
    uint32_t next_pc = current_pc + 4U;

    /* 3. EXECUTE */
    uint32_t alu_in_a = (dec.opcode == OPCODE_AUIPC) ? current_pc : rdata1;
    uint32_t alu_in_b = (dec.ctrl.alusrc == 1U) ? (uint32_t)dec.imm : rdata2;
    uint32_t alu_out = execute_alu(dec.ctrl.alu_op, alu_in_a, alu_in_b);
    if (dec.ctrl.is_mul_div) {
        cpu->stats.mul_div_ops++;
    }

    /* CSR execution */
    uint32_t csr_old = 0U;
    if (dec.ctrl.is_csr) {
        if (!csr_read(cpu, dec.csr, &csr_old)) {
            return cpu_take_trap(cpu, current_pc, CAUSE_ILLEGAL_INST, raw_inst);
        }
        uint32_t src = (dec.funct3 & 0x4U) ? dec.rs1 : rdata1;
        uint32_t new_val = csr_old;
        bool write_csr = true;
        switch (dec.funct3 & 0x3U) {
            case 0x1U: new_val = src; break;                 /* CSRRW / CSRRWI */
            case 0x2U:
                new_val = csr_old | src;
                write_csr = (dec.rs1 != 0U);
                break;                                       /* CSRRS / CSRRSI */
            case 0x3U:
                new_val = csr_old & ~src;
                write_csr = (dec.rs1 != 0U);
                break;                                       /* CSRRC / CSRRCI */
            default:
                break;
        }
        if (write_csr) {
            csr_write(cpu, dec.csr, new_val);
        }
    }

    /* Branches */
    bool take_branch = false;
    if (dec.ctrl.branch) {
        cpu->stats.branches++;
        switch (dec.funct3) {
            case 0x0U: take_branch = (rdata1 == rdata2); break;
            case 0x1U: take_branch = (rdata1 != rdata2); break;
            case 0x4U: take_branch = ((int32_t)rdata1 < (int32_t)rdata2); break;
            case 0x5U: take_branch = ((int32_t)rdata1 >= (int32_t)rdata2); break;
            case 0x6U: take_branch = (rdata1 < rdata2); break;
            case 0x7U: take_branch = (rdata1 >= rdata2); break;
            default: break;
        }
        if (take_branch) {
            cpu->stats.branches_taken++;
            next_pc = current_pc + (uint32_t)dec.imm;
        }
    }

    /* Jumps */
    if (dec.opcode == OPCODE_JAL) {
        cpu->stats.jumps++;
        next_pc = current_pc + (uint32_t)dec.imm;
    } else if (dec.opcode == OPCODE_JALR) {
        cpu->stats.jumps++;
        next_pc = (rdata1 + (uint32_t)dec.imm) & ~1U;
    }

    /* 4. MEMORY */
    uint32_t mem_rdata = 0U;
    if (dec.ctrl.mem_read) {
        cpu->stats.mem_reads++;
        switch (dec.funct3) {
            case 0x0U: mem_rdata = (uint32_t)sign_extend(bus_read8(cpu->bus, alu_out), 8); break;
            case 0x1U: mem_rdata = (uint32_t)sign_extend(bus_read16(cpu->bus, alu_out), 16); break;
            case 0x2U: mem_rdata = bus_read32(cpu->bus, alu_out); break;
            case 0x4U: mem_rdata = (uint32_t)bus_read8(cpu->bus, alu_out); break;
            case 0x5U: mem_rdata = (uint32_t)bus_read16(cpu->bus, alu_out); break;
            default: break;
        }
        if (cpu->bus->last_fault != BUS_FAULT_NONE) {
            uint32_t cause = (cpu->bus->last_fault == BUS_FAULT_MISALIGNED)
                                 ? CAUSE_LOAD_MISALIGNED
                                 : CAUSE_LOAD_FAULT;
            return cpu_take_trap(cpu, current_pc, cause, cpu->bus->fault_addr);
        }
    }

    if (dec.ctrl.mem_write) {
        cpu->stats.mem_writes++;
        switch (dec.funct3) {
            case 0x0U: bus_write8(cpu->bus, alu_out, (uint8_t)(rdata2 & 0xFFU)); break;
            case 0x1U: bus_write16(cpu->bus, alu_out, (uint16_t)(rdata2 & 0xFFFFU)); break;
            case 0x2U: bus_write32(cpu->bus, alu_out, rdata2); break;
            default: break;
        }
        if (cpu->bus->last_fault != BUS_FAULT_NONE) {
            uint32_t cause = (cpu->bus->last_fault == BUS_FAULT_MISALIGNED)
                                 ? CAUSE_STORE_MISALIGNED
                                 : CAUSE_STORE_FAULT;
            return cpu_take_trap(cpu, current_pc, cause, cpu->bus->fault_addr);
        }
    }

    /* 5. WRITE-BACK */
    uint32_t wb_val = 0U;
    if (dec.ctrl.reg_write && dec.rd != 0U) {
        if (dec.ctrl.mem_to_reg == 0U) {
            wb_val = alu_out;
        } else if (dec.ctrl.mem_to_reg == 1U) {
            wb_val = mem_rdata;
        } else if (dec.ctrl.mem_to_reg == 2U) {
            wb_val = current_pc + 4U;
        } else if (dec.ctrl.mem_to_reg == 3U) {
            wb_val = csr_old;
        }
        cpu->regs[dec.rd] = wb_val;
    }
    cpu->regs[0] = 0U;

    if (cpu->trace_mode) {
        printf("[Cycle %04" PRIu64 "] PC:0x%08X  Inst:0x%08X  %-28s",
               (uint64_t)(cpu->cycle_count + 1U), current_pc, raw_inst, dec.disasm);
        if (dec.ctrl.reg_write && dec.rd != 0U) {
            printf(" | %s <= 0x%08X", ABI_REG_NAMES[dec.rd], wb_val);
        }
        if (take_branch) {
            printf(" | [BRANCH -> 0x%08X]", next_pc);
        }
        printf("\n");
    }

    cpu->pc = next_pc;
    cpu->cycle_count++;
    cpu->stats.inst_count++;
    cpu->bus->mtime = cpu->cycle_count;

    if (cpu->bus->halt_requested) {
        cpu->halted = true;
        cpu->exit_code = cpu->bus->exit_code;
    }

    return true;
}

void cpu_run(CPU *cpu, uint64_t max_cycles) {
    if (!cpu) return;
    bool skip_bp_once = cpu->debug_break;
    cpu->debug_break = false;
    uint64_t start_cycles = cpu->cycle_count;

    while (!cpu->halted) {
        if (!skip_bp_once && cpu_has_breakpoint(cpu, cpu->pc)) {
            cpu->debug_break = true;
            break;
        }
        skip_bp_once = false;

        if (max_cycles > 0ULL && (cpu->cycle_count - start_cycles) >= max_cycles) {
            break;
        }
        if (!cpu_step(cpu)) {
            break;
        }
    }
}

bool cpu_add_breakpoint(CPU *cpu, uint32_t addr) {
    if (!cpu) return false;
    if (cpu_has_breakpoint(cpu, addr)) return true;
    if (cpu->breakpoint_count >= MAX_BREAKPOINTS) return false;
    cpu->breakpoints[cpu->breakpoint_count++] = addr;
    return true;
}

bool cpu_remove_breakpoint(CPU *cpu, uint32_t addr) {
    if (!cpu) return false;
    for (size_t i = 0; i < cpu->breakpoint_count; i++) {
        if (cpu->breakpoints[i] == addr) {
            cpu->breakpoints[i] = cpu->breakpoints[cpu->breakpoint_count - 1];
            cpu->breakpoint_count--;
            return true;
        }
    }
    return false;
}

bool cpu_has_breakpoint(const CPU *cpu, uint32_t addr) {
    if (!cpu) return false;
    for (size_t i = 0; i < cpu->breakpoint_count; i++) {
        if (cpu->breakpoints[i] == addr) return true;
    }
    return false;
}

void cpu_dump_registers(const CPU *cpu) {
    printf("\n============================= REGISTER DUMP =============================\n");
    printf("PC: 0x%08X  |  Cycles: %" PRIu64 "  |  Halted: %s (exit=%d)\n",
           cpu->pc, cpu->cycle_count, cpu->halted ? "yes" : "no", cpu->exit_code);
    printf("-------------------------------------------------------------------------\n");
    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 8; col++) {
            int idx = row * 8 + col;
            printf("x%02d(%-4s):%08X ", idx, ABI_REG_NAMES[idx], cpu->regs[idx]);
        }
        printf("\n");
    }
    printf("=========================================================================\n\n");
}

void cpu_dump_csrs(const CPU *cpu) {
    printf("\n============================== CSR DUMP =================================\n");
    printf("mstatus : 0x%08X  misa    : 0x%08X  mtvec   : 0x%08X\n",
           cpu->csr.mstatus, cpu->csr.misa, cpu->csr.mtvec);
    printf("mscratch: 0x%08X  mepc    : 0x%08X  mcause  : 0x%08X\n",
           cpu->csr.mscratch, cpu->csr.mepc, cpu->csr.mcause);
    printf("mtval   : 0x%08X  mhartid : 0x%08X  cycle   : %" PRIu64 "\n",
           cpu->csr.mtval, cpu->csr.mhartid, cpu->cycle_count);
    printf("=========================================================================\n\n");
}

void cpu_dump_stats(const CPU *cpu) {
    double cpi = cpu->stats.inst_count > 0
                     ? (double)cpu->cycle_count / (double)cpu->stats.inst_count
                     : 0.0;
    printf("\n============================ EXECUTION STATS ============================\n");
    printf("Cycles      : %" PRIu64 "\n", cpu->cycle_count);
    printf("Instructions: %" PRIu64 " (CPI: %.2f)\n", cpu->stats.inst_count, cpi);
    printf("Branches    : %" PRIu64 " (Taken: %" PRIu64 ")\n",
           cpu->stats.branches, cpu->stats.branches_taken);
    printf("Jumps       : %" PRIu64 "\n", cpu->stats.jumps);
    printf("Mem Reads   : %" PRIu64 "  |  Mem Writes: %" PRIu64 "\n",
           cpu->stats.mem_reads, cpu->stats.mem_writes);
    printf("RV32M Ops   : %" PRIu64 "  |  Traps     : %" PRIu64 "\n",
           cpu->stats.mul_div_ops, cpu->stats.traps);
    printf("=========================================================================\n\n");
}
