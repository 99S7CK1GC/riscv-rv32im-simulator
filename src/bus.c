#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"

Bus *bus_create(void) {
    Bus *bus = (Bus *)calloc(1, sizeof(Bus));
    return bus;
}

void bus_destroy(Bus *bus) {
    if (bus) {
        free(bus);
    }
}

bool bus_load_binary(Bus *bus, const char *filepath, uint32_t load_addr) {
    if (!bus || !filepath) return false;
    FILE *f = fopen(filepath, "rb");
    if (!f) {
        fprintf(stderr, "Error: Could not open binary file '%s'\n", filepath);
        return false;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (load_addr + size > RAM_SIZE) {
        fprintf(stderr, "Error: Program size (%ld bytes) exceeds available RAM (%d bytes)\n",
                size, RAM_SIZE);
        fclose(f);
        return false;
    }

    size_t read_bytes = fread(&bus->ram[load_addr], 1, size, f);
    fclose(f);
    return read_bytes == (size_t)size;
}

uint8_t bus_read8(Bus *bus, uint32_t addr) {
    if (addr < RAM_SIZE) {
        return bus->ram[addr];
    }
    return 0;
}

uint16_t bus_read16(Bus *bus, uint32_t addr) {
    if (addr + 1 < RAM_SIZE) {
        return (uint16_t)bus->ram[addr] |
               ((uint16_t)bus->ram[addr + 1] << 8);
    }
    return 0;
}

uint32_t bus_read32(Bus *bus, uint32_t addr) {
    if (addr + 3 < RAM_SIZE) {
        return (uint32_t)bus->ram[addr] |
               ((uint32_t)bus->ram[addr + 1] << 8) |
               ((uint32_t)bus->ram[addr + 2] << 16) |
               ((uint32_t)bus->ram[addr + 3] << 24);
    }
    return 0;
}

void bus_write8(Bus *bus, uint32_t addr, uint8_t val) {
    // MMIO UART TX
    if (addr == UART_TX_ADDR) {
        putchar((char)val);
        fflush(stdout);
        return;
    }
    // MMIO Halt
    if (addr == SIM_HALT_ADDR) {
        bus->halt_requested = true;
        return;
    }
    if (addr < RAM_SIZE) {
        bus->ram[addr] = val;
    }
}

void bus_write16(Bus *bus, uint32_t addr, uint16_t val) {
    if (addr + 1 < RAM_SIZE) {
        bus->ram[addr]     = (uint8_t)(val & 0xFF);
        bus->ram[addr + 1] = (uint8_t)((val >> 8) & 0xFF);
    }
}

void bus_write32(Bus *bus, uint32_t addr, uint32_t val) {
    if (addr == UART_TX_ADDR) {
        putchar((char)(val & 0xFF));
        fflush(stdout);
        return;
    }
    if (addr == SIM_HALT_ADDR) {
        bus->halt_requested = true;
        return;
    }
    if (addr + 3 < RAM_SIZE) {
        bus->ram[addr]     = (uint8_t)(val & 0xFF);
        bus->ram[addr + 1] = (uint8_t)((val >> 8) & 0xFF);
        bus->ram[addr + 2] = (uint8_t)((val >> 16) & 0xFF);
        bus->ram[addr + 3] = (uint8_t)((val >> 24) & 0xFF);
    }
}
