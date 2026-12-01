#include <stdio.h>
#include <string.h>
#include "instruction.h"

const char *ABI_REG_NAMES[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0",   "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6",   "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8",   "s9", "s10","s11","t3", "t4", "t5", "t6"
};

int32_t sign_extend(int32_t val, int bits) {
    int32_t sign_bit = 1 << (bits - 1);
    return (val & (sign_bit - 1)) - (val & sign_bit);
}

void decode_instruction(uint32_t raw, uint32_t pc, DecodedInst *dec) {
    memset(dec, 0, sizeof(DecodedInst));
    dec->raw = raw;
    dec->opcode = raw & 0x7F;
    dec->rd     = (raw >> 7) & 0x1F;
    dec->funct3 = (raw >> 12) & 0x07;
    dec->rs1    = (raw >> 15) & 0x1F;
    dec->rs2    = (raw >> 20) & 0x1F;
    dec->funct7 = (raw >> 25) & 0x7F;

    // Default control signals
    dec->ctrl.reg_write = false;
    dec->ctrl.alusrc = 0;
    dec->ctrl.alu_op = "ADD";
    dec->ctrl.mem_read = false;
    dec->ctrl.mem_write = false;
    dec->ctrl.mem_to_reg = 0;
    dec->ctrl.branch = false;
    dec->ctrl.jump = false;
    dec->format = FMT_UNKNOWN;
    snprintf(dec->disasm, sizeof(dec->disasm), "unknown (0x%08X)", raw);

    switch (dec->opcode) {
        case OPCODE_R: {
            dec->format = FMT_R;
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 0;
            dec->ctrl.mem_to_reg = 0;

            if (dec->funct3 == 0x0) {
                if (dec->funct7 == 0x20) {
                    dec->ctrl.alu_op = "SUB";
                    snprintf(dec->disasm, sizeof(dec->disasm), "sub %s, %s, %s",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
                } else {
                    dec->ctrl.alu_op = "ADD";
                    snprintf(dec->disasm, sizeof(dec->disasm), "add %s, %s, %s",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
                }
            } else if (dec->funct3 == 0x1) {
                dec->ctrl.alu_op = "SLL";
                snprintf(dec->disasm, sizeof(dec->disasm), "sll %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x2) {
                dec->ctrl.alu_op = "SLT";
                snprintf(dec->disasm, sizeof(dec->disasm), "slt %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x3) {
                dec->ctrl.alu_op = "SLTU";
                snprintf(dec->disasm, sizeof(dec->disasm), "sltu %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x4) {
                dec->ctrl.alu_op = "XOR";
                snprintf(dec->disasm, sizeof(dec->disasm), "xor %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x5) {
                if (dec->funct7 == 0x20) {
                    dec->ctrl.alu_op = "SRA";
                    snprintf(dec->disasm, sizeof(dec->disasm), "sra %s, %s, %s",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
                } else {
                    dec->ctrl.alu_op = "SRL";
                    snprintf(dec->disasm, sizeof(dec->disasm), "srl %s, %s, %s",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
                }
            } else if (dec->funct3 == 0x6) {
                dec->ctrl.alu_op = "OR";
                snprintf(dec->disasm, sizeof(dec->disasm), "or %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            } else if (dec->funct3 == 0x7) {
                dec->ctrl.alu_op = "AND";
                snprintf(dec->disasm, sizeof(dec->disasm), "and %s, %s, %s",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2]);
            }
            break;
        }

        case OPCODE_IMM: {
            dec->format = FMT_I;
            dec->imm = ((int32_t)raw) >> 20; // Sign-extended 12 bits
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.mem_to_reg = 0;
            uint32_t shamt = dec->imm & 0x1F;

            if (dec->funct3 == 0x0) {
                dec->ctrl.alu_op = "ADD";
                snprintf(dec->disasm, sizeof(dec->disasm), "addi %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x2) {
                dec->ctrl.alu_op = "SLT";
                snprintf(dec->disasm, sizeof(dec->disasm), "slti %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x3) {
                dec->ctrl.alu_op = "SLTU";
                snprintf(dec->disasm, sizeof(dec->disasm), "sltiu %s, %s, %u",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], (uint32_t)dec->imm);
            } else if (dec->funct3 == 0x4) {
                dec->ctrl.alu_op = "XOR";
                snprintf(dec->disasm, sizeof(dec->disasm), "xori %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x6) {
                dec->ctrl.alu_op = "OR";
                snprintf(dec->disasm, sizeof(dec->disasm), "ori %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x7) {
                dec->ctrl.alu_op = "AND";
                snprintf(dec->disasm, sizeof(dec->disasm), "andi %s, %s, %d",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], dec->imm);
            } else if (dec->funct3 == 0x1) {
                dec->ctrl.alu_op = "SLL";
                dec->imm = shamt;
                snprintf(dec->disasm, sizeof(dec->disasm), "slli %s, %s, %u",
                         ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
            } else if (dec->funct3 == 0x5) {
                dec->imm = shamt;
                if ((raw >> 25) & 0x7F == 0x20) {
                    dec->ctrl.alu_op = "SRA";
                    snprintf(dec->disasm, sizeof(dec->disasm), "srai %s, %s, %u",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
                } else {
                    dec->ctrl.alu_op = "SRL";
                    snprintf(dec->disasm, sizeof(dec->disasm), "srli %s, %s, %u",
                             ABI_REG_NAMES[dec->rd], ABI_REG_NAMES[dec->rs1], shamt);
                }
            }
            break;
        }

        case OPCODE_LOAD: {
            dec->format = FMT_I;
            dec->imm = ((int32_t)raw) >> 20;
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = "ADD";
            dec->ctrl.mem_read = true;
            dec->ctrl.mem_to_reg = 1;

            const char *lname = "lw";
            if (dec->funct3 == 0x0) lname = "lb";
            else if (dec->funct3 == 0x1) lname = "lh";
            else if (dec->funct3 == 0x2) lname = "lw";
            else if (dec->funct3 == 0x4) lname = "lbu";
            else if (dec->funct3 == 0x5) lname = "lhu";

            snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %d(%s)",
                     lname, ABI_REG_NAMES[dec->rd], dec->imm, ABI_REG_NAMES[dec->rs1]);
            break;
        }

        case OPCODE_STORE: {
            dec->format = FMT_S;
            int32_t imm11_5 = ((int32_t)raw >> 25);
            int32_t imm4_0  = (raw >> 7) & 0x1F;
            dec->imm = (imm11_5 << 5) | imm4_0;
            dec->ctrl.reg_write = false;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = "ADD";
            dec->ctrl.mem_write = true;

            const char *sname = "sw";
            if (dec->funct3 == 0x0) sname = "sb";
            else if (dec->funct3 == 0x1) sname = "sh";
            else if (dec->funct3 == 0x2) sname = "sw";

            snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %d(%s)",
                     sname, ABI_REG_NAMES[dec->rs2], dec->imm, ABI_REG_NAMES[dec->rs1]);
            break;
        }

        case OPCODE_BRANCH: {
            dec->format = FMT_B;
            int32_t imm12   = ((int32_t)raw >> 31);
            int32_t imm11   = (raw >> 7) & 1;
            int32_t imm10_5 = (raw >> 25) & 0x3F;
            int32_t imm4_1  = (raw >> 8) & 0xF;
            dec->imm = (imm12 << 12) | (imm11 << 11) | (imm10_5 << 5) | (imm4_1 << 1);

            dec->ctrl.branch = true;
            dec->ctrl.alusrc = 0;

            const char *bname = "beq";
            if (dec->funct3 == 0x0) bname = "beq";
            else if (dec->funct3 == 0x1) bname = "bne";
            else if (dec->funct3 == 0x4) bname = "blt";
            else if (dec->funct3 == 0x5) bname = "bge";
            else if (dec->funct3 == 0x6) bname = "bltu";
            else if (dec->funct3 == 0x7) bname = "bgeu";

            snprintf(dec->disasm, sizeof(dec->disasm), "%s %s, %s, %d (to 0x%08X)",
                     bname, ABI_REG_NAMES[dec->rs1], ABI_REG_NAMES[dec->rs2], dec->imm, pc + dec->imm);
            break;
        }

        case OPCODE_LUI: {
            dec->format = FMT_U;
            dec->imm = (int32_t)(raw & 0xFFFFF000);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = "LUI";
            dec->ctrl.mem_to_reg = 0;
            snprintf(dec->disasm, sizeof(dec->disasm), "lui %s, 0x%X",
                     ABI_REG_NAMES[dec->rd], (uint32_t)dec->imm >> 12);
            break;
        }

        case OPCODE_AUIPC: {
            dec->format = FMT_U;
            dec->imm = (int32_t)(raw & 0xFFFFF000);
            dec->ctrl.reg_write = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = "AUIPC";
            dec->ctrl.mem_to_reg = 0;
            snprintf(dec->disasm, sizeof(dec->disasm), "auipc %s, 0x%X",
                     ABI_REG_NAMES[dec->rd], (uint32_t)dec->imm >> 12);
            break;
        }

        case OPCODE_JAL: {
            dec->format = FMT_J;
            int32_t imm20    = ((int32_t)raw >> 31);
            int32_t imm19_12 = (raw >> 12) & 0xFF;
            int32_t imm11    = (raw >> 20) & 1;
            int32_t imm10_1  = (raw >> 21) & 0x3FF;
            dec->imm = (imm20 << 20) | (imm19_12 << 12) | (imm11 << 11) | (imm10_1 << 1);

            dec->ctrl.reg_write = true;
            dec->ctrl.jump = true;
            dec->ctrl.mem_to_reg = 2; // Return address PC+4
            snprintf(dec->disasm, sizeof(dec->disasm), "jal %s, %d (to 0x%08X)",
                     ABI_REG_NAMES[dec->rd], dec->imm, pc + dec->imm);
            break;
        }

        case OPCODE_JALR: {
            dec->format = FMT_I;
            dec->imm = ((int32_t)raw) >> 20;
            dec->ctrl.reg_write = true;
            dec->ctrl.jump = true;
            dec->ctrl.alusrc = 1;
            dec->ctrl.alu_op = "ADD";
            dec->ctrl.mem_to_reg = 2;
            snprintf(dec->disasm, sizeof(dec->disasm), "jalr %s, %d(%s)",
                     ABI_REG_NAMES[dec->rd], dec->imm, ABI_REG_NAMES[dec->rs1]);
            break;
        }

        case OPCODE_SYSTEM: {
            if (raw == 0x00000073) {
                snprintf(dec->disasm, sizeof(dec->disasm), "ecall (halt)");
            } else if (raw == 0x00100073) {
                snprintf(dec->disasm, sizeof(dec->disasm), "ebreak");
            }
            break;
        }
    }
}
