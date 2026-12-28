/* s375_en.c: Symmetric 375 LANCE Ethernet simulator

   Copyright (c) 2026, Garrett S. Meiers
   Copyright (c) 2019, Matt Burke
   This module is partly based on the DEUNA simulator, Copyright (c) 2003-2011, David T. Hittner

   Permission is hereby granted, free of charge, to any person obtaining a
   copy of this software and associated documentation files (the "Software"),
   to deal in the Software without restriction, including without limitation
   the rights to use, copy, modify, merge, publish, distribute, sublicense,
   and/or sell copies of the Software, and to permit persons to whom the
   Software is furnished to do so, subject to the following conditions:

   The above copyright notice and this permission notice shall be included in
   all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
   THE AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
   IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
   CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

   Except as contained in this notice, the name(s) of the author(s) shall not be
   used in advertising or otherwise to promote the sale, use or other dealings
   in this Software without prior written authorization from the author(s).

   xs           LANCE Ethernet Controller
*/

/* Symmetric 375 LANCE controller.
 *
 * Controller behavior adapted from the existing Open SIMH VAX
 * LANCE implementation and historical S375 driver definitions.
 *
 * Upstream reference: VAX/vax_xs.c and VAX/vax_xs.h
 * Revision: 87eb7d5e96f9ce0ee6ac183e20160e5c486b0712
 */

#include "s375_en.h"
#include "sim_ether.h"

#define EN_BASE       0x900200u

#define CSR0_INIT     0x0001u
#define CSR0_STRT     0x0002u
#define CSR0_STOP     0x0004u
#define CSR0_TDMD     0x0008u
#define CSR0_TXON     0x0010u
#define CSR0_RXON     0x0020u
#define CSR0_INEA     0x0040u
#define CSR0_INTR     0x0080u
#define CSR0_IDON     0x0100u
#define CSR0_MERR     0x0800u
#define CSR0_ERR      0x8000u

#define CSR0_W1C      0x7f00u
#define CSR0_ERRORS   0x7800u
#define CSR0_EVENTS   0x5f00u

#define MODE_DRX      0x0001u
#define MODE_DTX      0x0002u

#define INIT_SIZE     24u
#define DESC_SIZE     8u

static struct {
    uint16 csr[4];
    uint16 rap;

    uint16 mode;
    uint8 mac[6];
    uint8 hash[8];

    uint32 init_addr;
    uint32 rx_base;
    uint32 tx_base;
    unsigned rx_count;
    unsigned tx_count;

    unsigned rx_index;
    unsigned tx_index;

    t_bool initialized;
} en;

static uint16 get16(const uint8 *p)
{
    return (uint16)p[0] |
           ((uint16)p[1] << 8);
}

static uint32 get32(const uint8 *p)
{
    return (uint32)p[0] |
           ((uint32)p[1] << 8) |
           ((uint32)p[2] << 16) |
           ((uint32)p[3] << 24);
}

/* DMA accesses physical RAM, never CPU virtual addresses or I/O. */
static t_bool ram_span(uint32 addr, unsigned len)
{
    return addr < S375_RAM_SIZE &&
           len <= S375_RAM_SIZE - addr;
}

static void update_status(void)
{
    if (en.csr[0] & CSR0_ERRORS)
        en.csr[0] |= CSR0_ERR;
    else
        en.csr[0] &= ~CSR0_ERR;

    if (en.csr[0] & CSR0_EVENTS)
        en.csr[0] |= CSR0_INTR;
    else
        en.csr[0] &= ~CSR0_INTR;
}

t_bool s375_en_irq_pending(void)
{
    return (en.csr[0] & (CSR0_INTR | CSR0_INEA)) ==
           (CSR0_INTR | CSR0_INEA);
}

void s375_en_reset(void)
{
    memset(&en, 0, sizeof(en));
    en.csr[0] = CSR0_STOP;
}

int s375_en_mapped(t_addr addr)
{
    return addr >= EN_BASE && addr < EN_BASE + 4;
}

static void init_error(void)
{
    en.initialized = FALSE;

    en.csr[0] &= ~(CSR0_INIT | CSR0_STRT |
                   CSR0_TXON | CSR0_RXON);

    en.csr[0] |= CSR0_MERR | CSR0_IDON;

    update_status();
}


/*
 * OpenSIMH host Ethernet backend.
 *
 * Attachment lifetime is independent of controller reset.
 * The guest programs its Ethernet address through the
 * LANCE initialization block.
 */

static ETH_DEV *en_backend = NULL;
static unsigned en_poll_divider;

extern DEVICE en_dev;

