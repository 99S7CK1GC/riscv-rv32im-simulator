#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bus.h"
#include "cpu.h"
#include "elf_loader.h"
#include "instruction.h"

/* Helper encoders for RV32IM + Zicsr unit tests */
static uint32_t enc_r(uint32_t f7, uint32_t rs2, uint32_t rs1, uint32_t f3, uint32_t rd, uint32_t op) {
    return (f7 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op;
}
static uint32_t enc_i(int32_t imm, uint32_t rs1, uint32_t f3, uint32_t rd, uint32_t op) {
    return (((uint32_t)imm & 0xFFFU) << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op;
}
static uint32_t enc_s(int32_t imm, uint32_t rs2, uint32_t rs1, uint32_t f3) {
    uint32_t u = (uint32_t)imm & 0xFFFU;
    return ((u >> 5) << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | ((u & 0x1FU) << 7) | OPCODE_STORE;
}
static uint32_t enc_u(uint32_t imm20, uint32_t rd, uint32_t op) {
    return (imm20 << 12) | (rd << 7) | op;
}

static void load_words(Bus *bus, uint32_t addr, const uint32_t *words, size_t n) {
    for (size_t i = 0; i < n; i++) {
        bus_write32(bus, addr + (uint32_t)(i * 4U), words[i]);
    }
}

static void test_srai_and_sign_extend(void) {
    Bus *bus = bus_create();
    CPU cpu;
    cpu_init(&cpu, bus);
    bus->uart_out = NULL;

    /* addi x10, x0, -16 ; srai x11, x10, 2 ; srli x12, x10, 2 ; ecall(halt) */
    uint32_t prog[] = {
        enc_i(-16, 0, 0x0, 10, OPCODE_IMM),
        enc_r(0x20, 2, 10, 0x5, 11, OPCODE_IMM),
        enc_r(0x00, 2, 10, 0x5, 12, OPCODE_IMM),
        0x00000073U
    };
    load_words(bus, 0, prog, 4);
    cpu_run(&cpu, 100);

    assert(cpu.halted);
    assert((int32_t)cpu.regs[10] == -16);
    assert((int32_t)cpu.regs[11] == -4);          /* srai must sign-extend! */
    assert(cpu.regs[12] == 0xFFFFFFF0U >> 2);      /* srli must zero-extend */
    bus_destroy(bus);
    printf("  [PASS] test_srai_and_sign_extend\n");
}

static void test_loads_stores_and_mmio16(void) {
    Bus *bus = bus_create();
    char uart_buf[64];
    bus->uart_out = NULL;
    bus_set_uart_capture(bus, uart_buf, sizeof(uart_buf));

    CPU cpu;
    cpu_init(&cpu, bus);

    /* Store 0x80F1 at 0x1000 via sh, test lh/lhu/lb/lbu, and write 'Z' via sh to UART */
    uint32_t prog[] = {
        enc_u(0x00001, 5, OPCODE_LUI),              /* x5 = 0x1000 */
        enc_i(-15, 0, 0x0, 6, OPCODE_IMM),          /* x6 = -15 (0xFFFFFFF1) -> 16-bit 0xFFF1 */
        enc_s(0, 6, 5, 0x1),                        /* sh x6, 0(x5) */
        enc_i(0, 5, 0x1, 7, OPCODE_LOAD),           /* lh x7, 0(x5) => -15 */
        enc_i(0, 5, 0x5, 8, OPCODE_LOAD),           /* lhu x8, 0(x5) => 0xFFF1 */
        enc_i(0, 5, 0x0, 9, OPCODE_LOAD),           /* lb x9, 0(x5) => -15 */
        enc_i(0, 5, 0x4, 10, OPCODE_LOAD),          /* lbu x10, 0(x5) => 0xF1 */
        enc_u(0x10000, 11, OPCODE_LUI),             /* x11 = UART_TX_ADDR */
        enc_i('Z', 0, 0x0, 12, OPCODE_IMM),         /* x12 = 'Z' */
        enc_s(0, 12, 11, 0x1),                      /* sh x12, 0(x11) -> UART */
        0x00000073U
    };
    load_words(bus, 0, prog, sizeof(prog) / sizeof(prog[0]));
    cpu_run(&cpu, 100);

    assert(cpu.halted);
    assert((int32_t)cpu.regs[7] == -15);
    assert(cpu.regs[8] == 0xFFF1U);
    assert((int32_t)cpu.regs[9] == -15);
    assert(cpu.regs[10] == 0xF1U);
    assert(strcmp(uart_buf, "Z") == 0);

    bus_destroy(bus);
    printf("  [PASS] test_loads_stores_and_mmio16\n");
}

static void test_rv32m_and_edge_cases(void) {
    Bus *bus = bus_create();
    bus->uart_out = NULL;
    CPU cpu;
    cpu_init(&cpu, bus);

    /* Test MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU + div by 0 + INT32_MIN/-1 */
    uint32_t prog[] = {
        enc_i(-7, 0, 0x0, 5, OPCODE_IMM),           /* x5 = -7 */
        enc_i(3, 0, 0x0, 6, OPCODE_IMM),            /* x6 = 3 */
        enc_r(0x01, 6, 5, 0x0, 7, OPCODE_R),        /* x7 = mul(-7, 3) = -21 */
        enc_r(0x01, 6, 5, 0x1, 8, OPCODE_R),        /* x8 = mulh(-7, 3) = -1 */
        enc_r(0x01, 6, 5, 0x4, 9, OPCODE_R),        /* x9 = div(-7, 3) = -2 */
        enc_r(0x01, 6, 5, 0x6, 10, OPCODE_R),       /* x10 = rem(-7, 3) = -1 */
        /* Div by zero */
        enc_r(0x01, 0, 5, 0x4, 11, OPCODE_R),       /* x11 = div(-7, 0) = -1 */
        enc_r(0x01, 0, 5, 0x5, 12, OPCODE_R),       /* x12 = divu(-7, 0) = 0xFFFFFFFF */
        enc_r(0x01, 0, 5, 0x6, 13, OPCODE_R),       /* x13 = rem(-7, 0) = -7 */
        enc_r(0x01, 0, 5, 0x7, 14, OPCODE_R),       /* x14 = remu(-7, 0) = -7 */
        /* INT32_MIN / -1 */
        enc_u(0x80000, 15, OPCODE_LUI),             /* x15 = 0x80000000 (INT32_MIN) */
        enc_i(-1, 0, 0x0, 16, OPCODE_IMM),          /* x16 = -1 */
        enc_r(0x01, 16, 15, 0x4, 18, OPCODE_R),     /* x18 = div(INT32_MIN, -1) = INT32_MIN */
        enc_r(0x01, 16, 15, 0x6, 19, OPCODE_R),     /* x19 = rem(INT32_MIN, -1) = 0 */
        /* MULHU: 0x80000000 * 4 = 0x2_00000000 -> high = 2 */
        enc_i(4, 0, 0x0, 20, OPCODE_IMM),           /* x20 = 4 */
        enc_r(0x01, 20, 15, 0x3, 21, OPCODE_R),     /* x21 = mulhu = 2 */
        enc_r(0x01, 20, 15, 0x2, 22, OPCODE_R),     /* x22 = mulhsu(-2^31, 4) = -2 */
        0x00000073U
    };
    load_words(bus, 0, prog, sizeof(prog) / sizeof(prog[0]));
    cpu_run(&cpu, 200);

    assert(cpu.halted);
    assert((int32_t)cpu.regs[7] == -21);
    assert((int32_t)cpu.regs[8] == -1);
    assert((int32_t)cpu.regs[9] == -2);
    assert((int32_t)cpu.regs[10] == -1);
    assert(cpu.regs[11] == 0xFFFFFFFFU);
    assert(cpu.regs[12] == 0xFFFFFFFFU);
    assert((int32_t)cpu.regs[13] == -7);
    assert((int32_t)cpu.regs[14] == -7);
    assert(cpu.regs[18] == 0x80000000U);
    assert(cpu.regs[19] == 0U);
    assert(cpu.regs[21] == 2U);
    assert((int32_t)cpu.regs[22] == -2);
    assert(cpu.stats.mul_div_ops == 12U);

    bus_destroy(bus);
    printf("  [PASS] test_rv32m_and_edge_cases\n");
}

static void test_csr_trap_and_mret(void) {
    Bus *bus = bus_create();
    bus->uart_out = NULL;
    CPU cpu;
    cpu_init(&cpu, bus);

    /*
     * 0x00: addi x5, x0, 0x20
     * 0x04: csrrw x0, mtvec (0x305), x5
     * 0x08: ecall (traps to 0x20, sets mepc=0x08, mcause=11)
     * 0x0C: addi x10, x0, 99
     * 0x10: ecall (with mtvec=0 -> wait: clear mtvec first or use SIM_HALT)
     * 0x20: csrrs x6, mepc (0x341), x0  -> x6 = 0x08
     * 0x24: addi x6, x6, 4             -> skip faulting ecall -> 0x0C
     * 0x28: csrrw x0, mepc (0x341), x6
     * 0x2C: csrrs x7, mcause (0x342), x0 -> x7 = 11
     * 0x30: mret
     */
    uint32_t prog_main[] = {
        enc_i(0x20, 0, 0x0, 5, OPCODE_IMM),
        enc_i((int32_t)CSR_MTVEC, 5, 0x1, 0, OPCODE_SYSTEM),
        0x00000073U,
        enc_i(99, 0, 0x0, 10, OPCODE_IMM),
        enc_u(0x10000, 11, OPCODE_LUI),             /* SIM_HALT = 0x10000008 */
        enc_s(8, 0, 11, 0x2)                        /* sw x0, 8(x11) -> halt */
    };
    uint32_t prog_trap[] = {
        enc_i((int32_t)CSR_MEPC, 0, 0x2, 6, OPCODE_SYSTEM),
        enc_i(4, 6, 0x0, 6, OPCODE_IMM),
        enc_i((int32_t)CSR_MEPC, 6, 0x1, 0, OPCODE_SYSTEM),
        enc_i((int32_t)CSR_MCAUSE, 0, 0x2, 7, OPCODE_SYSTEM),
        0x30200073U /* mret */
    };

    load_words(bus, 0x00, prog_main, sizeof(prog_main) / sizeof(prog_main[0]));
    load_words(bus, 0x20, prog_trap, sizeof(prog_trap) / sizeof(prog_trap[0]));
    cpu_run(&cpu, 100);

    assert(cpu.halted);
    assert(cpu.regs[10] == 99U);
    assert(cpu.regs[7] == CAUSE_ECALL_MMODE);
    assert(cpu.stats.traps == 1U);

    bus_destroy(bus);
    printf("  [PASS] test_csr_trap_and_mret\n");
}

static void test_breakpoints_and_syscalls(void) {
    Bus *bus = bus_create();
    char uart_buf[128];
    bus->uart_out = NULL;
    bus_set_uart_capture(bus, uart_buf, sizeof(uart_buf));

    CPU cpu;
    cpu_init(&cpu, bus);

    /* 0x00: addi a0, x0, 42
     * 0x04: addi a7, x0, 1   (print_int)
     * 0x08: ecall
     * 0x0C: addi a0, x0, 7   (exit code 7)
     * 0x10: addi a7, x0, 93  (exit)
     * 0x14: ecall
     */
    uint32_t prog[] = {
        enc_i(42, 0, 0x0, 10, OPCODE_IMM),
        enc_i(1, 0, 0x0, 17, OPCODE_IMM),
        0x00000073U,
        enc_i(7, 0, 0x0, 10, OPCODE_IMM),
        enc_i(93, 0, 0x0, 17, OPCODE_IMM),
        0x00000073U
    };
    load_words(bus, 0, prog, sizeof(prog) / sizeof(prog[0]));
    assert(cpu_add_breakpoint(&cpu, 0x08U));

    cpu_run(&cpu, 100);
    assert(!cpu.halted);
    assert(cpu.debug_break);
    assert(cpu.pc == 0x08U);

    cpu_run(&cpu, 100);
    assert(cpu.halted);
    assert(cpu.exit_code == 7);
    assert(strcmp(uart_buf, "42") == 0);

    bus_destroy(bus);
    printf("  [PASS] test_breakpoints_and_syscalls\n");
}

static void test_elf32_loader(void) {
    const char *elf_path = "build/test_sample.elf";
    uint8_t elf[52 + 32 + 12];
    memset(elf, 0, sizeof(elf));

    /* Minimal valid RV32 little-endian ELF32 executable */
    elf[0] = 0x7F; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
    elf[4] = 1;    /* ELFCLASS32 */
    elf[5] = 1;    /* ELFDATA2LSB */
    elf[6] = 1;    /* EV_CURRENT */
    /* e_type = 2 (ET_EXEC), e_machine = 243 (EM_RISCV), e_version = 1 */
    elf[16] = 2; elf[18] = 243; elf[20] = 1;
    /* e_entry = 0x400 */
    elf[24] = 0x00; elf[25] = 0x04;
    /* e_phoff = 52 */
    elf[28] = 52;
    /* e_ehsize = 52, e_phentsize = 32, e_phnum = 1 */
    elf[40] = 52; elf[42] = 32; elf[44] = 1;

    /* Phdr at offset 52: p_type=1, p_offset=84, p_vaddr=0x400, p_paddr=0x400, filesz=12, memsz=12 */
    elf[52] = 1;
    elf[56] = 84;
    elf[60] = 0x00; elf[61] = 0x04;
    elf[64] = 0x00; elf[65] = 0x04;
    elf[68] = 12;
    elf[72] = 12;

    /* Code at offset 84: addi a0, x0, 123 ; addi a7, x0, 93 ; ecall */
    uint32_t code[3] = {
        enc_i(123, 0, 0x0, 10, OPCODE_IMM),
        enc_i(93, 0, 0x0, 17, OPCODE_IMM),
        0x00000073U
    };
    memcpy(&elf[84], code, sizeof(code));

    FILE *f = fopen(elf_path, "wb");
    assert(f != NULL);
    assert(fwrite(elf, 1, sizeof(elf), f) == sizeof(elf));
    fclose(f);

    assert(elf_is_elf32(elf_path));
    Bus *bus = bus_create();
    bus->uart_out = NULL;
    uint32_t entry = 0;
    assert(elf_load_file(bus, elf_path, &entry));
    assert(entry == 0x400U);

    CPU cpu;
    cpu_init(&cpu, bus);
    cpu_reset(&cpu, entry);
    cpu_run(&cpu, 100);
    assert(cpu.halted);
    assert(cpu.exit_code == 123);

    bus_destroy(bus);
    remove(elf_path);
    printf("  [PASS] test_elf32_loader\n");
}

int main(void) {
    printf("Running C RV32IM/Zicsr/ELF unit tests...\n");
    test_srai_and_sign_extend();
    test_loads_stores_and_mmio16();
    test_rv32m_and_edge_cases();
    test_csr_trap_and_mret();
    test_breakpoints_and_syscalls();
    test_elf32_loader();
    printf("All C unit tests passed.\n");
    return 0;
}
