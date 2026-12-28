/* SPDX-License-Identifier: MIT */
/* Symmetric 375 initial peripheral models.
 *
 * Register layout corroborated by original Monitor 1.11
 * firmware and recovered Symmetric serial driver definitions.
 */

#include "s375_io.h"
#include "sim_timer.h"
#include "s375_en.h"
#include "sim_console.h"
#include "sim_tmxr.h"

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif


/* Monitor 1.11 physical SCSI controller registers. */
#define SCSI_BASE 0xfff000u
#define SCSI_STATUS_REG  0x17u
#define SCSI_COMMAND_REG 0x18u
#define SCSI_DATA_REG    0x19u
#define SCSI_ASR_INT     0x80u
#define SCSI_OWNID_EAF   0x08u
#define SCSI_CMD_RESET   0x00u
/* Monitor 1.11 canonical console address. */
#define DUART_BASE 0xfff200u

/*
 * Additional USART bank, identified by CP_Usart in the
 * recovered Symmetric sources.
 *
 * Initial model implements only the control register accessed
 * by the original Release 4 kernel during SCSI initialization.
 */
#define CP_USART_BASE    0xfffa00u
#define CP_USART_CONTROL (CP_USART_BASE + 0x18u)

static uint8 cp_usart_control;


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

/*
 * Secondary 2681 DUART system clock.
 * Register programming verified against original kernel.
 * Timing is provisional, not cycle accurate.
 */
#define CLOCK_BASE        0xfff600u
#define CLOCK_LEGACY_BASE 0xc00000u

/* Secondary DUART physical mapping used by the 1986 kernel. */
#define CLOCK_ADDRESS(a) \
    (((a) >= CLOCK_BASE && (a) < CLOCK_BASE + 32) || \
     ((a) >= CLOCK_LEGACY_BASE && (a) < CLOCK_LEGACY_BASE + 32))

static t_addr clock_canonical_address(t_addr addr)
{
    if (addr >= CLOCK_LEGACY_BASE &&
        addr < CLOCK_LEGACY_BASE + 32)
        return CLOCK_BASE + (addr - CLOCK_LEGACY_BASE);

    return addr;
}

#define CLOCK_CNT_INT 0x08u
#define CLOCK_DIVIDER 16u
#define CLOCK_COUNTER_HZ 230400u

static uint8 clock_acr;
static uint8 clock_imr;
static uint8 clock_isr;
static uint16 clock_reload;
static uint32 clock_counter;
static unsigned clock_divider;
static t_bool clock_running;
static t_bool clock_step_mode;

/*
 * Secondary DUART counter expiration.
 *
 * The recovered Symmetric clock driver specifies a
 * 3.6864 MHz crystal divided by 16.
 *
 * Normal operation schedules a one-shot expiration through
 * OpenSIMH's calibrated microsecond event scheduler.
 */

static t_stat clock_service(UNIT *uptr)
{
    if (clock_running && !clock_step_mode) {
        clock_counter = 0;
        clock_isr |= CLOCK_CNT_INT;
        clock_running = FALSE;
    }

    return SCPE_OK;
}

static UNIT clock_unit = {
    UDATA(clock_service, 0, 0)
};

DEVICE clk_dev = {
    .name = "CLK",
    .units = &clock_unit,
    .numunits = 1,
    .aradix = 16,
    .awidth = 16,
    .aincr = 1,
    .dradix = 16,
    .dwidth = 16
};

/*
 * Convert the remaining scheduled time back into
 * hardware counter ticks for counter-register reads.
 */

static uint32 clock_remaining(void)
{
    double usecs;
    uint32 remaining;

    if (!clock_running || clock_step_mode)
        return clock_counter;

    usecs = sim_activate_time_usecs(&clock_unit);

    if (usecs <= 0)
        return 0;

    remaining = (uint32)(
        usecs * CLOCK_COUNTER_HZ / 1000000.0 + 0.999999
    );

    if (remaining > clock_counter)
        remaining = clock_counter;

    return remaining;
}