static t_stat backend_filter(void)
{
    ETH_MAC addresses[2];
    unsigned i;
    t_bool multicast = FALSE;

    if (en_backend == NULL)
        return SCPE_OK;

    memcpy(addresses[0], en.mac, 6);
    memset(addresses[1], 0xff, 6);

    for (i = 0; i < sizeof(en.hash); ++i)
        if (en.hash[i])
            multicast = TRUE;

    return eth_filter(en_backend, 2, addresses,
                      multicast, (en.mode & 0x8000u) != 0);
}

static t_stat en_attach(UNIT *uptr, CONST char *cptr)
{
    t_stat status;
    char *name;
    ETH_DEV *backend;

    if (en_backend != NULL)
        return SCPE_ALATT;

    if (cptr == NULL || *cptr == '\0')
        return SCPE_ARG;

    name = malloc(strlen(cptr) + 1);
    backend = calloc(1, sizeof(*backend));

    if (name == NULL || backend == NULL) {
        free(name);
        free(backend);
        return SCPE_MEM;
    }

    strcpy(name, cptr);

    status = eth_open(backend, cptr, &en_dev, 0);

    if (status != SCPE_OK) {
        free(name);
        free(backend);
        return status;
    }

    en_backend = backend;
    en_poll_divider = 0;

    if (en.initialized) {
        status = backend_filter();

        if (status != SCPE_OK) {
            eth_close(en_backend);
            free(en_backend);
            en_backend = NULL;
            free(name);
            return status;
        }
    }

    uptr->filename = name;
    uptr->flags |= UNIT_ATT;

    return SCPE_OK;
}

static t_stat en_detach(UNIT *uptr)
{
    t_stat status = SCPE_OK;

    if (en_backend != NULL) {
        status = eth_close(en_backend);
        free(en_backend);
        en_backend = NULL;
    }

    free(uptr->filename);
    uptr->filename = NULL;
    uptr->flags &= ~UNIT_ATT;

    return status;
}

static t_stat en_device_reset(DEVICE *dptr)
{
    s375_en_reset();
    en_poll_divider = 0;
    return SCPE_OK;
}

static UNIT en_unit = {
    UDATA(NULL, UNIT_ATTABLE, 0)
};

DEVICE en_dev = {
    .name = "EN",
    .units = &en_unit,
    .numunits = 1,
    .aradix = 16,
    .awidth = 24,
    .aincr = 1,
    .dradix = 16,
    .dwidth = 8,
    .reset = en_device_reset,
    .attach = en_attach,
    .detach = en_detach
};

static t_bool backend_transmit(const uint8 *data,
                               unsigned len)
{
    ETH_PACK packet;

    if (en_backend == NULL)
        return FALSE;

    memset(&packet, 0, sizeof(packet));

    if (len > sizeof(packet.msg))
        return FALSE;

    memcpy(packet.msg, data, len);
    packet.len = len;

    return eth_write(en_backend, &packet, NULL) == SCPE_OK;
}

static void initialize(void)
{
    uint8 block[INIT_SIZE];
    uint32 rx, tx;
    unsigned i;

    en.initialized = FALSE;

    en.init_addr = ((uint32)(en.csr[2] & 0xffu) << 16) |
                   (en.csr[1] & 0xfffeu);

    if (!ram_span(en.init_addr, sizeof(block))) {
        init_error();
        return;
    }

    for (i = 0; i < sizeof(block); ++i) {
        if (s375_read_byte(en.init_addr + i, &block[i]) != SCPE_OK) {
            init_error();
            return;
        }
    }

    en.mode = get16(block);
    memcpy(en.mac, block + 2, sizeof(en.mac));
    memcpy(en.hash, block + 8, sizeof(en.hash));

    rx = get32(block + 16);
    tx = get32(block + 20);

    en.rx_base = rx & 0x00fffff8u;
    en.tx_base = tx & 0x00fffff8u;

    en.rx_count = 1u << ((rx >> 29) & 7u);
    en.tx_count = 1u << ((tx >> 29) & 7u);

    if (!ram_span(en.rx_base, en.rx_count * DESC_SIZE) ||
        !ram_span(en.tx_base, en.tx_count * DESC_SIZE)) {
        init_error();
        return;
    }

    en.rx_index = 0;
    en.tx_index = 0;
    en.initialized = TRUE;

    if (backend_filter() != SCPE_OK) {
        init_error();
        return;
    }


    en.csr[0] &= ~(CSR0_STOP | CSR0_STRT |
                   CSR0_TXON | CSR0_RXON);

    en.csr[0] |= CSR0_INIT | CSR0_IDON;

    update_status();
}

static void start_controller(void)
{
    if (!en.initialized)
        return;

    en.csr[0] &= ~(CSR0_STOP | CSR0_TXON | CSR0_RXON);
    en.csr[0] |= CSR0_STRT;

    if (!(en.mode & MODE_DRX))
        en.csr[0] |= CSR0_RXON;

    if (!(en.mode & MODE_DTX))
        en.csr[0] |= CSR0_TXON;
}


