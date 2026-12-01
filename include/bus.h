#ifndef BUS_H
#define BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define RAM_BASE         0x00000000U
#define RAM_SIZE         (1024U * 1024U) /* 1 MiB RAM */

/* Memory-Mapped I/O Addresses */
#define UART_TX_ADDR     0x10000000U     /* Write: transmit byte to UART */
#define UART_RX_ADDR     0x10000004U     /* Read: dequeue input byte (-1 if empty) */
#define SIM_HALT_ADDR    0x10000008U     /* Write: halt simulation with exit code */
#define UART_STATUS_ADDR 0x1000000CU     /* Read: bit 0 = RX ready, bit 1 = TX ready */
#define CLINT_MTIME_LO   0x0200BFF8U     /* Read: low 32 bits of cycle/timer counter */
#define CLINT_MTIME_HI   0x0200BFFCU     /* Read: high 32 bits of cycle/timer counter */

#define UART_RX_BUF_CAP  256U

typedef enum {
    BUS_FAULT_NONE = 0,
    BUS_FAULT_READ_OOB,
    BUS_FAULT_WRITE_OOB,
    BUS_FAULT_MISALIGNED
} BusFault;

typedef struct {
    uint8_t ram[RAM_SIZE];
    bool halt_requested;
    int32_t exit_code;

    /* MMIO UART TX/RX */
    FILE *uart_out;
    char *uart_capture;
    size_t uart_capture_len;
    size_t uart_capture_cap;

    uint8_t rx_buf[UART_RX_BUF_CAP];
    size_t rx_head;
    size_t rx_tail;
    size_t rx_count;

    /* Timer (synced from CPU cycle_count) */
    uint64_t mtime;

    /* Fault tracking */
    bool strict_alignment;
    BusFault last_fault;
    uint32_t fault_addr;
} Bus;

Bus *bus_create(void);
void bus_destroy(Bus *bus);
void bus_reset(Bus *bus);
void bus_clear_fault(Bus *bus);

void bus_set_uart_capture(Bus *bus, char *buf, size_t cap);
bool bus_uart_push_rx(Bus *bus, uint8_t byte);

bool bus_load_binary(Bus *bus, const char *filepath, uint32_t load_addr);
bool bus_load_hex(Bus *bus, const char *filepath, uint32_t load_addr);
bool bus_load_bytes(Bus *bus, const uint8_t *data, size_t len, uint32_t load_addr);

uint8_t  bus_read8(Bus *bus, uint32_t addr);
uint16_t bus_read16(Bus *bus, uint32_t addr);
uint32_t bus_read32(Bus *bus, uint32_t addr);

void bus_write8(Bus *bus, uint32_t addr, uint8_t val);
void bus_write16(Bus *bus, uint32_t addr, uint16_t val);
void bus_write32(Bus *bus, uint32_t addr, uint32_t val);

#endif /* BUS_H */
