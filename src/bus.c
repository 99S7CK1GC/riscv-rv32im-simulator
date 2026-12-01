#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bus.h"

static void uart_emit(Bus *bus, uint8_t ch) {
    if (bus->uart_out) {
        fputc((int)ch, bus->uart_out);
        fflush(bus->uart_out);
    }
    if (bus->uart_capture && bus->uart_capture_cap > 0) {
        if (bus->uart_capture_len + 1 < bus->uart_capture_cap) {
            bus->uart_capture[bus->uart_capture_len++] = (char)ch;
            bus->uart_capture[bus->uart_capture_len] = '\0';
        }
    }
}

Bus *bus_create(void) {
    Bus *bus = (Bus *)calloc(1, sizeof(Bus));
    if (bus) {
        bus->uart_out = stdout;
    }
    return bus;
}

void bus_destroy(Bus *bus) {
    free(bus);
}

void bus_reset(Bus *bus) {
    if (!bus) return;
    FILE *saved_out = bus->uart_out;
    char *saved_cap = bus->uart_capture;
    size_t saved_cap_sz = bus->uart_capture_cap;
    bool saved_align = bus->strict_alignment;

    memset(bus, 0, sizeof(Bus));
    bus->uart_out = saved_out;
    bus->uart_capture = saved_cap;
    bus->uart_capture_cap = saved_cap_sz;
    bus->strict_alignment = saved_align;
    if (bus->uart_capture && bus->uart_capture_cap > 0) {
        bus->uart_capture[0] = '\0';
    }
}

void bus_clear_fault(Bus *bus) {
    if (!bus) return;
    bus->last_fault = BUS_FAULT_NONE;
    bus->fault_addr = 0;
}

void bus_set_uart_capture(Bus *bus, char *buf, size_t cap) {
    if (!bus) return;
    bus->uart_capture = buf;
    bus->uart_capture_cap = cap;
    bus->uart_capture_len = 0;
    if (buf && cap > 0) {
        buf[0] = '\0';
    }
}

bool bus_uart_push_rx(Bus *bus, uint8_t byte) {
    if (!bus || bus->rx_count >= UART_RX_BUF_CAP) {
        return false;
    }
    bus->rx_buf[bus->rx_tail] = byte;
    bus->rx_tail = (bus->rx_tail + 1U) % UART_RX_BUF_CAP;
    bus->rx_count++;
    return true;
}

bool bus_load_bytes(Bus *bus, const uint8_t *data, size_t len, uint32_t load_addr) {
    if (!bus || (!data && len > 0)) return false;
    if ((uint64_t)load_addr + (uint64_t)len > RAM_SIZE) {
        fprintf(stderr, "Error: Data (%zu bytes at 0x%08X) exceeds RAM (%u bytes)\n",
                len, load_addr, RAM_SIZE);
        return false;
    }
    if (len > 0) {
        memcpy(&bus->ram[load_addr], data, len);
    }
    return true;
}

bool bus_load_binary(Bus *bus, const char *filepath, uint32_t load_addr) {
    if (!bus || !filepath) return false;
    FILE *f = fopen(filepath, "rb");
    if (!f) {
        fprintf(stderr, "Error: Could not open binary file '%s'\n", filepath);
        return false;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }

    if ((uint64_t)load_addr + (uint64_t)size > RAM_SIZE) {
        fprintf(stderr, "Error: Program size (%ld bytes at 0x%08X) exceeds RAM (%u bytes)\n",
                size, load_addr, RAM_SIZE);
        fclose(f);
        return false;
    }

    size_t read_bytes = fread(&bus->ram[load_addr], 1, (size_t)size, f);
    fclose(f);
    return read_bytes == (size_t)size;
}

bool bus_load_hex(Bus *bus, const char *filepath, uint32_t load_addr) {
    if (!bus || !filepath) return false;
    FILE *f = fopen(filepath, "r");
    if (!f) {
        fprintf(stderr, "Error: Could not open hex file '%s'\n", filepath);
        return false;
    }

    char line[512];
    uint32_t cursor = load_addr;
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#' || (p[0] == '/' && p[1] == '/')) {
            continue;
        }
        if (*p == '@') {
            cursor = (uint32_t)strtoul(p + 1, NULL, 16);
            continue;
        }
        char *tok = strtok(p, " \t\r\n");
        while (tok) {
            if (tok[0] == '#' || (tok[0] == '/' && tok[1] == '/')) break;
            uint32_t word = (uint32_t)strtoul(tok, NULL, 16);
            if ((uint64_t)cursor + 4ULL > RAM_SIZE) {
                fprintf(stderr, "Error: Hex image overflows RAM at 0x%08X\n", cursor);
                fclose(f);
                return false;
            }
            bus->ram[cursor + 0] = (uint8_t)(word & 0xFFU);
            bus->ram[cursor + 1] = (uint8_t)((word >> 8) & 0xFFU);
            bus->ram[cursor + 2] = (uint8_t)((word >> 16) & 0xFFU);
            bus->ram[cursor + 3] = (uint8_t)((word >> 24) & 0xFFU);
            cursor += 4U;
            tok = strtok(NULL, " \t\r\n");
        }
    }

    fclose(f);
    return true;
}

