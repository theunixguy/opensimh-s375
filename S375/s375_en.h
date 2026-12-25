/* SPDX-License-Identifier: MIT */
#ifndef S375_EN_H
#define S375_EN_H

#include "s375_defs.h"

void s375_en_reset(void);
int s375_en_mapped(t_addr addr);
t_stat s375_en_read(t_addr addr, uint8 *value);
t_stat s375_en_write(t_addr addr, uint8 value);
t_bool s375_en_irq_pending(void);

void s375_en_tick(void);

#endif
