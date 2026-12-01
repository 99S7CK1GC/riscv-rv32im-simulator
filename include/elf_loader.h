#ifndef ELF_LOADER_H
#define ELF_LOADER_H

#include <stdbool.h>
#include <stdint.h>
#include "bus.h"

bool elf_is_elf32(const char *filepath);
bool elf_load_file(Bus *bus, const char *filepath, uint32_t *entry_pc);

#endif /* ELF_LOADER_H */
