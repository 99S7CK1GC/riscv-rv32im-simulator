#ifndef INSTRUCTION_H
#define INSTRUCTION_H

#include <stdint.h>
#include <stdbool.h>

// Major RV32I Opcodes
#define OPCODE_LOAD    0x03
#define OPCODE_IMM     0x13
#define OPCODE_AUIPC   0x17
#define OPCODE_STORE   0x23
#define OPCODE_R       0x33
#define OPCODE_LUI     0x37
#define OPCODE_BRANCH  0x63
#define OPCODE_JALR    0x67
#define OPCODE_JAL     0x6F
#define OPCODE_SYSTEM  0x73

// Instruction Formats
typedef enum {
    FMT_R,
    FMT_I,
    FMT_S,
    FMT_B,
    FMT_U,
    FMT_J,
    FMT_UNKNOWN
} InstFormat;

// Control Signals produced during Decode
typedef struct {
    bool reg_write;
    uint8_t alusrc;     // 0: rs2, 1: immediate
    const char *alu_op; // "ADD", "SUB", "SLL", "SLT", etc.
    bool mem_read;
    bool mem_write;
    uint8_t mem_to_reg; // 0: ALU, 1: Memory, 2: PC+4
    bool branch;
    bool jump;
} ControlSignals;

// Decoded Instruction Representation
typedef struct {
    uint32_t raw;
    uint32_t opcode;
    uint32_t rd;
    uint32_t funct3;
    uint32_t rs1;
    uint32_t rs2;
    uint32_t funct7;
    int32_t  imm;
    InstFormat format;
    ControlSignals ctrl;
    char disasm[64];
} DecodedInst;

extern const char *ABI_REG_NAMES[32];

// Helper Functions
int32_t sign_extend(int32_t val, int bits);
void decode_instruction(uint32_t raw_inst, uint32_t pc, DecodedInst *dec);

#endif // INSTRUCTION_H
