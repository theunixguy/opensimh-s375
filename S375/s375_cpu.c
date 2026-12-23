/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: initial CPU framework */

#include "s375_defs.h"

static uint32 cpu_pc;
static uint32 cpu_gpr[8];

static t_stat cpu_reset(DEVICE *dptr);

UNIT cpu_unit = {
    UDATA(NULL, UNIT_FIX | UNIT_BINK, S375_RAM_SIZE)
};

static t_stat cpu_examine(t_value *value, t_addr addr,
                          UNIT *uptr, int32 sw)
{
    uint8 byte;
    t_stat status = s375_read_byte(addr, &byte);

    if (status == SCPE_OK)
        *value = byte;

    return status;
}

static t_stat cpu_deposit(t_value value, t_addr addr,
                          UNIT *uptr, int32 sw)
{
    if (value > 0xff)
        return SCPE_ARG;

    return s375_write_byte(addr, (uint8)value);
}

REG cpu_reg[] = {
    { HRDATAD(PC, cpu_pc, 32, "Program counter") },
    { HRDATAD(R0, cpu_gpr[0], 32, "General-purpose register 0") },
    { HRDATAD(R1, cpu_gpr[1], 32, "General-purpose register 1") },
    { HRDATAD(R2, cpu_gpr[2], 32, "General-purpose register 2") },
    { HRDATAD(R3, cpu_gpr[3], 32, "General-purpose register 3") },
    { HRDATAD(R4, cpu_gpr[4], 32, "General-purpose register 4") },
    { HRDATAD(R5, cpu_gpr[5], 32, "General-purpose register 5") },
    { HRDATAD(R6, cpu_gpr[6], 32, "General-purpose register 6") },
    { HRDATAD(R7, cpu_gpr[7], 32, "General-purpose register 7") },
    { NULL }
};

DEVICE cpu_dev = {
    .name = "CPU",
    .units = &cpu_unit,
    .registers = cpu_reg,
    .numunits = 1,
    .aradix = 16,
    .awidth = 24,
    .aincr = 1,
    .dradix = 16,
    .dwidth = 8,
    .examine = cpu_examine,
    .deposit = cpu_deposit,
    .reset = cpu_reset
};

static t_stat cpu_reset(DEVICE *dptr)
{
    cpu_pc = 0;
    memset(cpu_gpr, 0, sizeof(cpu_gpr));
    return SCPE_OK;
}

t_stat sim_instr(void)
{
    return STOP_NOCPU;
}
