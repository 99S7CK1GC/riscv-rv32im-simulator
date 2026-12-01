#ifndef BUS_H
#define BUS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define RAM_SIZE        (128 * 1024)   // 128 KB RAM
#define UART_TX_ADDR    0x10000000     // MMIO UART character TX
#define SIM_HALT_ADDR   0x10000008     // MMIO Simulation Halt signal

typedef struct {
    uint8_t ram[RAM_SIZE];
    bool halt_requested;
} Bus;

Bus *bus_create(void);
void bus_destroy(Bus *bus);
bool bus_load_binary(Bus *bus, const char *filepath, uint32_t load_addr);

uint8_t  bus_read8(Bus *bus, uint32_t addr);
uint16_t bus_read16(Bus *bus, uint32_t addr);
uint32_t bus_read32(Bus *bus, uint32_t addr);

void bus_write8(Bus *bus, uint32_t addr, uint8_t val);
void bus_write16(Bus *bus, uint32_t addr, uint16_t val);
void bus_write32(Bus *bus, uint32_t addr, uint32_t val);

#endif // BUS_H