/*
 * Initial packet DMA implementation.
 *
 * The recovered Symmetric Ethernet driver uses one descriptor
 * per transmitted frame and four receive descriptors.
 * Descriptor chaining is not yet implemented.
 */

#define EN_TINT         0x0200u
#define EN_RINT         0x0400u
#define EN_MISS         0x1000u

#define EN_MODE_LOOP    0x0004u
#define EN_MODE_INTL    0x0040u

#define EN_OWN          0x80u
#define EN_DESC_ERR     0x40u
#define EN_RX_BUFF      0x04u
#define EN_STP          0x02u
#define EN_ENP          0x01u

#define EN_TX_LCAR      0x0800u
#define EN_TX_BUFF      0x8000u

#define EN_MIN_FRAME    60u
#define EN_MAX_FRAME    1514u

static t_bool dma_read(uint32 addr, uint8 *data, unsigned len)
{
    unsigned i;

    if (!ram_span(addr, len))
        return FALSE;

    for (i = 0; i < len; ++i)
        if (s375_read_byte(addr + i, &data[i]) != SCPE_OK)
            return FALSE;

    return TRUE;
}

static t_bool dma_write(uint32 addr, const uint8 *data,
                        unsigned len)
{
    unsigned i;

    if (!ram_span(addr, len))
        return FALSE;

    for (i = 0; i < len; ++i)
        if (s375_write_byte(addr + i, data[i]) != SCPE_OK)
            return FALSE;

    return TRUE;
}

static void dma_failure(void)
{
    en.csr[0] |= CSR0_MERR;
    en.csr[0] &= ~(CSR0_TXON | CSR0_RXON);
    update_status();
}

static unsigned descriptor_count(const uint8 *d)
{
    uint16 count = get16(d + 4);

    if ((count & 0xf000u) != 0xf000u)
        return 0;

    return (0u - count) & 0xffffu;
}

/*
 * Return descriptor ownership after writing its status.
 */
static t_bool complete_descriptor(uint32 addr, uint8 flags,
                                  uint16 status)
{
    uint8 bytes[2];

    bytes[0] = (uint8)status;
    bytes[1] = (uint8)(status >> 8);

    if (!dma_write(addr + 6, bytes, 2))
        return FALSE;

    return dma_write(addr + 3, &flags, 1);
}

/*
 * Ethernet CRC-32, reflected polynomial.
 * The FCS is stored least-significant byte first.
 */
static uint32 frame_crc(const uint8 *data, unsigned len)
{
    uint32 crc = 0xffffffffu;
    unsigned i, bit;

    for (i = 0; i < len; ++i) {
        crc ^= data[i];

        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^
                ((crc & 1u) ? 0xedb88320u : 0);
    }

    return ~crc;
}

static void receive_frame(const uint8 *packet, unsigned len)
{
    uint8 d[DESC_SIZE];
    uint8 fcs[4];
    uint32 da, ba, crc;
    unsigned capacity, i;

    if (!(en.csr[0] & CSR0_RXON))
        return;

    if (len < EN_MIN_FRAME || len > EN_MAX_FRAME)
        return;

    da = en.rx_base + en.rx_index * DESC_SIZE;

    if (!dma_read(da, d, sizeof(d))) {
        dma_failure();
        return;
    }

    if (!(d[3] & EN_OWN)) {
        en.csr[0] |= EN_MISS;
        update_status();
        return;
    }

    ba = get32(d) & 0x00ffffffu;
    capacity = descriptor_count(d);

    if (capacity < len + 4) {
        if (!complete_descriptor(da,
                EN_DESC_ERR | EN_RX_BUFF | EN_STP, 0)) {
            dma_failure();
            return;
        }

        en.csr[0] |= EN_MISS | EN_RINT;
    } else {
        if (!ram_span(ba, len + 4)) {
            dma_failure();
            return;
        }

        crc = frame_crc(packet, len);

        for (i = 0; i < 4; ++i)
            fcs[i] = (uint8)(crc >> (i * 8));

        if (!dma_write(ba, packet, len) ||
            !dma_write(ba + len, fcs, sizeof(fcs)) ||
            !complete_descriptor(da,
                EN_STP | EN_ENP, (uint16)(len + 4))) {
            dma_failure();
            return;
        }

        en.csr[0] |= EN_RINT;
    }

    en.rx_index = (en.rx_index + 1) % en.rx_count;
    update_status();
}

