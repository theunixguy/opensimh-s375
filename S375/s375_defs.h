/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: common definitions */

#ifndef S375_DEFS_H
#define S375_DEFS_H

#include "sim_defs.h"
#include "scp.h"

#define STOP_NOCPU 1

extern DEVICE cpu_dev;
extern UNIT cpu_unit;
extern REG cpu_reg[];

#endif
