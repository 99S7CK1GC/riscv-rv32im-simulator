#include <stdio.h>
#include <string.h>
#include "instruction.h"

const char *ABI_REG_NAMES[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0",   "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6",   "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8",   "s9", "s10","s11","t3", "t4", "t5", "t6"
};

int32_t sign_extend(uint32_t val, int bits) {
    if (bits <= 0 || bits >= 32) {
        return (int32_t)val;
    }
    uint32_t mask = (1U << bits) - 1U;
    uint32_t sign_bit = 1U << (bits - 1);
    uint32_t masked = val & mask;
    if (masked & sign_bit) {
        return (int32_t)(masked | ~mask);
    }
    return (int32_t)masked;
}

static const char *csr_name(uint32_t csr) {
    switch (csr) {
        case 0x300: return "mstatus";
        case 0x301: return "misa";
        case 0x305: return "mtvec";
        case 0x340: return "mscratch";
        case 0x341: return "mepc";
        case 0x342: return "mcause";
        case 0x343: return "mtval";
        case 0xB00: return "mcycle";
        case 0xB02: return "minstret";
        case 0xC00: return "cycle";
        case 0xC01: return "time";
        case 0xC02: return "instret";
        case 0xF14: return "mhartid";
        default:    return NULL;
    }
}

void decode_instruction(uint32_t raw, uint32_t pc, DecodedInst *dec) {
    memset(dec, 0, sizeof(DecodedInst));
    dec->raw    = raw;
    dec->opcode = raw & 0x7FU;
    dec->rd     = (raw >> 7) & 0x1FU;
    dec->funct3 = (raw >> 12) & 0x07U;
    dec->rs1    = (raw >> 15) & 0x1FU;
    dec->rs2    = (raw >> 20) & 0x1FU;
    dec->funct7 = (raw >> 25) & 0x7FU;
    dec->csr    = (raw >> 20) & 0xFFFU;
    dec->ctrl.alu_op = ALU_ADD;
    dec->format = FMT_UNKNOWN;
    dec->valid = false;
    snprintf(dec->disasm, sizeof(dec->disasm), "illegal (0x%08X)", raw);

    switch (dec->opcode) {
        case OPCODE_R: {
            dec->format = FMT_R;
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 0;
            dec->ctrl.mem_to_reg = 0;

            if (dec->funct7 == 0x01U) {
                /* RV32M extension */
                dec->ctrl.is_mul_div = true;
                static const AluOp m_ops[8] = {
                    ALU_MUL, ALU_MULH, ALU_MULHSU, ALU_MULHU,
                    ALU_DIV, ALU_DIVU, ALU_REM, ALU_REMU
                };
                static const char *m_names[8] = {
                    "mul", "mulh", "mulhsu", "mulhu",
                    "div", "divu", "rem", "remu"
                };
                dec->ctrl.alu_op = m_ops[dec->funct3];
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, %s",
                         m_names[dec->funct3],
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
                break;
            }

            if (dec->funct3 == 0x0U && dec->funct7 == 0x20U) {
                dec->ctrl.alu_op = ALU_SUB;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "sub %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x5U && dec->funct7 == 0x20U) {
                dec->ctrl.alu_op = ALU_SRA;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "sra %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct7 == 0x00U) {
                static const AluOp r_ops[8] = {
                    ALU_ADD, ALU_SLL, ALU_SLT, ALU_SLTU,
                    ALU_XOR, ALU_SRL, ALU_OR, ALU_AND
                };
                static const char *r_names[8] = {
                    "add", "sll", "slt", "sltu",
                    "xor", "srl", "or", "and"
                };
                dec->ctrl.alu_op = r_ops[dec->funct3];
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, %s",
                         r_names[dec->funct3],
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            }
            break;
        }

        case OPCODE_IMM: {
            dec->format = FMT_I;
            dec->imm = sign_extend(raw >> 20, 12);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.mem_to_reg = 0;
            uint32_t shamt = (raw >> 20) & 0x1FU;

            if (dec->funct3 == 0x0U) {
                dec->ctrl.alu_op = ALU_ADD;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "addi %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x2U) {
                dec->ctrl.alu_op = ALU_SLT;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "slti %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x3U) {
                dec->ctrl.alu_op = ALU_SLTU;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "sltiu %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x4U) {
                dec->ctrl.alu_op = ALU_XOR;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "xori %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x6U) {
                dec->ctrl.alu_op = ALU_OR;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "ori %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x7U) {
                dec->ctrl.alu_op = ALU_AND;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "andi %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x1U && dec->funct7 == 0x00U) {
                dec->ctrl.alu_op = ALU_SLL;
                dec->imm = (int32_t)shamt;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "slli %s, %s, %u",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
            } else if (dec->funct3 == 0x5U) {
                dec->imm = (int32_t)shamt;
                if (dec->funct7 == 0x20U) {
                    dec->ctrl.alu_op = ALU_SRA;
                    dec->valid = true;
                    snprintf(dec->disasm, sizeof(dec->disasm), "srai %s, %s, %u",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
                } else if (dec->funct7 == 0x00U) {
                    dec->ctrl.alu_op = ALU_SRL;
                    dec->valid = true;
                    snprintf(dec->disasm, sizeof(dec->disasm), "srli %s, %s, %u",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
                }
            }
            break;
        }

        case OPCODE_LOAD: {
            dec->format = FMT_I;
            dec->imm = sign_extend(raw >> 20, 12);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = ALU_ADD;
            dec->ctrl.mem_read = true;
            dec->ctrl.mem_to_reg = 1;

            const char *lname = NULL;
            if (dec->funct3 == 0x0U) lname = "lb";
            else if (dec->funct3 == 0x1U) lname = "lh";
            else if (dec->funct3 == 0x2U) lname = "lw";
            else if (dec->funct3 == 0x4U) lname = "lbu";
            else if (dec->funct3 == 0x5U) lname = "lhu";

            if (lname) {
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %d(%s)",
                         lname, ABI_REG_NAMES[dec->rd], dec->imm, ABI_REG_NAMES[dec->rs1]);
            }
            break;
        }

        case OPCODE_STORE: {
            dec->format = FMT_S;
            uint32_t raw_imm = ((raw >> 25) << 5) | ((raw >> 7) & 0x1FU);
            dec->imm = sign_extend(raw_imm, 12);
            dec->ctrl.reg_write = false;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = ALU_ADD;
            dec->ctrl.mem_write = true;

            const char *sname = NULL;
            if (dec->funct3 == 0x0U) sname = "sb";
            else if (dec->funct3 == 0x1U) sname = "sh";
            else if (dec->funct3 == 0x2U) sname = "sw";

            if (sname) {
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %d(%s)",
                         sname, ABI_REG_NAMES[dec->rs2], dec->imm, ABI_REG_NAMES[dec->rs1]);
            }
            break;
        }

        case OPCODE_BRANCH: {
            dec->format = FMT_B;
            uint32_t raw_imm = (((raw >> 31) & 1U) << 12) |
                               (((raw >> 7) & 1U) << 11) |
                               (((raw >> 25) & 0x3FU) << 5) |
                               (((raw >> 8) & 0x0FU) << 1);
            dec->imm = sign_extend(raw_imm, 13);
            dec->ctrl.branch = true;
            dec->ctrl.alusrc = 0;

            const char *bname = NULL;
            if (dec->funct3 == 0x0U) bname = "beq";
            else if (dec->funct3 == 0x1U) bname = "bne";
            else if (dec->funct3 == 0x4U) bname = "blt";
            else if (dec->funct3 == 0x5U) bname = "bge";
            else if (dec->funct3 == 0x6U) bname = "bltu";
            else if (dec->funct3 == 0x7U) bname = "bgeu";

            if (bname) {
                dec->valid = true;
                uint32_t target = pc + (uint32_t)dec->imm;
                snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, 0x%X",
                         bname, ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2], target);
            }
            break;
        }

        case OPCODE_LUI: {
            dec->format = FMT_U;
            dec->imm = (int32_t)(raw & 0xFFFFF000U);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = ALU_LUI;
            dec->ctrl.mem_to_reg = 0;
            dec->valid = true;
            snprintf(dec->disasm, sizeof(dec->disasm), "lui %s, 0x%X",
                     ABI_REG_NAMES[dec->rd], ((uint32_t)dec->imm) >> 12);
            break;
        }

        case OPCODE_AUIPC: {
            dec->format = FMT_U;
            dec->imm = (int32_t)(raw & 0xFFFFF000U);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = ALU_AUIPC;
            dec->ctrl.mem_to_reg = 0;
            dec->valid = true;
            snprintf(dec->disasm, sizeof(dec->disasm), "auipc %s, 0x%X",
                     ABI_REG_NAMES[dec->rd], ((uint32_t)dec->imm) >> 12);
            break;
        }

        case OPCODE_JAL: {
            dec->format = FMT_J;
            uint32_t raw_imm = (((raw >> 31) & 1U) << 20) |
                               (((raw >> 12) & 0xFFU) << 12) |
                               (((raw >> 20) & 1U) << 11) |
                               (((raw >> 21) & 0x3FFU) << 1);
            dec->imm = sign_extend(raw_imm, 21);
            dec->ctrl.reg_write = true;
            dec->ctrl.jump = true;
            dec->ctrl.mem_to_reg = 2;
            dec->valid = true;
            uint32_t target = pc + (uint32_t)dec->imm;
            snprintf(dec->disasm, sizeof(dec->disasm), "jal %s, 0x%X",
                     ABI_REG_NAMES[dec->rd], target);
            break;
        }

        case OPCODE_JALR: {
            if (dec->funct3 == 0x0U) {
                dec->format = FMT_I;
                dec->imm = sign_extend(raw >> 20, 12);
                dec->ctrl.reg_write = true;
                dec->ctrl.jump = true;
                dec->ctrl.alusrc = 1;
                dec->ctrl.alu_op = ALU_ADD;
                dec->ctrl.mem_to_reg = 2;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "jalr %s, %d(%s)",
                         ABI_REG_NAMES[dec->rd], dec->imm, ABI_REG_NAMES[dec->rs1]);
            }
            break;
        }

        case OPCODE_MISC_MEM: {
            if (dec->funct3 == 0x0U || dec->funct3 == 0x1U) {
                dec->format = FMT_I;
                dec->ctrl.is_fence = true;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm),
                         dec->funct3 == 0x1U ? "fence.i" : "fence");
            }
            break;
        }

        case OPCODE_SYSTEM: {
            dec->format = FMT_SYSTEM;
            if (raw == 0x00000073U) {
                dec->ctrl.is_ecall = true;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "ecall");
            } else if (raw == 0x00100073U) {
                dec->ctrl.is_ebreak = true;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "ebreak");
            } else if (raw == 0x30200073U) {
                dec->ctrl.is_mret = true;
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "mret");
            } else if (raw == 0x10500073U) {
                dec->valid = true;
                snprintf(dec->disasm, sizeof(dec->disasm), "wfi");
            } else if (dec->funct3 == 0x1U || dec->funct3 == 0x2U || dec->funct3 == 0x3U ||
                       dec->funct3 == 0x5U || dec->funct3 == 0x6U || dec->funct3 == 0x7U) {
                dec->ctrl.is_csr = true;
                dec->ctrl.reg_write = true;
                dec->ctrl.mem_to_reg = 3;
                dec->valid = true;
                const char *cname = csr_name(dec->csr);
                static const char *cops[8] = {
                    NULL, "csrrw", "csrrs", "csrrc", NULL, "csrrwi", "csrrsi", "csrrci"
                };
                if (dec->funct3 & 0x4U) {
                    if (cname) {
                        snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, %u",
                                 cops[dec->funct3], ABI_REG_NAMES[dec->rd], cname, dec->rs1);
                    } else {
                        snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, 0x%03X, %u",
                                 cops[dec->funct3], ABI_REG_NAMES[dec->rd], dec->csr, dec->rs1);
                    }
                } else {
                    if (cname) {
                        snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, %s",
                                 cops[dec->funct3], ABI_REG_NAMES[dec->rd], cname, ABI_REG_NAMES[dec->rs1]);
                    } else {
                        snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, 0x%03X, %s",
                                 cops[dec->funct3], ABI_REG_NAMES[dec->rd], dec->csr, ABI_REG_NAMES[dec->rs1]);
                    }
                }
            }
            break;
        }

        default:
            break;
    }
}
