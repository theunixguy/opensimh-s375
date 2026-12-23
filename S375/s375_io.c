/* SPDX-License-Identifier: MIT */
/* Symmetric 375 initial peripheral models.
 *
 * Register layout corroborated by original Monitor 1.11
 * firmware and recovered Symmetric serial driver definitions.
 */

#include "s375_io.h"
#include "sim_console.h"

#define LANCE_BASE 0x900200u
/* Monitor 1.11 canonical console address. */
#define DUART_BASE 0xfff200u

/*
 * Provisional compatibility alias used by historical
 * standalone bootstrap software.
 *
 * Exact physical address decoding remains unverified.
 */
#define DUART_LEGACY_BASE 0xa00000u

#define DUART_ADDRESS(a) \
    (((a) >= DUART_BASE && (a) < DUART_BASE + 32) || \
     ((a) >= DUART_LEGACY_BASE && (a) < DUART_LEGACY_BASE + 32))

static t_addr duart_canonical_address(t_addr addr)
{
    if (addr >= DUART_LEGACY_BASE &&
        addr < DUART_LEGACY_BASE + 32)
        return DUART_BASE + (addr - DUART_LEGACY_BASE);

    return addr;
}

static uint16 lance_rap;
static uint16 lance_csr3;

static uint8 duart_regs[16];
static uint8 duart_mr[2];
static unsigned duart_mr_pointer;
static t_bool duart_rx_enabled;
static t_bool duart_tx_enabled;
static t_bool duart_timer_running;
static uint8 duart_output;

/*
 * Initial WD1010-compatible read-only floppy controller.
 * Drive 3: 80 cylinders, 2 heads, 5 sectors, 1024 bytes.
 */

#define WD_BASE 0xfffc00u

/* Provisional legacy physical address used by wdboot.s. */
#define WD_LEGACY_BASE 0xb00000u
#define WD_ADDRESS(a) \
    (((a) >= WD_BASE && (a) < WD_BASE + 16) || \
     ((a) >= WD_LEGACY_BASE && (a) < WD_LEGACY_BASE + 16))
#define WD_SECTOR_SIZE 1024u
#define WD_IMAGE_SIZE (80u * 2u * 5u * WD_SECTOR_SIZE)

static uint8 wd_regs[8];
static uint8 wd_error;
static uint8 wd_sector_data[WD_SECTOR_SIZE];
static unsigned wd_position;
static unsigned wd_remaining;

static UNIT wd_unit[4] = {
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_IMAGE_SIZE) }
};

static void wd_controller_reset(void)
{
    memset(wd_regs, 0, sizeof(wd_regs));
    wd_error = 0;
    wd_position = 0;
    wd_remaining = 0;
}

static t_stat wd_reset(DEVICE *dptr)
{
    wd_controller_reset();
    return SCPE_OK;
}

static t_stat wd_attach(UNIT *uptr, CONST char *cptr)
{
    int32 saved_switches = sim_switches;
    t_stat status;

    if (uptr != &wd_unit[3])
        return SCPE_ARG;

    /* Historical media must never be modified. */
    sim_switches |= SWMASK('R');
    status = attach_unit(uptr, cptr);
    sim_switches = saved_switches;

    if (status != SCPE_OK)
        return status;

    if (fseek(uptr->fileref, 0, SEEK_END) != 0 ||
        ftell(uptr->fileref) != WD_IMAGE_SIZE ||
        fseek(uptr->fileref, 0, SEEK_SET) != 0) {
        detach_unit(uptr);
        return SCPE_ARG;
    }

    wd_controller_reset();
    return SCPE_OK;
}

DEVICE wd_dev = {
    .name = "WD",
    .units = wd_unit,
    .numunits = 4,
    .aradix = 16,
    .awidth = 20,
    .aincr = 1,
    .dradix = 16,
    .dwidth = 8,
    .reset = wd_reset,
    .attach = wd_attach,
    .detach = detach_unit
};

static unsigned wd_drive(void)
{
    return (wd_regs[6] >> 3) & 3;
}

static t_bool wd_ready(void)
{
    return wd_drive() == 3 &&
           (wd_unit[3].flags & UNIT_ATT) &&
           wd_unit[3].fileref != NULL;
}

static t_stat wd_port_read(t_addr addr, uint8 *value)
{
    unsigned reg = (addr & 15u) / 2;

    if (addr & 1)
        return STOP_HW;

    switch (reg) {
    case 0:
        if (!wd_remaining)
            return STOP_HW;

        *value = wd_sector_data[wd_position++];
        --wd_remaining;

        if (!wd_remaining)
            wd_regs[2] = 0;

        break;

    case 1:
        *value = wd_error;
        break;

    case 7:
        /* Other drive geometries are not implemented yet. */
        if (wd_drive() != 3)
            return STOP_HW;

        *value = wd_ready() ? 0x50 : 0;

        if (wd_error)
            *value |= 0x01;
        if (wd_remaining)
            *value |= 0x08;

        break;

    default:
        *value = wd_regs[reg];
        break;
    }

    return SCPE_OK;
}

static t_stat wd_port_write(t_addr addr, uint8 value)
{
    unsigned reg = (addr & 15u) / 2;
    unsigned cylinder, head, sector;
    unsigned long offset;

    if (addr & 1)
        return STOP_HW;

    if (reg == 0)
        return STOP_HW;

    wd_regs[reg] = value;

    if (reg != 7)
        return SCPE_OK;

    wd_remaining = 0;
    wd_position = 0;
    wd_error = 0;

    if (!wd_ready()) {
        wd_error = 0x04;
        return SCPE_OK;
    }

    switch (value & 0xf0) {
    case 0x10:
        /* Restore to cylinder zero. */
        wd_regs[4] = wd_regs[5] = 0;
        return SCPE_OK;

    case 0x20:
        /* Initial model supports single-sector CRC reads. */
        cylinder = wd_regs[4] | ((unsigned)wd_regs[5] << 8);
        head = wd_regs[6] & 7;
        sector = wd_regs[3];

        if ((wd_regs[6] & 0xe0) != 0x40 ||
            wd_regs[2] != 1 ||
            cylinder >= 80 ||
            head >= 2 ||
            sector < 1 || sector > 5) {
            wd_error = 0x10;
            return SCPE_OK;
        }

        offset = ((cylinder * 2 + head) * 5 + sector - 1)
                 * WD_SECTOR_SIZE;

        if (fseek(wd_unit[3].fileref, offset, SEEK_SET) != 0 ||
            fread(wd_sector_data, 1, WD_SECTOR_SIZE,
                  wd_unit[3].fileref) != WD_SECTOR_SIZE) {
            wd_error = 0x40;
            return SCPE_OK;
        }

        wd_remaining = WD_SECTOR_SIZE;
        return SCPE_OK;

    default:
        /* Reject writes, formatting and unknown commands. */
        wd_error = 0x04;
        return SCPE_OK;
    }
}

void s375_io_reset(void)
{
    lance_rap = 0;
    lance_csr3 = 0;
    wd_controller_reset();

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
           DUART_ADDRESS(addr) ||
           WD_ADDRESS(addr);
}

t_stat s375_io_read(t_addr addr, uint8 *value)
{
    unsigned reg;

    if WD_ADDRESS(addr)
        return wd_port_read(addr, value);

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

    addr = duart_canonical_address(addr);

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

    if WD_ADDRESS(addr)
        return wd_port_write(addr, value);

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

    addr = duart_canonical_address(addr);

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
