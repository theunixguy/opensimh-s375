/* SPDX-License-Identifier: BSD-3-Clause */
/* Copyright (c) Patrick Mackinlay */
/* Copyright (c) 2026 Garrett S. Meiers */
/*
 * Adapted from the MAME NS32000 implementation:
 * src/devices/cpu/ns32000/ns32000.cpp
 * Commit cc6ee26353d36ed2342548d78da24f8e84e22adf
 *
 * Native C adaptation for OpenSIMH.
 * See LICENSE.ns32016.
 */

#include "s375_defs.h"
#include "ns32016_core.h"

#define PSR_C 0x0001u
#define PSR_T 0x0002u
#define PSR_L 0x0004u
#define PSR_F 0x0020u
#define PSR_Z 0x0040u
#define PSR_N 0x0080u
#define PSR_U 0x0100u
#define PSR_S 0x0200u
#define PSR_MASK 0x0fe7u

#define ADDRESS_MASK 0x00ffffffu

static t_stat fetch(NS32016_STATE *s, NS32016_READ read_byte,
                    unsigned *offset, uint8 *value)
{
    t_stat status = read_byte(
        (s->pc + *offset) & ADDRESS_MASK, value);

    if (status == SCPE_OK)
        ++*offset;

    return status;
}

static t_stat displacement(NS32016_STATE *s,
                           NS32016_READ read_byte,
                           unsigned *offset, int32 *value)
{
    uint8 byte;
    uint32 raw;
    unsigned width, extra, i;
    t_stat status;

    status = fetch(s, read_byte, offset, &byte);
    if (status != SCPE_OK)
        return status;

    raw = byte;

    if (byte & 0x80) {
        if (byte & 0x40) {
            width = 30;
            extra = 3;
        } else {
            width = 14;
            extra = 1;
        }
    } else {
        width = 7;
        extra = 0;
    }

    for (i = 0; i < extra; ++i) {
        status = fetch(s, read_byte, offset, &byte);
        if (status != SCPE_OK)
            return status;

        raw = (raw << 8) | byte;
    }

    raw &= (1u << width) - 1;
    *value = (int32)raw;

    if (raw & (1u << (width - 1)))
        *value -= (int32)(1u << width);

    return SCPE_OK;
}

static t_bool condition(uint16 psr, unsigned cc)
{
    switch (cc & 15) {
    case 0x0: return !!(psr & PSR_Z);
    case 0x1: return !(psr & PSR_Z);
    case 0x2: return !!(psr & PSR_C);
    case 0x3: return !(psr & PSR_C);
    case 0x4: return !!(psr & PSR_L);
    case 0x5: return !(psr & PSR_L);
    case 0x6: return !!(psr & PSR_N);
    case 0x7: return !(psr & PSR_N);
    case 0x8: return !!(psr & PSR_F);
    case 0x9: return !(psr & PSR_F);
    case 0xa: return !(psr & (PSR_L | PSR_Z));
    case 0xb: return !!(psr & (PSR_L | PSR_Z));
    case 0xc: return !(psr & (PSR_N | PSR_Z));
    case 0xd: return !!(psr & (PSR_N | PSR_Z));
    case 0xe: return TRUE;
    default:  return FALSE;
    }
}

static t_stat lpr(NS32016_STATE *s, unsigned reg,
                  unsigned size, uint32 src)
{
    switch (reg) {
    case 0x0:
        s->psr = ((s->psr & 0xff00u) |
                 (src & 0xffu)) & PSR_MASK;
        break;

    case 0x8:
        s->fp = src;
        break;

    case 0x9:
        if (s->psr & PSR_S)
            s->sp1 = src;
        else
            s->sp0 = src;
        break;

    case 0xa:
        s->sb = src;
        break;

    case 0xd:
        if (s->psr & PSR_U)
            return STOP_NOCPU;

        if (size == 1)
            s->psr = ((s->psr & 0xff00u) |
                     (src & 0xffu)) & PSR_MASK;
        else
            s->psr = src & PSR_MASK;
        break;

    case 0xe:
        if (s->psr & PSR_U)
            return STOP_NOCPU;

        s->intbase = src;
        break;

    case 0xf:
        s->mod = (uint16)src;
        break;

    default:
        return STOP_NOCPU;
    }

    return SCPE_OK;
}

t_stat ns32016_step(NS32016_STATE *s, NS32016_READ read_byte)
{
    unsigned offset = 0;
    uint8 op, byte;
    t_stat status;

    /* Trace exceptions are not implemented yet. */
    if (s->psr & PSR_T)
        return STOP_NOCPU;

    status = fetch(s, read_byte, &offset, &op);
    if (status != SCPE_OK)
        return status;

    /* Format 0: conditional branch. */
    if ((op & 0x0f) == 0x0a) {
        int32 disp;

        status = displacement(s, read_byte, &offset, &disp);
        if (status != SCPE_OK)
            return status;

        if (condition(s->psr, op >> 4))
            s->pc += (uint32)disp;
        else
            s->pc += offset;

        return SCPE_OK;
    }

    /* Format 1: NOP. */
    if (op == 0xa2) {
        ++s->pc;
        return SCPE_OK;
    }

    /* Format 2: LPR. */
    if ((op & 0x7c) == 0x6c) {
        uint16 word;
        unsigned reg, gen, size, i;
        uint32 src = 0;

        if ((op & 3) == 2)
            return STOP_NOCPU;

        status = fetch(s, read_byte, &offset, &byte);
        if (status != SCPE_OK)
            return status;

        word = op | ((uint16)byte << 8);
        size = (word & 3) + 1;
        reg = (word >> 7) & 15;
        gen = (word >> 11) & 31;

        if (gen == 0x14) {
            /* Instruction immediates are most-significant byte first. */
            for (i = 0; i < size; ++i) {
                status = fetch(s, read_byte, &offset, &byte);
                if (status != SCPE_OK)
                    return status;

                src = (src << 8) | byte;
            }
        } else if (gen < 8) {
            src = s->r[gen];

            if (size == 1)
                src &= 0xffu;
            else if (size == 2)
                src &= 0xffffu;
        } else {
            return STOP_NOCPU;
        }

        status = lpr(s, reg, size, src);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Stop at the unsupported instruction without advancing PC. */
    return STOP_NOCPU;
}
