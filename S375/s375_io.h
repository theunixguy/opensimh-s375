/* SPDX-License-Identifier: MIT */
#ifndef S375_IO_H
#define S375_IO_H

#include "s375_defs.h"

void s375_io_reset(void);
void s375_clock_tick(void);
t_bool s375_clock_irq_pending(void);
t_bool s375_console_rx_irq_pending(void);
t_bool s375_console_tx_irq_pending(void);
t_stat s375_console_poll(void);
t_bool s375_wd_irq_pending(void);
int s375_io_mapped(t_addr addr);
t_stat s375_io_read(t_addr addr, uint8 *value);
t_stat s375_io_write(t_addr addr, uint8 value);

uint8 s375_serial_irq_vector(unsigned priority);

#endif