static void transmit_poll(void)
{
    uint8 d[DESC_SIZE];
    uint8 packet[EN_MAX_FRAME];
    uint32 da, ba;
    unsigned len, n;
    uint16 status;
    uint8 flags;

    if (!(en.csr[0] & CSR0_TXON))
        return;

    /*
     * Limit each poll to one complete traversal of the ring.
     */
    for (n = 0; n < en.tx_count; ++n) {
        da = en.tx_base + en.tx_index * DESC_SIZE;

        if (!dma_read(da, d, sizeof(d))) {
            dma_failure();
            return;
        }

        if (!(d[3] & EN_OWN))
            break;

        ba = get32(d) & 0x00ffffffu;
        len = descriptor_count(d);
        flags = d[3] & (EN_STP | EN_ENP);
        status = 0;

        if (flags != (EN_STP | EN_ENP) ||
            len < 14 || len > EN_MAX_FRAME) {
            flags |= EN_DESC_ERR;
            status = EN_TX_BUFF;
        } else {
            if (!dma_read(ba, packet, len)) {
                dma_failure();
                return;
            }

            if (len < EN_MIN_FRAME) {
                memset(packet + len, 0,
                       EN_MIN_FRAME - len);
                len = EN_MIN_FRAME;
            }

            if ((en.mode & (EN_MODE_LOOP | EN_MODE_INTL)) ==
                (EN_MODE_LOOP | EN_MODE_INTL)) {
                receive_frame(packet, len);

                if (en.csr[0] & CSR0_MERR)
                    return;
            } else if (!backend_transmit(packet, len)) {
                /*
                 * Disconnected backend or transmission failure.
                 */
                flags |= EN_DESC_ERR;
                status = EN_TX_LCAR;
            }
        }

        if (!complete_descriptor(da, flags, status)) {
            dma_failure();
            return;
        }

        en.csr[0] |= EN_TINT;
        en.tx_index = (en.tx_index + 1) % en.tx_count;
    }

    update_status();
}


/*
 * Host packet polling.
 *
 * Use a bounded poll interval and packet budget to prevent
 * network traffic from starving CPU and disk emulation.
 */

void s375_en_tick(void)
{
    ETH_PACK packet;
    uint8 frame[EN_MAX_FRAME];
    unsigned n, len;

    if (en_backend == NULL)
        return;

    if (++en_poll_divider < 4096)
        return;

    en_poll_divider = 0;

    transmit_poll();

    if (!(en.csr[0] & CSR0_RXON))
        return;

    if ((en.mode & (EN_MODE_LOOP | EN_MODE_INTL)) ==
        (EN_MODE_LOOP | EN_MODE_INTL))
        return;

    for (n = 0; n < 16; ++n) {
        memset(&packet, 0, sizeof(packet));

        if (eth_read(en_backend, &packet, NULL) <= 0)
            break;

        len = packet.len;

        if (len < 14 || len > EN_MAX_FRAME)
            continue;

        memcpy(frame, packet.msg, len);

        if (len < EN_MIN_FRAME) {
            memset(frame + len, 0, EN_MIN_FRAME - len);
            len = EN_MIN_FRAME;
        }

        receive_frame(frame, len);

        if (!(en.csr[0] & CSR0_RXON))
            break;
    }
}

t_stat s375_en_read(t_addr addr, uint8 *value)
{
    unsigned offset = (unsigned)(addr - EN_BASE);
    uint16 word;

    if (offset >= 4)
        return STOP_HW;

    word = offset >= 2 ? en.rap : en.csr[en.rap];

    *value = (uint8)(word >> ((offset & 1u) * 8u));

    return SCPE_OK;
}

t_stat s375_en_write(t_addr addr, uint8 value)
{
    unsigned offset = (unsigned)(addr - EN_BASE);
    unsigned shift = (offset & 1u) * 8u;
    uint16 *word;

    if (offset >= 4)
        return STOP_HW;

    if (offset >= 2) {
        en.rap = ((en.rap & ~(0xffu << shift)) |
                  ((uint16)value << shift)) & 3u;
        return SCPE_OK;
    }

    if (en.rap != 0) {
        word = &en.csr[en.rap];

        *word = (*word & ~(0xffu << shift)) |
                ((uint16)value << shift);

        if (en.rap == 2)
            *word &= 0x00ffu;

        if (en.rap == 3)
            *word &= 0x0007u;

        return SCPE_OK;
    }

    /* Upper byte contains write-one-to-clear event flags. */
    if (offset == 1) {
        en.csr[0] &= ~(((uint16)value << 8) & CSR0_W1C);
        update_status();
        return SCPE_OK;
    }

    /* STOP overrides other commands. */
    if (value & CSR0_STOP) {
        en.csr[0] = CSR0_STOP;
        en.initialized = FALSE;
        return SCPE_OK;
    }


    en.csr[0] = (en.csr[0] & ~CSR0_INEA) |
                (value & CSR0_INEA);

    if ((value & CSR0_INIT) && !en.initialized)
        initialize();

    if (value & CSR0_STRT)
        start_controller();

    if (value & CSR0_TDMD)
        transmit_poll();

    update_status();

    return SCPE_OK;
}
