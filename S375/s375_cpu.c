/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: initial CPU framework */

#include "s375_defs.h"
#include "ns32016_core.h"

static NS32016_STATE cpu;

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
    { HRDATAD(PC, cpu.pc, 32, "Program counter") },
    { HRDATAD(R0, cpu.r[0], 32, "General-purpose register 0") },
    { HRDATAD(R1, cpu.r[1], 32, "General-purpose register 1") },
    { HRDATAD(R2, cpu.r[2], 32, "General-purpose register 2") },
    { HRDATAD(R3, cpu.r[3], 32, "General-purpose register 3") },
    { HRDATAD(R4, cpu.r[4], 32, "General-purpose register 4") },
    { HRDATAD(R5, cpu.r[5], 32, "General-purpose register 5") },
    { HRDATAD(R6, cpu.r[6], 32, "General-purpose register 6") },
    { HRDATAD(R7, cpu.r[7], 32, "General-purpose register 7") },
    { HRDATAD(SB, cpu.sb, 32, "Static base") },
    { HRDATAD(FP, cpu.fp, 32, "Frame pointer") },
    { HRDATAD(SP0, cpu.sp0, 32, "Interrupt stack pointer") },
    { HRDATAD(SP1, cpu.sp1, 32, "User stack pointer") },
    { HRDATAD(INTBASE, cpu.intbase, 32, "Interrupt base") },
    { HRDATAD(PSR, cpu.psr, 16, "Processor status") },
    { HRDATAD(MOD, cpu.mod, 16, "Module register") },
    { HRDATAD(CFG, cpu.cfg, 32, "Configuration register") },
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
    memset(&cpu, 0, sizeof(cpu));
    return SCPE_OK;
}

static t_stat cpu_bus_read(t_addr addr, uint8 *value)
{
    if (addr == 0x7ffe00u || addr == 0xfffe00u)
        return STOP_HW;

    return s375_read_byte(addr, value);
}

static t_stat cpu_bus_write(t_addr addr, uint8 value)
{
    if (addr == 0x7ffe00u || addr == 0xfffe00u)
        return STOP_HW;

    return s375_write_byte(addr, value);
}

t_stat sim_instr(void)
{
    t_stat status;

    for (;;) {
        if (sim_interval <= 0) {
            status = sim_process_event();
            if (status != SCPE_OK)
                return status;
        }

        if (sim_brk_summ && sim_brk_test(cpu.pc, SWMASK('E')))
            return STOP_IBKPT;

        status = ns32016_step(&cpu, cpu_bus_read, cpu_bus_write);
        if (status != SCPE_OK)
            return status;

        --sim_interval;
    }
}
