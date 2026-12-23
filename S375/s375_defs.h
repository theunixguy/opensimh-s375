/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: common definitions */

#ifndef S375_DEFS_H
#define S375_DEFS_H

#include "sim_defs.h"
#include "scp.h"

#define STOP_NOCPU 1
#define STOP_IBKPT 2
#define STOP_HW 3

/* Initial physical memory configuration. */
#define S375_RAM_SIZE 0x800000u
#define S375_ROM_BASE 0x800000u
#define S375_ROM_SIZE 0x002000u

t_stat s375_read_byte(t_addr addr, uint8 *value);
t_stat s375_write_byte(t_addr addr, uint8 value);
t_stat s375_load_rom(FILE *ptr);

extern DEVICE cpu_dev;
extern UNIT cpu_unit;
extern REG cpu_reg[];

#endif
