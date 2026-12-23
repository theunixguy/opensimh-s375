/* SPDX-License-Identifier: MIT */
/* Symmetric 375 initial peripheral models.
 *
 * Register layout corroborated by original Monitor 1.11
 * firmware and recovered Symmetric serial driver definitions.
 */

#include "s375_io.h"
#include "sim_console.h"

#define LANCE_BASE 0x900200u
#define DUART_BASE 0xfff200u

static uint16 lance_rap;
static uint16 lance_csr3;

static uint8 duart_regs[16];
static uint8 duart_mr[2];
static unsigned duart_mr_pointer;
static t_bool duart_rx_enabled;
static t_bool duart_tx_enabled;
static t_bool duart_timer_running;
static uint8 duart_output;

void s375_io_reset(void)
{
    lance_rap = 0;
    lance_csr3 = 0;

    memset(duart_regs, 0, sizeof(duart_regs));
    memset(duart_mr, 0, sizeof(duart_mr));

    duart_mr_pointer = 0;
    duart_rx_enabled = FALSE;
    duart_tx_enabled = FALSE;
    duart_timer_running = FALSE;
    duart_output = 0;
}

int s375_io_mapped(t_addr addr)
{
    return (addr >= LANCE_BASE && addr < LANCE_BASE + 4) ||
           (addr >= DUART_BASE && addr < DUART_BASE + 32);
}

t_stat s375_io_read(t_addr addr, uint8 *value)
{
    unsigned reg;

    if (addr >= LANCE_BASE && addr < LANCE_BASE + 4) {
        unsigned offset = addr - LANCE_BASE;
        uint16 word;

        if (offset >= 2)
            word = lance_rap;
        else if (lance_rap == 3)
            word = lance_csr3;
        else
            return STOP_HW;

        *value = (uint8)(word >> ((offset & 1) * 8));
        return SCPE_OK;
    }

    if (addr < DUART_BASE || addr >= DUART_BASE + 32 ||
        (addr & 1))
        return STOP_HW;

    reg = (addr - DUART_BASE) / 2;

    switch (reg) {
    case 0:
        *value = duart_mr[duart_mr_pointer];
        duart_mr_pointer = 1;
        break;

    case 1:
        /* Instantaneous transmitter; no receive input yet. */
        *value = duart_tx_enabled ? 0x0c : 0;
        break;

    case 3:
        *value = 0;
        break;

    case 13:
        /* Provisional strap selection: baud table entry 2. */
        *value = 0x40;
        break;

    case 14:
        duart_timer_running = TRUE;
        *value = 0;
        break;

    case 15:
        duart_timer_running = FALSE;
        *value = 0;
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}

t_stat s375_io_write(t_addr addr, uint8 value)
{
    unsigned reg;

    if (addr >= LANCE_BASE && addr < LANCE_BASE + 4) {
        unsigned offset = addr - LANCE_BASE;
        unsigned shift = (offset & 1) * 8;
        uint16 *word;

        if (offset >= 2)
            word = &lance_rap;
        else if (lance_rap == 3)
            word = &lance_csr3;
        else
            return STOP_HW;

        *word = (*word & ~(0xffu << shift)) |
                ((uint16)value << shift);

        return SCPE_OK;
    }

    if (addr < DUART_BASE || addr >= DUART_BASE + 32 ||
        (addr & 1))
        return STOP_HW;

    reg = (addr - DUART_BASE) / 2;

    switch (reg) {
    case 0:
        duart_mr[duart_mr_pointer] = value;
        duart_mr_pointer = 1;
        break;

    case 1:
        /* Clock selection. */
        duart_regs[reg] = value;
        break;

    case 2:
        if (value & 0x01)
            duart_rx_enabled = TRUE;
        if (value & 0x02)
            duart_rx_enabled = FALSE;
        if (value & 0x04)
            duart_tx_enabled = TRUE;
        if (value & 0x08)
            duart_tx_enabled = FALSE;

        switch (value & 0x70) {
        case 0x10:
            duart_mr_pointer = 0;
            break;
        case 0x20:
            duart_rx_enabled = FALSE;
            break;
        case 0x30:
            duart_tx_enabled = FALSE;
            break;
        }

        break;

    case 3:
        if (duart_tx_enabled)
            return sim_putchar(value);
        break;

    case 4:
    case 5:
    case 6:
    case 7:
    case 13:
        /* Control, interrupt mask and timer configuration. */
        duart_regs[reg] = value;
        break;

    case 14:
        duart_output |= value;
        break;

    case 15:
        duart_output &= ~value;
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}