static void wd_tick(void);

void s375_clock_tick(void)
{
    s375_en_tick();
    wd_tick();

    if (!clock_running || !clock_step_mode)
        return;

    if (++clock_divider < CLOCK_DIVIDER)
        return;

    clock_divider = 0;

    if (clock_counter && --clock_counter == 0) {
        clock_isr |= CLOCK_CNT_INT;
        clock_running = FALSE;
    }
}

t_bool s375_clock_irq_pending(void)
{
    return (clock_isr & clock_imr & CLOCK_CNT_INT) != 0;
}

static t_stat clock_read(t_addr addr, uint8 *value)
{
    switch (addr - CLOCK_BASE) {
    case 0x0a:
        *value = clock_isr;
        break;

    case 0x0c:
        *value = (uint8)(clock_remaining() >> 8);
        break;

    case 0x0e:
        *value = (uint8)clock_remaining();
        break;

    case 0x1c:
        sim_cancel(&clock_unit);

        clock_counter = clock_reload ?
                        clock_reload : 65536u;
        clock_divider = 0;
        clock_running = TRUE;
        *value = 0;

        if (!clock_step_mode) {
            uint32 usecs = (uint32)(
                ((t_uint64)clock_counter * 1000000u +
                 CLOCK_COUNTER_HZ - 1u) /
                 CLOCK_COUNTER_HZ
            );

            return sim_activate_after(&clock_unit, usecs);
        }

        break;

    case 0x1e:
        clock_counter = clock_remaining();
        sim_cancel(&clock_unit);
        clock_running = FALSE;
        clock_isr &= ~CLOCK_CNT_INT;
        *value = 0;
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}

static t_stat clock_write(t_addr addr, uint8 value)
{
    switch (addr - CLOCK_BASE) {
    case 0x08:
        clock_acr = value;
        break;

    case 0x0a:
        clock_imr = value;
        break;

    case 0x0c:
        clock_reload = (clock_reload & 0x00ffu) |
                       ((uint16)value << 8);
        break;

    case 0x0e:
        clock_reload = (clock_reload & 0xff00u) |
                       value;
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}


/*
 * Preliminary WD33C93 indirect register interface.
 * Commands complete synchronously for now.
 * SCSI targets, DMA and external interrupt delivery
 * are not yet implemented.
 */
static uint8 scsi_select;
static uint8 scsi_regs[0x19];
static uint8 scsi_aux;

static void scsi_reset_command(void)
{
    memset(&scsi_regs[1], 0, sizeof(scsi_regs) - 1);

    scsi_regs[SCSI_STATUS_REG] =
        (scsi_regs[0] & SCSI_OWNID_EAF) ? 1 : 0;

    scsi_aux = SCSI_ASR_INT;
}

static uint8 duart_regs[16];
static uint8 duart_mr[2];
static unsigned duart_mr_pointer;
static t_bool duart_rx_enabled;
static t_bool duart_tx_enabled;
static t_bool duart_timer_running;
static uint8 duart_output;
static uint8 duart_rx_fifo[3];
static unsigned duart_rx_count;
static unsigned duart_poll_divider;

/*
 * MC2681 MR1 bits 1:0 select five through eight data bits.
 * The host console transports character data, not parity bits.
 */
static uint8 duart_data_mask(void)
{
    return (uint8)((1u << (5u + (duart_mr[0] & 3u))) - 1u);
}

/*
 * Symmetric S375 console interrupt wiring:
 *
 * OP4: channel A receiver ready
 * OP6: channel A transmitter ready
 *
 * These dedicated outputs are independent of the IMR.
 * Recovered rs2681reg.h and rs2681.c configure OPCR=0xf4.
 */
static t_bool duart_rx_ready(void)
{
    return duart_rx_enabled &&
        ((duart_mr[0] & 0x40) ?
         duart_rx_count == 3 : duart_rx_count != 0);
}

t_bool s375_console_rx_irq_pending(void)
{
    return (duart_regs[13] & 0x10) && duart_rx_ready();
}

t_bool s375_console_tx_irq_pending(void)
{
    return (duart_regs[13] & 0x40) && duart_tx_enabled;
}


/*
 * Auxiliary Signetics 2681 serial channels.
 *
 * tty1: UART0 channel B
 * tty2: UART1 channel A
 * tty3: UART1 channel B
 *
 * Original Symmetric interrupt vectors: 0x18 through 0x1d.
 * Host terminal transport uses OpenSIMH TMXR.
 *
 * Initial model assumes local carrier and does not yet emulate
 * physical modem transitions or precise baud-rate timing.
 */

typedef struct {
    uint8 mr[2];
    unsigned mr_pointer;
    uint8 csr;
    t_bool rx_enabled;
    t_bool tx_enabled;
    uint8 rx_fifo[3];
    unsigned rx_count;
    t_bool tx_pending;
    uint8 tx_data;
} S375_AUX_UART;

static S375_AUX_UART aux_uart[3];
static uint8 aux_opcr;
static uint8 aux_output;

static TMLN aux_lines[3];

static TMXR aux_mux[3] = {
    { 1, 0, 0, &aux_lines[0] },
    { 1, 0, 0, &aux_lines[1] },
    { 1, 0, 0, &aux_lines[2] }
};

static UNIT aux_units[3] = {
    { UDATA(NULL, UNIT_ATTABLE | TT_MODE_7B, 0) },
    { UDATA(NULL, UNIT_ATTABLE | TT_MODE_7B, 0) },
    { UDATA(NULL, UNIT_ATTABLE | TT_MODE_7B, 0) }
};

static t_stat aux_attach(UNIT *uptr, CONST char *cptr)
{
    unsigned n = (unsigned)(uptr - aux_units);
    return tmxr_attach(&aux_mux[n], uptr, cptr);
}

static t_stat aux_detach(UNIT *uptr)
{
    unsigned n = (unsigned)(uptr - aux_units);
    t_stat status = tmxr_detach(&aux_mux[n], uptr);

    if (status == SCPE_OK) {
        aux_uart[n].rx_count = 0;
        aux_uart[n].tx_pending = FALSE;
    }

    return status;
}

/*
 * Standard OpenSIMH terminal character modes.
 * These describe the attached terminal, not the UART.
 */
static MTAB aux_mod[] = {
    { TT_MODE, TT_MODE_7B, "7B", "7B", NULL },
    { TT_MODE, TT_MODE_8B, "8B", "8B", NULL },
    { 0 }
};

#define AUX_DEVICE(dev, label, n) \
DEVICE dev = { \
    .name = label, \
    .units = &aux_units[n], \
    .numunits = 1, \
    .modifiers = aux_mod, \
    .aradix = 16, \
    .awidth = 16, \
    .aincr = 1, \
    .dradix = 16, \
    .dwidth = 8, \
    .attach = aux_attach, \
    .detach = aux_detach \
}

AUX_DEVICE(tty1_dev, "TTY1", 0);
AUX_DEVICE(tty2_dev, "TTY2", 1);
AUX_DEVICE(tty3_dev, "TTY3", 2);

#undef AUX_DEVICE

static uint8 aux_mask(unsigned n)
{
    return (uint8)((1u << (5u + (aux_uart[n].mr[0] & 3u))) - 1u);
}

static t_bool aux_rx_ready(unsigned n)
{
    S375_AUX_UART *p = &aux_uart[n];

    return p->rx_enabled &&
        ((p->mr[0] & 0x40) ?
         p->rx_count == 3 : p->rx_count != 0);
}

static t_bool aux_tx_ready(unsigned n)
{
    return aux_uart[n].tx_enabled &&
           !aux_uart[n].tx_pending;
}

static void aux_uart_reset(void)
{
    memset(aux_uart, 0, sizeof(aux_uart));
    aux_opcr = 0;
    aux_output = 0;
}

static uint8 aux_isr(unsigned n)
{
    uint8 status = 0;

    if (aux_tx_ready(n))
        status |= 1;
    if (aux_rx_ready(n))
        status |= 2;

    return status;
}

static void aux_poll(void)
{
    unsigned n;
    int32 c;

    for (n = 0; n < 3; ++n) {
        S375_AUX_UART *p = &aux_uart[n];
        TMLN *lp = &aux_lines[n];

        if (!(aux_units[n].flags & UNIT_ATT))
            continue;

        if (tmxr_poll_conn(&aux_mux[n]) >= 0)
            lp->rcve = 1;

        tmxr_poll_rx(&aux_mux[n]);
        tmxr_poll_tx(&aux_mux[n]);

        if (!lp->conn) {
            p->tx_pending = FALSE;
            continue;
        }

        if (p->tx_pending &&
            tmxr_putc_ln(lp, p->tx_data) != SCPE_STALL)
            p->tx_pending = FALSE;

        while (p->rx_enabled && p->rx_count < 3) {
            c = tmxr_getc_ln(lp);

            if (!(c & TMXR_VALID))
                break;

            p->rx_fifo[p->rx_count++] =
                (uint8)sim_tt_inpcvt(
                    c & 0xff,
                    TT_GET_MODE(aux_units[n].flags)
                ) & aux_mask(n);
        }
    }
}

static t_stat aux_read(unsigned n, unsigned reg, uint8 *value)
{
    S375_AUX_UART *p = &aux_uart[n];

    switch (reg) {
    case 0:
        *value = p->mr[p->mr_pointer];
        p->mr_pointer = 1;
        break;

    case 1:
        *value = aux_tx_ready(n) ? 0x0c : 0;

        if (p->rx_enabled && p->rx_count)
            *value |= 1;
        if (p->rx_count == 3)
            *value |= 2;
        break;

    case 3:
        *value = 0;
        if (p->rx_count) {
            *value = p->rx_fifo[0];
            --p->rx_count;
            memmove(p->rx_fifo, p->rx_fifo + 1,
                    p->rx_count);
        }
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}

static t_stat aux_write(unsigned n, unsigned reg, uint8 value)
{
    S375_AUX_UART *p = &aux_uart[n];

    switch (reg) {
    case 0:
        p->mr[p->mr_pointer] = value;
        p->mr_pointer = 1;
        break;

    case 1:
        p->csr = value;
        break;

    case 2:
        if (value & 1)
            p->rx_enabled = TRUE;
        if (value & 2)
            p->rx_enabled = FALSE;
        if (value & 4)
            p->tx_enabled = TRUE;
        if (value & 8)
            p->tx_enabled = FALSE;

        switch (value & 0x70) {
        case 0x10:
            p->mr_pointer = 0;
            break;
        case 0x20:
            p->rx_enabled = FALSE;
            p->rx_count = 0;
            break;
        case 0x30:
            p->tx_enabled = FALSE;
            p->tx_pending = FALSE;
            break;
        }
        break;

    case 3:
        if (aux_tx_ready(n) && aux_lines[n].conn) {
            int32 c = sim_tt_outcvt(
                value & aux_mask(n),
                TT_GET_MODE(aux_units[n].flags)
            );

            if (c < 0)
                break;

            p->tx_data = (uint8)c;
            p->tx_pending =
                tmxr_putc_ln(&aux_lines[n], p->tx_data)
                    == SCPE_STALL;
            tmxr_poll_tx(&aux_mux[n]);
        }
        break;

    default:
        return STOP_HW;
    }

    return SCPE_OK;
}

/*
 * Preserve the established hardware IPL masking behavior.
 * OP4/OP5: receive interrupts for channels A/B.
 * OP6/OP7: transmit interrupts for channels A/B.
 */
uint8 s375_serial_irq_vector(unsigned priority)
{
    unsigned n;

    if (priority < 3 && s375_console_rx_irq_pending())
        return 0x16;

    if (priority < 2 && s375_console_tx_irq_pending())
        return 0x17;

    for (n = 0; n < 3; ++n) {
        unsigned channel = (n + 1) & 1;
        uint8 opcr = n == 0 ? duart_regs[13] : aux_opcr;

        if (priority < 3 &&
            (opcr & (0x10u << channel)) &&
            aux_rx_ready(n))
            return 0x18 + n * 2;

        if (priority < 2 &&
            (opcr & (0x40u << channel)) &&
            aux_tx_ready(n))
            return 0x19 + n * 2;
    }

    return 0;
}

t_stat s375_console_poll(void)
{
    t_stat c;

    if (++duart_poll_divider < 1024)
        return SCPE_OK;

    duart_poll_divider = 0;
    aux_poll();

    /* Leave redirected SIMH command streams untouched. */
#ifdef _WIN32
    if (!_isatty(_fileno(stdin)))
#else
    if (!isatty(fileno(stdin)))
#endif
        return SCPE_OK;

    c = sim_poll_kbd();

    if (c == SCPE_OK)
        return SCPE_OK;

    if (!(c & SCPE_KFLAG))
        return c;

    if (duart_rx_enabled && duart_rx_count < 3)
        duart_rx_fifo[duart_rx_count++] = (uint8)c & duart_data_mask();

    return SCPE_OK;
}

/*
 * WD1010-compatible disk controller with explicit writable media.
 * Drives 0-2: 1024 cylinders, 8 heads, 9 sectors, 1024 bytes.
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

#define WD_HD_CYLINDERS 1024u
#define WD_HD_HEADS 8u
#define WD_HD_SECTORS 9u
#define WD_HD_IMAGE_SIZE (WD_HD_CYLINDERS * WD_HD_HEADS * \
                          WD_HD_SECTORS * WD_SECTOR_SIZE)

static uint8 wd_regs[8];
static uint8 wd_error;
static t_bool wd_irq_pending;
#define WD_WRITE_DELAY_TICKS 4096u
static unsigned wd_completion_ticks;

t_bool s375_wd_irq_pending(void)
{
    return wd_irq_pending;
}
static uint8 wd_sector_data[WD_SECTOR_SIZE];
static unsigned wd_position;
static unsigned wd_remaining;
static t_bool wd_writing;
static unsigned long wd_write_offset;
static unsigned wd_write_drive;

static UNIT wd_unit[4] = {
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_HD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_HD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_HD_IMAGE_SIZE) },
    { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_FIX, WD_IMAGE_SIZE) }
};

static void wd_controller_reset(void)
{
    wd_completion_ticks = 0;
    wd_irq_pending = FALSE;
    memset(wd_regs, 0, sizeof(wd_regs));
    wd_error = 0;
    wd_position = 0;
    wd_remaining = 0;
    wd_writing = FALSE;
    wd_write_offset = 0;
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

    unsigned long expected_size =
        uptr == &wd_unit[3] ? WD_IMAGE_SIZE : WD_HD_IMAGE_SIZE;

    /*
     * Default to read-only attachment.
     * Explicit -W permits a disposable writable working image.
     */
    if ((sim_switches & SWMASK('R')) &&
        (sim_switches & SWMASK('W')))
        return SCPE_ARG;

    if (!(sim_switches & SWMASK('W')))
        sim_switches |= SWMASK('R');

    sim_switches &= ~SWMASK('W');
    status = attach_unit(uptr, cptr);
    sim_switches = saved_switches;

    if (status != SCPE_OK)
        return status;

    if (fseek(uptr->fileref, 0, SEEK_END) != 0 ||
        ftell(uptr->fileref) != (long)expected_size ||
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

/* Optional hard disk controller diagnostics. */
static void wd_trace(const char *event)
{
    static FILE *fp;
    const char *path = getenv("S375_WD_TRACE");

    if (!path)
        return;

    if (!fp)
        fp = fopen(path, "a");

    if (!fp)
        return;

    fprintf(fp,
            "%s drive=%u cmd=%02x cyl=%u head=%u sector=%u "
            "count=%u remaining=%u irq=%u error=%02x sdh=%02x\n",
            event, wd_drive(), wd_regs[7],
            wd_regs[4] | ((unsigned)wd_regs[5] << 8),
            wd_regs[6] & 7, wd_regs[3], wd_regs[2],
            wd_remaining, (unsigned)wd_irq_pending,
            wd_error, wd_regs[6]);

    fflush(fp);
}

static t_bool wd_ready(void)
{
    UNIT *uptr = &wd_unit[wd_drive()];

    return (uptr->flags & UNIT_ATT) &&
           uptr->fileref != NULL;
}

/* Advance independently of the DUART clock configuration. */
static void wd_tick(void)
{
    if (wd_completion_ticks && --wd_completion_ticks == 0) {
        wd_irq_pending = TRUE;
        wd_trace("WRITE COMPLETE");
    }
}

static t_stat wd_port_read(t_addr addr, uint8 *value)
{
    unsigned reg = (addr & 15u) / 2;

    if (addr & 1)
        return STOP_HW;

    switch (reg) {
    case 0:
        if (!wd_remaining || wd_writing)
            return STOP_HW;

        *value = wd_sector_data[wd_position++];
        --wd_remaining;

        if (!wd_remaining) {
            wd_regs[2] = 0;
            wd_trace("READ COMPLETE");
        }

        break;

    case 1:
        *value = wd_error;
        break;

    case 7:
        if (wd_irq_pending)
            wd_trace("STATUS ACK");

        wd_irq_pending = FALSE;
        *value = wd_ready() ? 0x50 : 0;

        if (wd_error)
            *value |= 0x01;
        if (wd_remaining)
            *value |= 0x08;
        if (wd_completion_ticks)
            *value |= 0x80;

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
    unsigned drive, cylinders, heads, sectors, origin;
    unsigned long offset;

    if (addr & 1)
        return STOP_HW;

    if (reg == 0) {
        if (!wd_writing || !wd_remaining)
            return STOP_HW;

        wd_sector_data[wd_position++] = value;

        if (--wd_remaining == 0) {
            UNIT *uptr = &wd_unit[wd_write_drive];

            wd_writing = FALSE;
            wd_regs[2] = 0;

            if (!uptr->fileref || (uptr->flags & UNIT_RO) ||
                fseek(uptr->fileref, wd_write_offset, SEEK_SET) != 0 ||
                fwrite(wd_sector_data, 1, WD_SECTOR_SIZE,
                       uptr->fileref) != WD_SECTOR_SIZE ||
                fflush(uptr->fileref) != 0)
                wd_error = 0x04;

            /* DRQ clears now; media-write completion follows later. */
            wd_irq_pending = FALSE;
            wd_completion_ticks = WD_WRITE_DELAY_TICKS;
            wd_trace("WRITE DATA RECEIVED");
        }

        return SCPE_OK;
    }

    wd_regs[reg] = value;

    if (reg != 7)
        return SCPE_OK;

    /*
     * Command completion is currently synchronous.
     * Keep INTRQ asserted until the status register is read.
     */
    wd_completion_ticks = 0;
    wd_irq_pending = TRUE;

    wd_remaining = 0;
    wd_position = 0;
    wd_writing = FALSE;
    wd_error = 0;

    wd_trace("COMMAND");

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
    case 0x30:
        /* Single-sector transfers using the selected CHS address. */
        drive = wd_drive();
        cylinders = drive == 3 ? 80 : WD_HD_CYLINDERS;
        heads = drive == 3 ? 2 : WD_HD_HEADS;
        sectors = drive == 3 ? 5 : WD_HD_SECTORS;
        origin = drive == 3 ? 1 : 0;

        cylinder = wd_regs[4] | ((unsigned)wd_regs[5] << 8);
        head = wd_regs[6] & 7;
        sector = wd_regs[3];

        if ((wd_regs[6] & 0x60) != 0x40 ||
            wd_regs[2] != 1 ||
            cylinder >= cylinders ||
            head >= heads ||
            sector < origin || sector >= origin + sectors) {
            wd_error = 0x10;
            return SCPE_OK;
        }

        offset = ((cylinder * heads + head) * sectors + sector - origin)
                 * WD_SECTOR_SIZE;

        if ((value & 0xf0) == 0x30) {
            if (wd_unit[drive].flags & UNIT_RO) {
                wd_error = 0x04;
                return SCPE_OK;
            }

            wd_write_offset = offset;
            wd_write_drive = drive;
            wd_writing = TRUE;
            wd_remaining = WD_SECTOR_SIZE;

            /* Assert DRQ; completion IRQ follows the data transfer. */
            wd_irq_pending = FALSE;
            return SCPE_OK;
        }

        if (fseek(wd_unit[drive].fileref, offset, SEEK_SET) != 0 ||
            fread(wd_sector_data, 1, WD_SECTOR_SIZE,
                  wd_unit[drive].fileref) != WD_SECTOR_SIZE) {
            wd_error = 0x40;
            return SCPE_OK;
        }

        wd_remaining = WD_SECTOR_SIZE;
        return SCPE_OK;

    default:
        /* Reject formatting and unknown commands. */
        wd_error = 0x04;
        return SCPE_OK;
    }
}

void s375_io_reset(void)
{
    aux_uart_reset();
    sim_cancel(&clock_unit);

    clock_step_mode =
        getenv("S375_TEST_CLOCK_STEPS") != NULL &&
        strcmp(getenv("S375_TEST_CLOCK_STEPS"), "1") == 0;

    clock_acr = 0;
    clock_imr = 0;
    clock_isr = 0;
    clock_reload = 0;
    clock_counter = 0;
    clock_divider = 0;
    clock_running = FALSE;

    s375_en_reset();
    scsi_select = 0;
    scsi_aux = 0;
    memset(scsi_regs, 0, sizeof(scsi_regs));
    cp_usart_control = 0;
    wd_controller_reset();

    memset(duart_regs, 0, sizeof(duart_regs));
    memset(duart_mr, 0, sizeof(duart_mr));

    duart_mr_pointer = 0;
    duart_rx_enabled = FALSE;
    duart_tx_enabled = FALSE;
    duart_timer_running = FALSE;
    duart_output = 0;
    duart_rx_count = 0;
    duart_poll_divider = 0;
    memset(duart_rx_fifo, 0, sizeof(duart_rx_fifo));
}

int s375_io_mapped(t_addr addr)
{
    if (CLOCK_ADDRESS(addr))
        return TRUE;

    return (addr == CP_USART_CONTROL) ||
           s375_en_mapped(addr) ||
           (addr >= SCSI_BASE && addr < SCSI_BASE + 4) ||
           DUART_ADDRESS(addr) ||
           WD_ADDRESS(addr);
}

t_stat s375_io_read(t_addr addr, uint8 *value)
{
    unsigned reg;

    if (CLOCK_ADDRESS(addr)) {
        unsigned offset = clock_canonical_address(addr) - CLOCK_BASE;
        t_stat status;

        if (offset & 1)
            return STOP_HW;

        reg = offset / 2;

        if (reg < 4)
            return aux_read(1, reg, value);

        if (reg >= 8 && reg <= 11)
            return aux_read(2, reg - 8, value);

        if (reg == 4 || reg == 13) {
            *value = 0;  /* Local carrier asserted. */
            return SCPE_OK;
        }

        status = clock_read(clock_canonical_address(addr), value);

        if (status == SCPE_OK && reg == 5)
            *value |= aux_isr(1) | (aux_isr(2) << 4);

        return status;
    }

    if (addr == CP_USART_CONTROL) {
        *value = cp_usart_control;
        return SCPE_OK;
    }


    if WD_ADDRESS(addr)
        return wd_port_read(addr, value);

    if (s375_en_mapped(addr))
        return s375_en_read(addr, value);

    if (addr >= SCSI_BASE && addr < SCSI_BASE + 4) {
        if (addr == SCSI_BASE) {
            *value = scsi_aux;
            return SCPE_OK;
        }

        if (addr != SCSI_BASE + 2)
            return STOP_HW;

        if (scsi_select <= SCSI_COMMAND_REG) {
            *value = scsi_regs[scsi_select];

            if (scsi_select == SCSI_STATUS_REG)
                scsi_aux &= ~SCSI_ASR_INT;

            if (scsi_select < SCSI_COMMAND_REG)
                ++scsi_select;

            return SCPE_OK;
        }

        if (scsi_select == SCSI_DATA_REG)
            return STOP_HW;

        /* Undefined indirect register. */
        *value = 0xff;
        return SCPE_OK;
    }

    addr = duart_canonical_address(addr);

    if (addr < DUART_BASE || addr >= DUART_BASE + 32 ||
        (addr & 1))
        return STOP_HW;

    reg = (addr - DUART_BASE) / 2;

    if (reg >= 8 && reg <= 11)
        return aux_read(0, reg - 8, value);

    switch (reg) {
    case 0:
        *value = duart_mr[duart_mr_pointer];
        duart_mr_pointer = 1;
        break;

    case 1:
        *value = duart_tx_enabled ? 0x0c : 0;
        if (duart_rx_enabled && duart_rx_count)
            *value |= 0x01;
        if (duart_rx_count == 3)
            *value |= 0x02;
        break;

    case 3:
        *value = 0;
        if (duart_rx_count) {
            *value = duart_rx_fifo[0];
            --duart_rx_count;
            memmove(duart_rx_fifo, duart_rx_fifo + 1,
                    duart_rx_count);
        }
        break;

    case 4:
        *value = 0;
        break;

    case 5:
        *value = (duart_tx_enabled ? 0x01 : 0) |
                 (duart_rx_ready() ? 0x02 : 0) |
                 (aux_isr(0) << 4);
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

    if (CLOCK_ADDRESS(addr)) {
        unsigned offset = clock_canonical_address(addr) - CLOCK_BASE;

        if (offset & 1)
            return STOP_HW;

        reg = offset / 2;

        if (reg < 4)
            return aux_write(1, reg, value);

        if (reg >= 8 && reg <= 11)
            return aux_write(2, reg - 8, value);

        switch (reg) {
        case 13:
            aux_opcr = value;
            return SCPE_OK;

        case 14:
            aux_output |= value;
            return SCPE_OK;

        case 15:
            aux_output &= ~value;
            return SCPE_OK;

        default:
            return clock_write(clock_canonical_address(addr), value);
        }
    }

    if (addr == CP_USART_CONTROL) {
        cp_usart_control = value;
        return SCPE_OK;
    }


    if WD_ADDRESS(addr)
        return wd_port_write(addr, value);

    if (s375_en_mapped(addr))
        return s375_en_write(addr, value);

    if (addr >= SCSI_BASE && addr < SCSI_BASE + 4) {
        if (addr == SCSI_BASE) {
            scsi_select = value;
            return SCPE_OK;
        }

        if (addr != SCSI_BASE + 2)
            return STOP_HW;

        if (scsi_select < SCSI_STATUS_REG) {
            scsi_regs[scsi_select++] = value;
            return SCPE_OK;
        }

        if (scsi_select == SCSI_COMMAND_REG) {
            if (value == SCSI_CMD_RESET) {
                scsi_reset_command();
                return SCPE_OK;
            }

            sim_messagef(STOP_HW,
                "Unimplemented WD33C93 command: %02X\\n",
                value);
            return STOP_HW;
        }

        return STOP_HW;
    }

    addr = duart_canonical_address(addr);

    if (addr < DUART_BASE || addr >= DUART_BASE + 32 ||
        (addr & 1))
        return STOP_HW;

    reg = (addr - DUART_BASE) / 2;

    if (reg >= 8 && reg <= 11)
        return aux_write(0, reg - 8, value);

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
            duart_rx_count = 0;
            break;
        case 0x30:
            duart_tx_enabled = FALSE;
            break;
        }

        break;

    case 3:
        if (duart_tx_enabled)
            return sim_putchar(value & duart_data_mask());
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
