/* SPDX-License-Identifier: MIT */
#ifndef S375_IO_H
#define S375_IO_H

#include "s375_defs.h"

void s375_io_reset(void);
int s375_io_mapped(t_addr addr);
t_stat s375_io_read(t_addr addr, uint8 *value);
t_stat s375_io_write(t_addr addr, uint8 value);

#endif