uint8_t bus_read8(Bus *bus, uint32_t addr) {
    if (!bus) return 0;
    if (addr == UART_RX_ADDR) {
        if (bus->rx_count == 0) return 0xFFU;
        uint8_t b = bus->rx_buf[bus->rx_head];
        bus->rx_head = (bus->rx_head + 1U) % UART_RX_BUF_CAP;
        bus->rx_count--;
        return b;
    }
    if (addr == UART_STATUS_ADDR) {
        return (bus->rx_count > 0 ? 0x01U : 0x00U) | 0x02U;
    }
    if (addr < RAM_SIZE) {
        return bus->ram[addr];
    }
    bus->last_fault = BUS_FAULT_READ_OOB;
    bus->fault_addr = addr;
    return 0;
}

uint16_t bus_read16(Bus *bus, uint32_t addr) {
    if (!bus) return 0;
    if (bus->strict_alignment && (addr & 1U) != 0U) {
        bus->last_fault = BUS_FAULT_MISALIGNED;
        bus->fault_addr = addr;
        return 0;
    }
    if ((uint64_t)addr + 1ULL < RAM_SIZE) {
        return (uint16_t)bus->ram[addr] |
               ((uint16_t)bus->ram[addr + 1] << 8);
    }
    bus->last_fault = BUS_FAULT_READ_OOB;
    bus->fault_addr = addr;
    return 0;
}

uint32_t bus_read32(Bus *bus, uint32_t addr) {
    if (!bus) return 0;
    if (addr == UART_RX_ADDR) {
        if (bus->rx_count == 0) return 0xFFFFFFFFU;
        uint8_t b = bus->rx_buf[bus->rx_head];
        bus->rx_head = (bus->rx_head + 1U) % UART_RX_BUF_CAP;
        bus->rx_count--;
        return (uint32_t)b;
    }
    if (addr == UART_STATUS_ADDR) {
        return (bus->rx_count > 0 ? 0x01U : 0x00U) | 0x02U;
    }
    if (addr == CLINT_MTIME_LO) {
        return (uint32_t)(bus->mtime & 0xFFFFFFFFULL);
    }
    if (addr == CLINT_MTIME_HI) {
        return (uint32_t)((bus->mtime >> 32) & 0xFFFFFFFFULL);
    }
    if (bus->strict_alignment && (addr & 3U) != 0U) {
        bus->last_fault = BUS_FAULT_MISALIGNED;
        bus->fault_addr = addr;
        return 0;
    }
    if ((uint64_t)addr + 3ULL < RAM_SIZE) {
        return (uint32_t)bus->ram[addr] |
               ((uint32_t)bus->ram[addr + 1] << 8) |
               ((uint32_t)bus->ram[addr + 2] << 16) |
               ((uint32_t)bus->ram[addr + 3] << 24);
    }
    bus->last_fault = BUS_FAULT_READ_OOB;
    bus->fault_addr = addr;
    return 0;
}

void bus_write8(Bus *bus, uint32_t addr, uint8_t val) {
    if (!bus) return;
    if (addr == UART_TX_ADDR) {
        uart_emit(bus, val);
        return;
    }
    if (addr == SIM_HALT_ADDR) {
        bus->halt_requested = true;
        bus->exit_code = (int32_t)val;
        return;
    }
    if (addr < RAM_SIZE) {
        bus->ram[addr] = val;
        return;
    }
    bus->last_fault = BUS_FAULT_WRITE_OOB;
    bus->fault_addr = addr;
}

void bus_write16(Bus *bus, uint32_t addr, uint16_t val) {
    if (!bus) return;
    if (addr == UART_TX_ADDR) {
        uart_emit(bus, (uint8_t)(val & 0xFFU));
        return;
    }
    if (addr == SIM_HALT_ADDR) {
        bus->halt_requested = true;
        bus->exit_code = (int32_t)val;
        return;
    }
    if (bus->strict_alignment && (addr & 1U) != 0U) {
        bus->last_fault = BUS_FAULT_MISALIGNED;
        bus->fault_addr = addr;
        return;
    }
    if ((uint64_t)addr + 1ULL < RAM_SIZE) {
        bus->ram[addr]     = (uint8_t)(val & 0xFFU);
        bus->ram[addr + 1] = (uint8_t)((val >> 8) & 0xFFU);
        return;
    }
    bus->last_fault = BUS_FAULT_WRITE_OOB;
    bus->fault_addr = addr;
}

void bus_write32(Bus *bus, uint32_t addr, uint32_t val) {
    if (!bus) return;
    if (addr == UART_TX_ADDR) {
        uart_emit(bus, (uint8_t)(val & 0xFFU));
        return;
    }
    if (addr == SIM_HALT_ADDR) {
        bus->halt_requested = true;
        bus->exit_code = (int32_t)val;
        return;
    }
    if (bus->strict_alignment && (addr & 3U) != 0U) {
        bus->last_fault = BUS_FAULT_MISALIGNED;
        bus->fault_addr = addr;
        return;
    }
    if ((uint64_t)addr + 3ULL < RAM_SIZE) {
        bus->ram[addr]     = (uint8_t)(val & 0xFFU);
        bus->ram[addr + 1] = (uint8_t)((val >> 8) & 0xFFU);
        bus->ram[addr + 2] = (uint8_t)((val >> 16) & 0xFFU);
        bus->ram[addr + 3] = (uint8_t)((val >> 24) & 0xFFU);
        return;
    }
    bus->last_fault = BUS_FAULT_WRITE_OOB;
    bus->fault_addr = addr;
}
