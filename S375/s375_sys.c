/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: OpenSIMH system interface */

#include "s375_defs.h"

extern DEVICE wd_dev;
extern DEVICE en_dev;
extern DEVICE clk_dev;
extern DEVICE tty1_dev;
extern DEVICE tty2_dev;
extern DEVICE tty3_dev;

char sim_name[64] = "Symmetric 375";

REG *sim_PC = &cpu_reg[0];

int32 sim_emax = 1;

DEVICE *sim_devices[] = {
    &cpu_dev, &wd_dev, &en_dev, &clk_dev,
    &tty1_dev, &tty2_dev, &tty3_dev,
    NULL
};

const char *sim_stop_messages[SCPE_BASE] = {
    "Unknown error",
    "Instruction or CPU feature not implemented",
    "Breakpoint",
    "Unimplemented hardware register access"
};

t_stat sim_load(FILE *ptr, CONST char *cptr,
                CONST char *fnam, int flag)
{
    if (flag)
        return SCPE_NOFNC;

    if (!(sim_switches & SWMASK('R')) || *cptr)
        return SCPE_ARG;

    return s375_load_rom(ptr);
}

t_stat fprint_sym(FILE *ofile, t_addr addr, t_value *val,
                  UNIT *uptr, int32 sw)
{
    return SCPE_ARG;
}

t_stat parse_sym(CONST char *cptr, t_addr addr,
                 UNIT *uptr, t_value *val, int32 sw)
{
    return SCPE_ARG;
}
