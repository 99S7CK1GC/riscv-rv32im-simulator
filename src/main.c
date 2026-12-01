#include <ctype.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "cpu.h"
#include "elf_loader.h"
#include "instruction.h"

static bool ends_with(const char *s, const char *suffix) {
    size_t ls = strlen(s);
    size_t lsf = strlen(suffix);
    return ls >= lsf && strcmp(s + (ls - lsf), suffix) == 0;
}

static void print_usage(const char *prog) {
    printf(
        "Usage: %s [options] <program.bin|program.hex|program.elf>\n"
        "Options:\n"
        "  -t, --trace            Print instruction trace on every cycle\n"
        "  -d, --debug            Start interactive GDB-style debugger\n"
        "  -r, --dump-regs        Dump registers when execution finishes\n"
        "  -s, --stats            Dump execution statistics when finished\n"
        "  -m, --max-cycles <N>   Stop after N cycles (0 = unlimited)\n"
        "  -l, --load-addr <hex>  Load address for .bin/.hex (default: 0x0)\n"
        "      --hex              Force Intel/Verilog hex word loader\n"
        "      --bin              Force raw little-endian binary loader\n"
        "      --elf              Force ELF32 RV32 loader\n"
        "      --strict-align     Trap on misaligned 16/32-bit loads/stores\n"
        "  -h, --help             Show this help\n",
        prog
    );
}

static void dump_memory(Bus *bus, uint32_t addr, uint32_t len) {
    for (uint32_t off = 0; off < len; off += 16U) {
        uint32_t row_addr = addr + off;
        printf("0x%08X: ", row_addr);
        for (uint32_t i = 0; i < 16U && (off + i) < len; i++) {
            uint8_t b = bus_read8(bus, row_addr + i);
            printf("%02X ", b);
        }
        printf(" |");
        for (uint32_t i = 0; i < 16U && (off + i) < len; i++) {
            uint8_t b = bus_read8(bus, row_addr + i);
            putchar(isprint(b) ? (char)b : '.');
        }
        printf("|\n");
    }
}

static void disasm_range(Bus *bus, uint32_t start_pc, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        uint32_t pc = start_pc + i * 4U;
        uint32_t raw = bus_read32(bus, pc);
        DecodedInst dec;
        decode_instruction(raw, pc, &dec);
        printf("  0x%08X:  %08X   %s\n", pc, raw, dec.disasm);
    }
}

static void debugger_help(void) {
    printf(
        "Debugger commands:\n"
        "  s, step [N]       Execute 1 (or N) instruction(s)\n"
        "  c, continue       Run until breakpoint or halt\n"
        "  b <hex_addr>      Set breakpoint at address\n"
        "  del <hex_addr>    Remove breakpoint at address\n"
        "  bl                List breakpoints\n"
        "  r, regs           Dump general-purpose registers\n"
        "  csr               Dump CSRs\n"
        "  stats             Dump execution statistics\n"
        "  x <addr> [bytes]  Examine memory (default 64 bytes)\n"
        "  dis [addr] [cnt]  Disassemble instructions (default at PC, 8 insts)\n"
        "  reset             Reset CPU to entry PC\n"
        "  q, quit           Exit debugger\n"
    );
}

