#include <stdio.h>
#include <string.h>
#include "elf_loader.h"

#define EI_NIDENT   16
#define ELF_MAGIC0  0x7F
#define ELF_MAGIC1  'E'
#define ELF_MAGIC2  'L'
#define ELF_MAGIC3  'F'
#define ELFCLASS32  1
#define ELFDATA2LSB 1
#define EM_RISCV    243
#define PT_LOAD     1

typedef struct {
    uint8_t  e_ident[EI_NIDENT];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf32_Ehdr_Raw;

typedef struct {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
} Elf32_Phdr_Raw;

bool elf_is_elf32(const char *filepath) {
    if (!filepath) return false;
    FILE *f = fopen(filepath, "rb");
    if (!f) return false;
    uint8_t magic[5] = {0};
    size_t n = fread(magic, 1, sizeof(magic), f);
    fclose(f);
    return n == 5 &&
           magic[0] == ELF_MAGIC0 &&
           magic[1] == ELF_MAGIC1 &&
           magic[2] == ELF_MAGIC2 &&
           magic[3] == ELF_MAGIC3 &&
           magic[4] == ELFCLASS32;
}

bool elf_load_file(Bus *bus, const char *filepath, uint32_t *entry_pc) {
    if (!bus || !filepath) return false;
    FILE *f = fopen(filepath, "rb");
    if (!f) {
        fprintf(stderr, "Error: Could not open ELF file '%s'\n", filepath);
        return false;
    }

    Elf32_Ehdr_Raw eh;
    if (fread(&eh, sizeof(eh), 1, f) != 1) {
        fprintf(stderr, "Error: Truncated ELF header in '%s'\n", filepath);
        fclose(f);
        return false;
    }

    if (eh.e_ident[0] != ELF_MAGIC0 || eh.e_ident[1] != ELF_MAGIC1 ||
        eh.e_ident[2] != ELF_MAGIC2 || eh.e_ident[3] != ELF_MAGIC3 ||
        eh.e_ident[4] != ELFCLASS32 || eh.e_ident[5] != ELFDATA2LSB ||
        eh.e_machine != EM_RISCV) {
        fprintf(stderr, "Error: '%s' is not a little-endian RV32 ELF file\n", filepath);
        fclose(f);
        return false;
    }

    for (uint16_t i = 0; i < eh.e_phnum; i++) {
        long ph_pos = (long)eh.e_phoff + (long)i * (long)eh.e_phentsize;
        if (fseek(f, ph_pos, SEEK_SET) != 0) {
            fclose(f);
            return false;
        }
        Elf32_Phdr_Raw ph;
        if (fread(&ph, sizeof(ph), 1, f) != 1) {
            fclose(f);
            return false;
        }
        if (ph.p_type != PT_LOAD || ph.p_memsz == 0) {
            continue;
        }

        uint32_t dest_addr = (ph.p_paddr != 0) ? ph.p_paddr : ph.p_vaddr;
        if ((uint64_t)dest_addr + (uint64_t)ph.p_memsz > RAM_SIZE) {
            fprintf(stderr, "Error: ELF segment [%u] at 0x%08X (+0x%X) exceeds RAM (%u)\n",
                    i, dest_addr, ph.p_memsz, RAM_SIZE);
            fclose(f);
            return false;
        }

        memset(&bus->ram[dest_addr], 0, ph.p_memsz);
        if (ph.p_filesz > 0) {
            if (ph.p_filesz > ph.p_memsz || fseek(f, (long)ph.p_offset, SEEK_SET) != 0) {
                fclose(f);
                return false;
            }
            if (fread(&bus->ram[dest_addr], 1, ph.p_filesz, f) != ph.p_filesz) {
                fprintf(stderr, "Error: Truncated ELF segment %u\n", i);
                fclose(f);
                return false;
            }
        }
    }

    fclose(f);
    if (entry_pc) {
        *entry_pc = eh.e_entry;
    }
    return true;
}
