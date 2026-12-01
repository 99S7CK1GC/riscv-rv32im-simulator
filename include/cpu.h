#ifndef CPU_H
#define CPU_H

#include <stdbool.h>
#include <stdint.h>
#include "bus.h"
#include "instruction.h"

#define MAX_BREAKPOINTS 64

/* Standard RISC-V CSR addresses */
#define CSR_MSTATUS   0x300U
#define CSR_MISA      0x301U
#define CSR_MTVEC     0x305U
#define CSR_MSCRATCH  0x340U
#define CSR_MEPC      0x341U
#define CSR_MCAUSE    0x342U
#define CSR_MTVAL     0x343U
#define CSR_MCYCLE    0xB00U
#define CSR_MINSTRET  0xB02U
#define CSR_MCYCLEH   0xB80U
#define CSR_MINSTRETH 0xB82U
#define CSR_CYCLE     0xC00U
#define CSR_TIME      0xC01U
#define CSR_INSTRET   0xC02U
#define CSR_CYCLEH    0xC80U
#define CSR_TIMEH     0xC81U
#define CSR_INSTRETH  0xC82U
#define CSR_MHARTID   0xF14U

/* mcause values */
#define CAUSE_ILLEGAL_INST      2U
#define CAUSE_BREAKPOINT        3U
#define CAUSE_LOAD_MISALIGNED   4U
#define CAUSE_LOAD_FAULT        5U
#define CAUSE_STORE_MISALIGNED  6U
#define CAUSE_STORE_FAULT       7U
#define CAUSE_ECALL_MMODE       11U

typedef struct {
    uint32_t mstatus;
    uint32_t misa;
    uint32_t mtvec;
    uint32_t mscratch;
    uint32_t mepc;
    uint32_t mcause;
    uint32_t mtval;
    uint32_t mhartid;
} CSRState;

typedef struct {
    uint64_t inst_count;
    uint64_t branches;
    uint64_t branches_taken;
    uint64_t jumps;
    uint64_t mem_reads;
    uint64_t mem_writes;
    uint64_t mul_div_ops;
    uint64_t traps;
} CPUStats;

typedef struct {
    uint32_t pc;
    uint32_t regs[32];
    Bus *bus;
    CSRState csr;
    CPUStats stats;

    bool halted;
    bool debug_break;
    bool trap_occurred;
    int32_t exit_code;
    uint64_t cycle_count;

    bool trace_mode;
    bool enable_syscalls;

    uint32_t breakpoints[MAX_BREAKPOINTS];
    size_t breakpoint_count;
} CPU;

void cpu_init(CPU *cpu, Bus *bus);
void cpu_reset(CPU *cpu, uint32_t start_pc);
bool cpu_step(CPU *cpu);
void cpu_run(CPU *cpu, uint64_t max_cycles);
void cpu_dump_registers(const CPU *cpu);
void cpu_dump_csrs(const CPU *cpu);
void cpu_dump_stats(const CPU *cpu);

bool cpu_add_breakpoint(CPU *cpu, uint32_t addr);
bool cpu_remove_breakpoint(CPU *cpu, uint32_t addr);
bool cpu_has_breakpoint(const CPU *cpu, uint32_t addr);

#endif /* CPU_H */