static void run_debugger(CPU *cpu, uint32_t entry_pc) {
    char line[256];
    printf("RISC-V Interactive Debugger (entry PC=0x%08X). Type 'h' for help.\n", entry_pc);

    while (1) {
        uint32_t raw = bus_read32(cpu->bus, cpu->pc);
        DecodedInst dec;
        decode_instruction(raw, cpu->pc, &dec);
        printf("(rv32 @ 0x%08X: %s) > ", cpu->pc, cpu->halted ? "HALTED" : dec.disasm);
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) break;
        char *cmd = strtok(line, " \t\r\n");
        if (!cmd) continue;

        if (strcmp(cmd, "q") == 0 || strcmp(cmd, "quit") == 0) {
            break;
        } else if (strcmp(cmd, "h") == 0 || strcmp(cmd, "help") == 0) {
            debugger_help();
        } else if (strcmp(cmd, "s") == 0 || strcmp(cmd, "step") == 0) {
            char *arg = strtok(NULL, " \t\r\n");
            uint64_t n = arg ? strtoull(arg, NULL, 0) : 1ULL;
            for (uint64_t i = 0; i < n && !cpu->halted; i++) {
                cpu_step(cpu);
            }
        } else if (strcmp(cmd, "c") == 0 || strcmp(cmd, "continue") == 0) {
            cpu_run(cpu, 0ULL);
            if (cpu->debug_break) {
                printf("Hit breakpoint at 0x%08X\n", cpu->pc);
            } else if (cpu->halted) {
                printf("Program halted (exit=%d, cycles=%" PRIu64 ")\n",
                       cpu->exit_code, cpu->cycle_count);
            }
        } else if (strcmp(cmd, "b") == 0 || strcmp(cmd, "break") == 0) {
            char *arg = strtok(NULL, " \t\r\n");
            if (!arg) {
                printf("Usage: b <hex_addr>\n");
            } else {
                uint32_t addr = (uint32_t)strtoul(arg, NULL, 16);
                if (cpu_add_breakpoint(cpu, addr)) {
                    printf("Breakpoint set at 0x%08X\n", addr);
                } else {
                    printf("Breakpoint list full!\n");
                }
            }
        } else if (strcmp(cmd, "del") == 0) {
            char *arg = strtok(NULL, " \t\r\n");
            if (!arg) {
                printf("Usage: del <hex_addr>\n");
            } else {
                uint32_t addr = (uint32_t)strtoul(arg, NULL, 16);
                printf("%s\n", cpu_remove_breakpoint(cpu, addr) ? "Removed." : "Not found.");
            }
        } else if (strcmp(cmd, "bl") == 0) {
            if (cpu->breakpoint_count == 0) {
                printf("No breakpoints.\n");
            } else {
                for (size_t i = 0; i < cpu->breakpoint_count; i++) {
                    printf("  [%zu] 0x%08X\n", i, cpu->breakpoints[i]);
                }
            }
        } else if (strcmp(cmd, "r") == 0 || strcmp(cmd, "regs") == 0) {
            cpu_dump_registers(cpu);
        } else if (strcmp(cmd, "csr") == 0) {
            cpu_dump_csrs(cpu);
        } else if (strcmp(cmd, "stats") == 0) {
            cpu_dump_stats(cpu);
        } else if (strcmp(cmd, "x") == 0) {
            char *a1 = strtok(NULL, " \t\r\n");
            char *a2 = strtok(NULL, " \t\r\n");
            uint32_t addr = a1 ? (uint32_t)strtoul(a1, NULL, 16) : 0U;
            uint32_t len = a2 ? (uint32_t)strtoul(a2, NULL, 0) : 64U;
            dump_memory(cpu->bus, addr, len);
        } else if (strcmp(cmd, "dis") == 0) {
            char *a1 = strtok(NULL, " \t\r\n");
            char *a2 = strtok(NULL, " \t\r\n");
            uint32_t addr = a1 ? (uint32_t)strtoul(a1, NULL, 16) : cpu->pc;
            uint32_t cnt = a2 ? (uint32_t)strtoul(a2, NULL, 0) : 8U;
            disasm_range(cpu->bus, addr, cnt);
        } else if (strcmp(cmd, "reset") == 0) {
            cpu_reset(cpu, entry_pc);
            printf("CPU reset to 0x%08X\n", entry_pc);
        } else {
            printf("Unknown command '%s'. Type 'h' for help.\n", cmd);
        }
    }
}

int main(int argc, char **argv) {
    bool trace = false;
    bool debug = false;
    bool dump_regs = false;
    bool dump_stats = false;
    bool strict_align = false;
    uint64_t max_cycles = 0ULL;
    uint32_t load_addr = RAM_BASE;
    enum { FMT_AUTO, FMT_BIN, FMT_HEX, FMT_ELF } fmt = FMT_AUTO;
    const char *filepath = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--trace") == 0) {
            trace = true;
        } else if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--debug") == 0) {
            debug = true;
        } else if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--dump-regs") == 0) {
            dump_regs = true;
        } else if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--stats") == 0) {
            dump_stats = true;
        } else if (strcmp(argv[i], "--strict-align") == 0) {
            strict_align = true;
        } else if (strcmp(argv[i], "--hex") == 0) {
            fmt = FMT_HEX;
        } else if (strcmp(argv[i], "--bin") == 0) {
            fmt = FMT_BIN;
        } else if (strcmp(argv[i], "--elf") == 0) {
            fmt = FMT_ELF;
        } else if ((strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--max-cycles") == 0) && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], NULL, 0);
        } else if ((strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--load-addr") == 0) && i + 1 < argc) {
            load_addr = (uint32_t)strtoul(argv[++i], NULL, 16);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        } else {
            filepath = argv[i];
        }
    }

    if (!filepath) {
        print_usage(argv[0]);
        return 2;
    }

    Bus *bus = bus_create();
    if (!bus) {
        fprintf(stderr, "Failed to allocate Bus\n");
        return 1;
    }
    bus->strict_alignment = strict_align;

    if (fmt == FMT_AUTO) {
        if (elf_is_elf32(filepath)) fmt = FMT_ELF;
        else if (ends_with(filepath, ".hex")) fmt = FMT_HEX;
        else fmt = FMT_BIN;
    }

    uint32_t entry_pc = load_addr;
    bool loaded = false;
    if (fmt == FMT_ELF) {
        loaded = elf_load_file(bus, filepath, &entry_pc);
    } else if (fmt == FMT_HEX) {
        loaded = bus_load_hex(bus, filepath, load_addr);
    } else {
        loaded = bus_load_binary(bus, filepath, load_addr);
    }

    if (!loaded) {
        bus_destroy(bus);
        return 1;
    }

    CPU cpu;
    cpu_init(&cpu, bus);
    cpu_reset(&cpu, entry_pc);
    cpu.trace_mode = trace;

    if (debug) {
        run_debugger(&cpu, entry_pc);
    } else {
        cpu_run(&cpu, max_cycles);
    }

    if (dump_regs) cpu_dump_registers(&cpu);
    if (dump_stats) cpu_dump_stats(&cpu);

    int rc = cpu.exit_code;
    bus_destroy(bus);
    return rc;
}
