/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: physical memory */

#include "s375_defs.h"

static uint8 ram[S375_RAM_SIZE];
static uint8 rom[S375_ROM_SIZE];
static t_bool rom_loaded = FALSE;

t_stat s375_read_byte(t_addr addr, uint8 *value)
{
    if (addr < S375_RAM_SIZE) {
        *value = ram[addr];
        return SCPE_OK;
    }

    if (addr >= S375_ROM_BASE &&
        addr < S375_ROM_BASE + S375_ROM_SIZE) {
        if (!rom_loaded)
            return SCPE_NXM;

        *value = rom[addr - S375_ROM_BASE];
        return SCPE_OK;
    }

    return SCPE_NXM;
}

t_stat s375_write_byte(t_addr addr, uint8 value)
{
    if (addr < S375_RAM_SIZE) {
        ram[addr] = value;
        return SCPE_OK;
    }

    if (addr >= S375_ROM_BASE &&
        addr < S375_ROM_BASE + S375_ROM_SIZE)
        return SCPE_RO;

    return SCPE_NXM;
}

t_stat s375_load_rom(FILE *ptr)
{
    uint8 buffer[S375_ROM_SIZE];
    size_t count;
    int extra;

    count = fread(buffer, 1, sizeof(buffer), ptr);
    if (ferror(ptr))
        return SCPE_IOERR;

    if (count != sizeof(buffer))
        return SCPE_FMT;

    extra = fgetc(ptr);
    if (ferror(ptr))
        return SCPE_IOERR;

    if (extra != EOF)
        return SCPE_FMT;

    memcpy(rom, buffer, sizeof(rom));
    rom_loaded = TRUE;

    return sim_messagef(SCPE_OK,
        "Loaded 8192 ROM bytes at 00800000-00801FFF\n");
}
