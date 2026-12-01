#ifndef INSTRUCTION_H
#define INSTRUCTION_H

#include <stdbool.h>
#include <stdint.h>

/* Major RV32IM + Zicsr Opcodes */
#define OPCODE_LOAD     0x03U
#define OPCODE_MISC_MEM 0x0FU
#define OPCODE_IMM      0x13U
#define OPCODE_AUIPC    0x17U
#define OPCODE_STORE    0x23U
#define OPCODE_R        0x33U
#define OPCODE_LUI      0x37U
#define OPCODE_BRANCH   0x63U
#define OPCODE_JALR     0x67U
#define OPCODE_JAL      0x6FU
#define OPCODE_SYSTEM   0x73U

typedef enum {
    FMT_R,
    FMT_I,
    FMT_S,
    FMT_B,
    FMT_U,
    FMT_J,
    FMT_SYSTEM,
    FMT_UNKNOWN
} InstFormat;

typedef enum {
    ALU_ADD = 0,
    ALU_SUB,
    ALU_SLL,
    ALU_SLT,
    ALU_SLTU,
    ALU_XOR,
    ALU_SRL,
    ALU_SRA,
    ALU_OR,
    ALU_AND,
    ALU_LUI,
    ALU_AUIPC,
    /* RV32M extension */
    ALU_MUL,
    ALU_MULH,
    ALU_MULHSU,
    ALU_MULHU,
    ALU_DIV,
    ALU_DIVU,
    ALU_REM,
    ALU_REMU
} AluOp;

typedef struct {
    bool reg_write;
    uint8_t alusrc;     /* 0: rs2, 1: immediate */
    AluOp alu_op;
    bool mem_read;
    bool mem_write;
    uint8_t mem_to_reg; /* 0: ALU, 1: Memory, 2: PC+4, 3: CSR */
    bool branch;
    bool jump;
    bool is_mul_div;
    bool is_csr;
    bool is_ecall;
    bool is_ebreak;
    bool is_mret;
    bool is_fence;
} ControlSignals;

typedef struct {
    uint32_t raw;
    uint32_t opcode;
    uint32_t rd;
    uint32_t funct3;
    uint32_t rs1;
    uint32_t rs2;
    uint32_t funct7;
    uint32_t csr;
    int32_t  imm;
    bool     valid;
    InstFormat format;
    ControlSignals ctrl;
    char disasm[80];
} DecodedInst;

extern const char *ABI_REG_NAMES[32];

int32_t sign_extend(uint32_t val, int bits);
void decode_instruction(uint32_t raw_inst, uint32_t pc, DecodedInst *dec);

#endif /* INSTRUCTION_H */
