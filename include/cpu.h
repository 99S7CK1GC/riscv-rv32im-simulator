#ifndef CPU_H
#define CPU_H

#include <stdint.h>
#include <stdbool.h>
#include "bus.h"
#include "instruction.h"

typedef struct {
    uint32_t pc;
    uint32_t regs[32];
    Bus *bus;
    bool halted;
    uint64_t cycle_count;
    bool trace_mode;
} CPU;

void cpu_init(CPU *cpu, Bus *bus);
void cpu_reset(CPU *cpu, uint32_t start_pc);
bool cpu_step(CPU *cpu);
void cpu_run(CPU *cpu, uint64_t max_cycles);
void cpu_dump_registers(const CPU *cpu);

#endif // CPU_H
