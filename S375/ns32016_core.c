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
#include <math.h>

#define PSR_C 0x0001u
#define PSR_T 0x0002u
#define PSR_L 0x0004u
#define PSR_F 0x0020u
#define PSR_Z 0x0040u
#define PSR_N 0x0080u
#define PSR_U 0x0100u
#define PSR_S 0x0200u
#define PSR_P 0x0400u
#define PSR_I 0x0800u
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


typedef enum {
    OP_REG, OP_IMM, OP_MEM, OP_REL, OP_EXT, OP_TOS
} OPERAND_TYPE;

typedef struct {
    unsigned gen;
    unsigned size;
    OPERAND_TYPE type;
    uint32 base;
    uint32 disp;
    t_uint64 imm;
    t_bool scaled;
} OPERAND;

static uint32 mask_for(unsigned size)
{
    return size == 4 ? 0xffffffffu : (1u << (size * 8)) - 1;
}

static uint32 *stack_pointer(NS32016_STATE *s)
{
    return (s->psr & PSR_S) ? &s->sp1 : &s->sp0;
}

static t_stat read_le(NS32016_READ read_byte, uint32 addr,
                      unsigned size, uint32 *value)
{
    unsigned i;
    uint8 byte;
    t_stat status;

    *value = 0;

    for (i = 0; i < size; ++i) {
        status = read_byte((addr + i) & ADDRESS_MASK, &byte);
        if (status != SCPE_OK)
            return status;

        *value |= (uint32)byte << (8 * i);
    }

    return SCPE_OK;
}

static t_stat write_le(NS32016_WRITE write_byte, uint32 addr,
                       unsigned size, uint32 value)
{
    unsigned i;
    t_stat status;

    for (i = 0; i < size; ++i) {
        status = write_byte((addr + i) & ADDRESS_MASK,
                            (uint8)(value >> (8 * i)));

        if (status != SCPE_OK)
            return status;
    }

    return SCPE_OK;
}

static t_stat decode_operands(NS32016_STATE *s,
                              NS32016_READ read_byte,
                              unsigned *offset,
                              OPERAND *m, unsigned count)
{
    unsigned i, j;
    uint8 byte;
    int32 d;
    t_stat status;

    /* All scaled-index bytes precede base-mode extensions. */
    for (i = 0; i < count; ++i) {
        if (m[i].gen >= 0x1c) {
            status = fetch(s, read_byte, offset, &byte);
            if (status != SCPE_OK)
                return status;

            m[i].disp = s->r[byte & 7] << (m[i].gen & 3);
            m[i].gen = byte >> 3;
            m[i].scaled = TRUE;

            if (m[i].gen >= 0x1c)
                return STOP_NOCPU;
        }
    }

    for (i = 0; i < count; ++i) {
        OPERAND *o = &m[i];

        if (o->gen < 8) {
            if (o->scaled) {
                o->base = s->r[o->gen];
                o->type = OP_MEM;
            } else {
                o->type = OP_REG;
            }
            continue;
        }

        if (o->gen < 0x10) {
            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;

            o->base = s->r[o->gen & 7] + (uint32)d;
            o->type = OP_MEM;
            continue;
        }

        switch (o->gen) {
        case 0x10:
        case 0x11:
        case 0x12:
            if (o->gen == 0x10)
                o->base = s->fp;
            else if (o->gen == 0x11)
                o->base = *stack_pointer(s);
            else
                o->base = s->sb;

            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;
            o->base += (uint32)d;

            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;
            o->disp += (uint32)d;

            o->type = OP_REL;
            break;

        case 0x14:
            if (o->scaled)
                return STOP_NOCPU;

            for (j = 0; j < o->size; ++j) {
                status = fetch(s, read_byte, offset, &byte);
                if (status != SCPE_OK)
                    return status;

                o->imm = (o->imm << 8) | byte;
            }

            o->type = OP_IMM;
            break;

        case 0x15:
            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;

            o->base = (uint32)d;
            o->type = OP_MEM;
            break;

        case 0x16:
            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;
            o->base = (uint32)d * 4;

            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;
            o->disp += (uint32)d;

            o->type = OP_EXT;
            break;

        case 0x17:
            o->base = *stack_pointer(s);
            o->type = o->scaled ? OP_MEM : OP_TOS;
            break;

        case 0x18:
        case 0x19:
        case 0x1a:
        case 0x1b:
            if (o->gen == 0x18)
                o->base = s->fp;
            else if (o->gen == 0x19)
                o->base = *stack_pointer(s);
            else if (o->gen == 0x1a)
                o->base = s->sb;
            else
                o->base = s->pc;

            status = displacement(s, read_byte, offset, &d);
            if (status != SCPE_OK)
                return status;

            o->base += (uint32)d;
            o->type = OP_MEM;
            break;

        default:
            return STOP_NOCPU;
        }
    }

    return SCPE_OK;
}

static t_stat effective_address(NS32016_STATE *s,
                               NS32016_READ read_byte,
                               OPERAND *o, uint32 *addr)
{
    uint32 base = o->base;
    t_stat status;

    switch (o->type) {
    case OP_REG:
        base = s->r[o->gen];
        break;

    case OP_REL:
        status = read_le(read_byte, base, 4, &base);
        if (status != SCPE_OK)
            return status;
        break;

    case OP_EXT:
        status = read_le(read_byte, s->mod + 4, 4, &base);
        if (status != SCPE_OK)
            return status;

        status = read_le(read_byte, base + o->base, 4, &base);
        if (status != SCPE_OK)
            return status;
        break;

    case OP_IMM:
        return STOP_NOCPU;

    case OP_TOS:
        base = *stack_pointer(s);
        break;

    default:
        break;
    }

    *addr = base + o->disp;
    return SCPE_OK;
}

static t_stat operand_read(NS32016_STATE *s,
                           NS32016_READ read_byte,
                           OPERAND *o, t_bool pop,
                           uint32 *value)
{
    uint32 addr;
    t_stat status;

    if (o->type == OP_IMM) {
        *value = o->imm;
        return SCPE_OK;
    }

    if (o->type == OP_REG) {
        *value = s->r[o->gen] & mask_for(o->size);
        return SCPE_OK;
    }

    status = effective_address(s, read_byte, o, &addr);
    if (status != SCPE_OK)
        return status;

    status = read_le(read_byte, addr, o->size, value);

    if (status == SCPE_OK && o->type == OP_TOS && pop)
        *stack_pointer(s) += o->size;

    return status;
}

/*
 * Read an operand that will subsequently be modified.
 * Register operands need no MMU access. TOS operands
 * retain their stack position during the RMW operation.
 */
/*
 * Single-width RMW wrapper for byte, word and doubleword
 * operands.
 */
static t_stat rmw_read_scalar(NS32016_RMW_READ rmw_read,
                              uint32 addr, unsigned size,
                              uint32 *value)
{
    t_uint64 wide;
    t_stat status;

    if (!rmw_read)
        return STOP_NOCPU;

    status = rmw_read(addr & ADDRESS_MASK,
                      size, size, &wide);

    if (status == SCPE_OK)
        *value = (uint32)wide;

    return status;
}

static t_stat operand_rmw_read(NS32016_STATE *s,
                               NS32016_READ read_byte,
                               NS32016_RMW_READ rmw_read,
                               OPERAND *o,
                               uint32 *value)
{
    uint32 addr;
    t_stat status;

    if (o->type == OP_IMM)
        return STOP_NOCPU;

    if (o->type == OP_REG)
        return operand_read(s, read_byte, o, FALSE, value);

    status = effective_address(s, read_byte, o, &addr);

    if (status != SCPE_OK)
        return status;

    if (!rmw_read)
        return STOP_NOCPU;

    return rmw_read_scalar(rmw_read, addr, o->size, value);
}

static t_stat operand_write(NS32016_STATE *s,
                            NS32016_READ read_byte,
                            NS32016_WRITE write_byte,
                            OPERAND *o, t_bool push,
                            uint32 value)
{
    uint32 addr, mask = mask_for(o->size);
    t_stat status;

    if (o->type == OP_IMM)
        return STOP_NOCPU;

    if (o->type == OP_REG) {
        s->r[o->gen] = (s->r[o->gen] & ~mask) | (value & mask);
        return SCPE_OK;
    }

    if (o->type == OP_TOS && push)
        *stack_pointer(s) -= o->size;

    status = effective_address(s, read_byte, o, &addr);
    if (status != SCPE_OK)
        return status;

    return write_le(write_byte, addr, o->size, value);
}

static void compare(NS32016_STATE *s, unsigned size,
                    uint32 a, uint32 b)
{
    uint32 sign = 1u << (size * 8 - 1);

    s->psr &= ~(PSR_N | PSR_L | PSR_Z);

    if ((a ^ sign) > (b ^ sign))
        s->psr |= PSR_N;

    if (a > b)
        s->psr |= PSR_L;

    if (a == b)
        s->psr |= PSR_Z;
}

static uint32 arithmetic(NS32016_STATE *s, unsigned size,
                         uint32 a, uint32 b, t_bool subtract)
{
    uint32 mask = mask_for(size);
    uint32 sign = 1u << (size * 8 - 1);
    uint32 result;

    s->psr &= ~(PSR_C | PSR_F);

    if (subtract) {
        result = (b - a) & mask;

        if (b < a)
            s->psr |= PSR_C;

        if ((a ^ b) & (b ^ result) & sign)
            s->psr |= PSR_F;
    } else {
        result = (a + b) & mask;

        if (result < a)
            s->psr |= PSR_C;

        if (~(a ^ b) & (a ^ result) & sign)
            s->psr |= PSR_F;
    }

    return result;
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




/*
 * NS32081 floating-point execution.
 *
 * Floating-point registers share their storage between single
 * and double precision. Memory operands are little-endian;
 * immediate operands are decoded in instruction byte order.
 *
 * Uses host IEEE arithmetic for ordinary finite values.
 * FSR-controlled rounding and architectural FPU exceptions
 * remain unsupported.
 */

static t_stat fp_read(NS32016_STATE *s,
                      NS32016_READ read_byte,
                      OPERAND *o, t_bool pop,
                      t_uint64 *value)
{
    uint32 address;
    unsigned i;
    uint8 byte;
    t_stat status;

    if (o->type == OP_IMM) {
        *value = o->imm;
        return SCPE_OK;
    }

    if (o->type == OP_REG) {
        *value = s->f[o->gen];

        if (o->size == 8)
            *value |= (t_uint64)s->f[o->gen ^ 1] << 32;

        return SCPE_OK;
    }

    status = effective_address(s, read_byte, o, &address);
    if (status != SCPE_OK)
        return status;

    *value = 0;

    for (i = 0; i < o->size; ++i) {
        status = read_byte((address + i) & ADDRESS_MASK, &byte);
        if (status != SCPE_OK)
            return status;

        *value |= (t_uint64)byte << (i * 8);
    }

    if (o->type == OP_TOS && pop)
        *stack_pointer(s) += o->size;

    return SCPE_OK;
}

static t_stat fp_write(NS32016_STATE *s,
                       NS32016_READ read_byte,
                       NS32016_WRITE write_byte,
                       OPERAND *o, t_bool push,
                       t_uint64 value)
{
    uint32 address;
    unsigned i;
    t_stat status;

    if (o->type == OP_IMM)
        return STOP_NOCPU;

    if (o->type == OP_REG) {
        s->f[o->gen] = (uint32)value;

        if (o->size == 8)
            s->f[o->gen ^ 1] = (uint32)(value >> 32);

        return SCPE_OK;
    }

    if (o->type == OP_TOS && push)
        *stack_pointer(s) -= o->size;

    status = effective_address(s, read_byte, o, &address);
    if (status != SCPE_OK)
        return status;

    for (i = 0; i < o->size; ++i) {
        status = write_byte((address + i) & ADDRESS_MASK,
                            (uint8)(value >> (8 * i)));
        if (status != SCPE_OK)
            return status;
    }

    return SCPE_OK;
}

static double fp_unpack(t_uint64 bits, unsigned size)
{
    if (size == 4) {
        uint32 raw = (uint32)bits;
        float value;

        memcpy(&value, &raw, 4);
        return (double)value;
    } else {
        double value;

        memcpy(&value, &bits, 8);
        return value;
    }
}

static t_uint64 fp_pack(double value, unsigned size)
{
    if (size == 4) {
        float converted = (float)value;
        uint32 raw;

        memcpy(&raw, &converted, 4);
        return raw;
    } else {
        t_uint64 raw;

        memcpy(&raw, &value, 8);
        return raw;
    }
}

static t_stat fp_instruction(NS32016_STATE *s,
                             NS32016_READ read_byte,
                             NS32016_WRITE write_byte,
                             uint8 prefix, uint16 word,
                             unsigned offset)
{
    unsigned operation;
    unsigned size;
    OPERAND m[2] = { { 0 }, { 0 } };
    t_uint64 a = 0, b = 0, result = 0;
    uint32 integer;
    double x, y, z, minimum, maximum;
    t_bool rmw;
    t_stat status;

    if (!(s->cfg & 2u) ||
        sizeof(float) != 4 || sizeof(double) != 8)
        return STOP_NOCPU;

    m[0].gen = word >> 11;
    m[1].gen = (word >> 6) & 31;

    if (prefix == 0x3e) {
        /* Format 9: integer and floating-point conversions. */

        operation = (word >> 3) & 7;
        size = (word & 3) + 1;

        /*
         * LFSR and SFSR are single-operand instructions.
         * The status register is 16 bits on the NS32081,
         * transferred using a doubleword integer operand.
         */
        if (operation == 1 || operation == 6) {
            OPERAND *o = &m[operation == 1 ? 0 : 1];

            o->size = 4;

            status = decode_operands(s, read_byte,
                                     &offset, o, 1);
            if (status != SCPE_OK)
                return status;

            if (operation == 1) {
                status = operand_read(s, read_byte,
                                      o, TRUE, &integer);
                if (status != SCPE_OK)
                    return status;

                s->fsr = integer & 0xffffu;
            } else {
                status = operand_write(s, read_byte, write_byte,
                                       o, TRUE, s->fsr);
                if (status != SCPE_OK)
                    return status;

                /* The previous trap type has been reported. */
                s->fsr &= ~7u;
            }

            s->pc += offset;
            return SCPE_OK;
        }

        /*
         * Do not silently perform arithmetic using unsupported
         * FSR rounding modes or enabled numerical traps.
         */
        if (s->fsr & 0x01a8u)
            return STOP_NOCPU;


        m[0].size = m[1].size = (word & 4) ? 4 : 8;

        switch (operation) {
        case 0:                 /* MOVif */
            if (size == 3)
                return STOP_NOCPU;

            m[0].size = size;
            break;

        case 2:                 /* MOVLF */
            m[0].size = 8;
            m[1].size = 4;
            break;

        case 3:                 /* MOVFL */
            m[0].size = 4;
            m[1].size = 8;
            break;

        case 4:                 /* ROUNDfi */
        case 5:                 /* TRUNCfi */
        case 7:                 /* FLOORfi */
            if (size == 3)
                return STOP_NOCPU;

            m[1].size = size;
            break;

        default:
            return STOP_NOCPU;
        }

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        if (operation == 0) {
            status = operand_read(s, read_byte,
                                  &m[0], TRUE, &integer);
            if (status != SCPE_OK)
                return status;

            x = size == 1 ? (int8)integer :
                size == 2 ? (int16)integer : (int32)integer;

            result = fp_pack(x, m[1].size);

            status = fp_write(s, read_byte, write_byte,
                              &m[1], TRUE, result);
        } else {
            status = fp_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;

            x = fp_unpack(a, m[0].size);

            if (!isfinite(x))
                return STOP_NOCPU;

            if (operation == 2 || operation == 3) {
                result = fp_pack(x, m[1].size);

                if (!isfinite(fp_unpack(result, m[1].size)))
                    return STOP_NOCPU;

                status = fp_write(s, read_byte, write_byte,
                                  &m[1], TRUE, result);
            } else {
                if (operation == 4)
                    z = nearbyint(x);
                else if (operation == 5)
                    z = trunc(x);
                else
                    z = floor(x);

                minimum = size == 1 ? -128.0 :
                          size == 2 ? -32768.0 : -2147483648.0;

                maximum = size == 1 ? 127.0 :
                          size == 2 ? 32767.0 : 2147483647.0;

                if (z < minimum || z > maximum)
                    return STOP_NOCPU;

                status = operand_write(s, read_byte, write_byte,
                                       &m[1], TRUE,
                                       (uint32)(int32)z);
            }
        }
    } else {
        /* Format 11: floating-point moves and arithmetic. */

        if (word & 2)
            return STOP_NOCPU;

        operation = (word >> 2) & 15;
        size = (word & 1) ? 4 : 8;

        /* Bit-preserving moves remain valid in every mode. */
        if (operation != 1 && (s->fsr & 0x01a8u))
            return STOP_NOCPU;

        m[0].size = m[1].size = size;

        switch (operation) {
        case 0:                 /* ADD */
        case 4:                 /* SUB */
        case 8:                 /* DIV */
        case 12:                /* MUL */
            rmw = TRUE;
            break;

        case 1:                 /* MOV */
        case 2:                 /* CMP */
        case 5:                 /* NEG */
        case 13:                /* ABS */
            rmw = FALSE;
            break;

        default:
            return STOP_NOCPU;
        }

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = fp_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        if (rmw || operation == 2) {
            status = fp_read(s, read_byte, &m[1],
                             operation == 2, &b);

            if (status != SCPE_OK)
                return status;
        }

        if (operation == 1) {
            /* Bit-preserving move, including nonnumeric values. */
            result = a;
        } else {
            x = fp_unpack(a, size);
            y = fp_unpack(b, size);

            if (!isfinite(x) || !isfinite(y))
                return STOP_NOCPU;

            switch (operation) {
            case 0:
                z = y + x;
                break;

            case 2:
                /* NS32081 CMPf comparison semantics. */
                s->psr &= ~(PSR_N | PSR_Z | PSR_L);

                if (x == y)
                    s->psr |= PSR_Z;

                if (x > y)
                    s->psr |= PSR_N;

                s->fsr &= ~7u;
                s->pc += offset;
                return SCPE_OK;

            case 4:
                z = y - x;
                break;

            case 5:
                z = -x;
                break;

            case 8:
                if (x == 0.0)
                    return STOP_NOCPU;

                z = y / x;
                break;

            case 12:
                z = y * x;
                break;

            case 13:
                z = fabs(x);
                break;

            default:
                return STOP_NOCPU;
            }

            if (!isfinite(z))
                return STOP_NOCPU;

            result = fp_pack(z, size);

            if (!isfinite(fp_unpack(result, size)))
                return STOP_NOCPU;
        }

        status = fp_write(s, read_byte, write_byte,
                          &m[1], !rmw, result);
    }

    if (status != SCPE_OK)
        return status;

    s->fsr &= ~7u;
    s->pc += offset;
    return SCPE_OK;
}

static t_stat extended_instruction(NS32016_STATE *s,
                                  NS32016_READ read_byte,
                                  NS32016_WRITE write_byte,
                                  NS32016_VALIDATE validate,
                                  NS32016_READ user_read,
                                  NS32016_WRITE user_write,
                                  NS32016_RMW_READ rmw_read,
                                  uint8 prefix, unsigned offset,
                                  unsigned *trap_vector,
                                  t_bool *string_progress)
{
    uint8 lo, hi;
    uint16 word;
    unsigned size, operation;
    unsigned bits, shift;
    uint32 a, b, result;
    OPERAND m[2] = { { 0 }, { 0 } };
    t_stat status;

    status = fetch(s, read_byte, &offset, &lo);
    if (status != SCPE_OK)
        return status;

    status = fetch(s, read_byte, &offset, &hi);
    if (status != SCPE_OK)
        return status;

    word = lo | ((uint16)hi << 8);

    /* Format 5: CMPSi, compare strings with optional translation. */
    if (prefix == 0x0e && (word & 0xf87c) == 0x0004) {
        unsigned width = (word & 3) + 1;
        unsigned uw = (word >> 9) & 3;
        t_bool translate = (word & 0x0080) != 0;
        t_bool backward = (word & 0x0100) != 0;
        uint32 src, dst;
        uint8 translated;

        if (width == 3 || uw == 2 || (translate && width != 1))
            return STOP_NOCPU;

        s->psr &= ~PSR_F;
        compare(s, width, 0, 0);

        while (s->r[0]) {
            t_bool match;

            status = read_le(read_byte, s->r[1], width, &src);
            if (status != SCPE_OK)
                return status;

            status = read_le(read_byte, s->r[2], width, &dst);
            if (status != SCPE_OK)
                return status;

            if (translate) {
                status = read_byte(
                    (s->r[3] + (uint8)src) & ADDRESS_MASK,
                    &translated);
                if (status != SCPE_OK)
                    return status;
                src = translated;
            }

            match = ((src ^ s->r[4]) & mask_for(width)) == 0;

            if ((uw == 1 && !match) || (uw == 3 && match)) {
                s->psr |= PSR_F;
                break;
            }

            if (src != dst) {
                compare(s, width, src, dst);
                break;
            }

            --s->r[0];

            if (backward) {
                s->r[1] -= width;
                s->r[2] -= width;
            } else {
                s->r[1] += width;
                s->r[2] += width;
            }

            *string_progress = TRUE;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /*
     * Format 5: MOVSi and SKPSi with string options.
     *
     * T: translate through the byte table at R3.
     * B: transfer in descending address order.
     * W: continue while matching R4.
     * U: continue until matching R4.
     */
    if (prefix == 0x0e &&
        ((word & 0xf87c) == 0 ||
         (word & 0xf87c) == 0x000c)) {

        t_bool skip = (word & 0x003c) == 0x000c;

        unsigned width = (word & 3) + 1;
        unsigned uw = (word >> 9) & 3;
        t_bool translate = (word & 0x0080) != 0;
        t_bool backward = (word & 0x0100) != 0;
        uint32 element;
        uint32 mask;
        uint8 translated;
        t_bool match;

        if (width == 3 || uw == 2)
            return STOP_NOCPU;

        if (translate && width != 1)
            return STOP_NOCPU;

        mask = mask_for(width);

        s->psr &= ~PSR_F;

        while (s->r[0]) {
            status = read_le(read_byte, s->r[1],
                             width, &element);

            if (status != SCPE_OK)
                return status;

            if (translate) {
                status = read_byte(
                    (s->r[3] + (uint8)element) & ADDRESS_MASK,
                    &translated);

                if (status != SCPE_OK)
                    return status;

                element = translated;
            }

            match = ((element ^ s->r[4]) & mask) == 0;

            if ((uw == 1 && !match) ||
                (uw == 3 && match)) {

                s->psr |= PSR_F;
                break;
            }

            /* SKPS scans without transferring data. */
            if (!skip) {
                t_uint64 unused;

                if (!rmw_read)
                    return STOP_NOCPU;

                status = rmw_read(s->r[2] & ADDRESS_MASK,
                                  0, width, &unused);

                if (status != SCPE_OK)
                    return status;

                status = write_le(write_byte, s->r[2],
                                  width, element);

                if (status != SCPE_OK)
                    return status;
            }

            --s->r[0];

            if (backward) {
                s->r[1] -= width;

                if (!skip)
                    s->r[2] -= width;
            } else {
                s->r[1] += width;

                if (!skip)
                    s->r[2] += width;
            }

            *string_progress = TRUE;
        }

        s->pc += offset;
        return SCPE_OK;
    }


    if (prefix == 0x3e || prefix == 0xbe)
        return fp_instruction(s, read_byte, write_byte,
                              prefix, word, offset);

    operation = (word >> 2) & 15;
    size = (word & 3) + 1;

    /* Format 14: external NS32082 MMU register access.
     *
     * Initially support MSR access with translation disabled.
     * Other MMU functions must not silently succeed.
     */

    /*
     * Format 8: array index calculation.
     *
     * INDEXB, INDEXW, INDEXD.
     *
     * R[reg] = R[reg] * (length + 1) + index.
     *
     * Length and index are unsigned, zero-extended operands.
     * The accumulator is always a full 32-bit register.
     * Processor status flags are unaffected.
     */
    if (prefix == 0x2e && (word & 4)) {
        unsigned reg = (word >> 3) & 7;

        if (size == 3)
            return STOP_NOCPU;

        m[0].gen = word >> 11;
        m[1].gen = (word >> 6) & 31;
        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[1], TRUE, &b);
        if (status != SCPE_OK)
            return status;

        s->r[reg] = s->r[reg] * (a + 1u) + b;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 8: variable-offset bit-field extraction/insertion. */
    if ((prefix == 0x2e || prefix == 0xae) && !(word & 4)) {
        t_bool insert = prefix == 0xae;
        unsigned reg = (word >> 3) & 7;
        unsigned shift;
        int32 bit_offset, byte_offset, length;
        uint32 base, field_mask, address = 0;
        OPERAND *base_op;

        if (size == 3)
            return STOP_NOCPU;

        m[0].gen = word >> 11;
        m[1].gen = (word >> 6) & 31;

        m[0].size = insert ? size : 4;
        m[1].size = insert ? 4 : size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = displacement(s, read_byte, &offset, &length);
        if (status != SCPE_OK)
            return status;

        if (length < 0 || length > 32)
            return STOP_NOCPU;

        field_mask = length == 32 ? 0xffffffffu :
                     (1u << length) - 1u;

        bit_offset = (int32)s->r[reg];
        base_op = &m[insert ? 1 : 0];

        if (insert) {
            status = operand_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;
        }

        if (base_op->type == OP_REG) {
            base = s->r[base_op->gen];
            shift = (uint32)bit_offset & 31;
        } else {
            status = effective_address(s, read_byte, base_op, &address);
            if (status != SCPE_OK)
                return status;

            byte_offset = bit_offset / 8;
            if (bit_offset < 0 && bit_offset % 8)
                --byte_offset;

            address = (address + (uint32)byte_offset) & ADDRESS_MASK;
            shift = (uint32)bit_offset & 7;

            if (insert) {
                if (!rmw_read)
                    return STOP_NOCPU;

                status = rmw_read_scalar(rmw_read, address, 4, &base);
            } else {
                status = read_le(read_byte, address, 4, &base);
            }
            if (status != SCPE_OK)
                return status;
        }

        if (insert) {
            uint32 mask = field_mask << shift;
            result = (base & ~mask) | ((a << shift) & mask);

            if (base_op->type == OP_REG) {
                s->r[base_op->gen] = result;
            } else {
                status = write_le(write_byte, address, 4, result);
                if (status != SCPE_OK)
                    return status;
            }
        } else {
            result = (base >> shift) & field_mask;

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], TRUE, result);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    if (prefix == 0xae) {
        unsigned reg = (word >> 3) & 7;
        uint32 source, destination;

        if (!(word & 4) ||
            (reg != 1 && reg != 3) ||
            size == 3)
            return STOP_NOCPU;

        if (s->psr & PSR_U) {
            *trap_vector = 4;
            return SCPE_OK;
        }

        if (!user_read || !user_write)
            return STOP_NOCPU;

        m[0].gen = word >> 11;
        m[1].gen = (word >> 6) & 31;
        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[0], &source);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[1], &destination);
        if (status != SCPE_OK)
            return status;

        /*
         * MOVUS: user source, supervisor destination.
         * MOVSU: supervisor source, user destination.
         *
         * Propagate MMU aborts to the architectural exception
         * mechanism. UNIX handles page-in and access failures.
         */
        status = read_le(reg == 3 ? user_read : read_byte,
                         source, size, &a);
        if (status != SCPE_OK)
            return status;

        status = write_le(reg == 1 ? user_write : write_byte,
                          destination, size, a);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    if (prefix == 0x1e) {
        unsigned mmureg = (word >> 7) & 15;
        t_bool recognized;

        /*
         * NS32082 instructions require CFG.M.
         * A disabled slave instruction set generates UND.
         * Access to an enabled MMU is privileged.
         *
         * Restrict architectural trap delivery to recognized
         * encodings, leaving unsupported instructions visible.
         */
        recognized =
            ((operation == 0 || operation == 1) && size == 3) ||
            ((operation == 2 || operation == 3) && size == 4 &&
             (mmureg == 0x0 || mmureg == 0x1 ||
              mmureg == 0xa || mmureg == 0xb ||
              mmureg == 0xc || mmureg == 0xd ||
              mmureg == 0xf));

        if (recognized) {
            if (!(s->cfg & 4u)) {
                *trap_vector = 10;
                return SCPE_OK;
            }

            if (s->psr & PSR_U) {
                *trap_vector = 4;
                return SCPE_OK;
            }
        }

        /* RDVAL and WRVAL validate an effective user address. */
        if (operation == 0 || operation == 1) {
            uint32 address;
            t_bool denied = FALSE;

            if ((s->psr & PSR_U) || !(s->cfg & 4) || !validate)
                return STOP_NOCPU;

            m[0].gen = word >> 11;
            m[0].size = 4;

            status = decode_operands(s, read_byte, &offset, m, 1);
            if (status != SCPE_OK)
                return status;

            status = effective_address(s, read_byte, &m[0], &address);
            if (status != SCPE_OK)
                return status;

            status = validate(address, operation == 1, &denied);
            if (status != SCPE_OK)
                return status;

            if (denied)
                s->psr |= PSR_F;
            else
                s->psr &= ~PSR_F;

            s->pc += offset;
            return SCPE_OK;
        }


        if ((s->psr & PSR_U) || !(s->cfg & 4) ||
            size != 4 ||
            (mmureg != 0x0 && mmureg != 0x1 &&
             mmureg != 0xa && mmureg != 0xb &&
             mmureg != 0xc && mmureg != 0xd &&
             mmureg != 0xf))
            return STOP_NOCPU;

        if (operation != 2 && operation != 3)
            return STOP_NOCPU;

        m[0].gen = word >> 11;
        m[0].size = 4;

        status = decode_operands(s, read_byte, &offset, m, 1);
        if (status != SCPE_OK)
            return status;

        if (operation == 2) {
            status = operand_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;

            /*
             * NS32082 sections 3.5 and 3.6.
             * BPR0: bits 24 and 25 unimplemented.
             * BPR1: bits 24, 25 and 26 unimplemented.
             * BCNT: low 24 bits implemented.
             *
             * Register access only. Breakpoint event detection
             * and counter decrement are not implemented yet.
             */
            if (mmureg == 0x0) {
                s->bpr[0] = a & 0xfcffffffu;
            } else if (mmureg == 0x1) {
                s->bpr[1] = a & 0xf8ffffffu;
            } else if (mmureg == 0xb) {
                s->bcnt = a & 0x00ffffffu;
            } else if (mmureg == 0xc || mmureg == 0xd) {
                s->ptb[mmureg - 0xc] = a & 0xfffffc00u;
            } else if (mmureg == 0xf) {
                /*
                 * EIA writes invalidate a cached translation.
                 * No translation cache is currently maintained.
                 * The saved exception address is unaffected.
                 */
            } else {
                /*
                 * MMU control bits. Retain provisional reset-bit
                 * readback until hardware behavior is validated.
                 */
                if (a & 2u)
                    s->msr &= ~0x0000ff7du;

                s->msr = (s->msr & ~0x03ff0002u) |
                         (a & 0x03ff0002u);
            }
        } else {
            status = operand_write(s, read_byte, write_byte,
                                   &m[0], TRUE,
                                   mmureg == 0x0 ? s->bpr[0] :
                                   mmureg == 0x1 ? s->bpr[1] :
                                   mmureg == 0xb ? s->bcnt :
                                   mmureg == 0xf ? s->eia :
                                   mmureg == 0xc ? s->ptb[0] :
                                   mmureg == 0xd ? s->ptb[1] :
                                   s->msr);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 5: SETCFG. */
    if (prefix == 0x0e) {
        if (operation != 2)
            return STOP_NOCPU;

        if (s->psr & PSR_U) {
            if ((word & ~0x0780u) != 0x000bu)
                return STOP_NOCPU;

            *trap_vector = 4;
            return SCPE_OK;
        }

        s->cfg = (word >> 7) & 15;
        s->pc += offset;
        return SCPE_OK;
    }

    if (size == 3)
        return STOP_NOCPU;

    m[0].gen = word >> 11;
    m[1].gen = (word >> 6) & 31;

    /* Format 8: CVTP and FFS. */
    if (prefix == 0x6e) {
        if (word & 4) {
            unsigned bit;
            unsigned limit = size * 8;

            m[0].size = size;
            m[1].size = 1;

            status = decode_operands(s, read_byte, &offset, m, 2);
            if (status != SCPE_OK)
                return status;

            status = operand_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;

            status = operand_rmw_read(s, read_byte,
                                      rmw_read, &m[1], &b);
            if (status != SCPE_OK)
                return status;

            bit = b & 0xff;

            if (bit >= limit)
                return STOP_NOCPU;

            while (bit < limit && !(a & (1u << bit)))
                ++bit;

            if (bit == limit) {
                s->psr |= PSR_F;
                result = 0;
            } else {
                s->psr &= ~PSR_F;
                result = bit;
            }

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], FALSE, result);
            if (status != SCPE_OK)
                return status;

        } else {
            unsigned reg = (word >> 3) & 7;
            uint32 address;

            if (size != 1)
                return STOP_NOCPU;

            m[0].size = m[1].size = 4;

            status = decode_operands(s, read_byte, &offset, m, 2);
            if (status != SCPE_OK)
                return status;

            status = effective_address(s, read_byte,
                                       &m[0], &address);
            if (status != SCPE_OK)
                return status;

            result = (address << 3) + s->r[reg];

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], TRUE, result);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }


    /* Format 8: CVTP and FFSi. */
    if (prefix == 0x6e) {
        if (word & 4) {
            /* FFS: search from the supplied byte-sized offset. */
            unsigned bit;
            unsigned limit = size * 8;

            m[0].size = size;
            m[1].size = 1;

            status = decode_operands(s, read_byte, &offset, m, 2);
            if (status != SCPE_OK)
                return status;

            status = operand_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;

            status = operand_rmw_read(s, read_byte,
                                      rmw_read, &m[1], &b);
            if (status != SCPE_OK)
                return status;

            bit = b & 0xff;

            if (bit >= limit)
                return STOP_NOCPU;

            while (bit < limit && !(a & (1u << bit)))
                ++bit;

            if (bit == limit) {
                s->psr |= PSR_F;
                result = 0;
            } else {
                s->psr &= ~PSR_F;
                result = bit;
            }

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], FALSE, result);
            if (status != SCPE_OK)
                return status;

        } else {
            /* CVTP: convert byte address to bit address. */
            unsigned reg = (word >> 3) & 7;
            uint32 address;

            if (size != 1)
                return STOP_NOCPU;

            m[0].size = 4;
            m[1].size = 4;

            status = decode_operands(s, read_byte, &offset, m, 2);
            if (status != SCPE_OK)
                return status;

            status = effective_address(s, read_byte,
                                       &m[0], &address);
            if (status != SCPE_OK)
                return status;

            result = (address << 3) + s->r[reg];

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], TRUE, result);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }


    /* Format 8: CHECKi reg,bounds,src. */
    if (prefix == 0xee) {
        uint32 address;
        uint32 upper = 0, lower = 0;
        int32 upper_signed, lower_signed, index;
        unsigned reg = (word >> 3) & 7;
        unsigned i;
        uint8 data;

        if (word & 4)
            return STOP_NOCPU;

        m[0].size = 4;
        m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[0], &address);
        if (status != SCPE_OK)
            return status;

        /* Bounds table: upper bound followed by lower bound. */
        for (i = 0; i < size; ++i) {
            status = read_byte((address + i) & ADDRESS_MASK,
                               &data);
            if (status != SCPE_OK)
                return status;

            upper |= (uint32)data << (i * 8);

            status = read_byte((address + size + i) & ADDRESS_MASK,
                               &data);
            if (status != SCPE_OK)
                return status;

            lower |= (uint32)data << (i * 8);
        }

        status = operand_read(s, read_byte, &m[1], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        switch (size) {
        case 1:
            upper_signed = (int8)upper;
            lower_signed = (int8)lower;
            index = (int8)a;
            break;

        case 2:
            upper_signed = (int16)upper;
            lower_signed = (int16)lower;
            index = (int16)a;
            break;

        case 4:
            upper_signed = (int32)upper;
            lower_signed = (int32)lower;
            index = (int32)a;
            break;

        default:
            return STOP_NOCPU;
        }

        if (index < lower_signed || index > upper_signed)
            s->psr |= PSR_F;
        else
            s->psr &= ~PSR_F;

        /* Normalize the index relative to the lower bound. */
        s->r[reg] = ((uint32)index -
                     (uint32)lower_signed) & mask_for(size);

        s->pc += offset;
        return SCPE_OK;
    }


    /* Format 6: unary integer operations. */
    if (prefix == 0x4e &&
        (operation == 8 || operation == 9 ||
         operation == 12 || operation == 13)) {
        uint32 mask = mask_for(size);
        uint32 sign = 1u << (size * 8 - 1);

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        a &= mask;

        switch (operation) {
        case 8:
            /* NEG */
            s->psr &= ~(PSR_C | PSR_F);
            if (a)
                s->psr |= PSR_C;
            if (a == sign)
                s->psr |= PSR_F;
            result = 0u - a;
            break;

        case 9:
            /* NOT toggles the low-order Boolean bit. */
            result = a ^ 1u;
            break;

        case 12:
            /* ABS */
            s->psr &= ~PSR_F;
            if (a == sign)
                s->psr |= PSR_F;
            result = (a & sign) ? 0u - a : a;
            break;

        case 13:
            /* COM */
            result = ~a;
            break;

        default:
            return STOP_NOCPU;
        }

        status = operand_write(s, read_byte, write_byte,
                               &m[1], TRUE, result & mask);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    /*
     * Format 6: clear, set and invert bits.
     *
     * CBITI and SBITI share the architectural behavior
     * of CBIT and SBIT, with an additional hardware
     * interlocked bus operation on the original CPU.
     *
     * The current single-CPU simulator executes this
     * read-modify-write sequence within one instruction.
     * External ILO pin timing is not modeled.
     */
    if (prefix == 0x4e &&
        (operation == 2 || operation == 3 ||
         operation == 6 || operation == 7 ||
         operation == 14)) {
        int32 bit_offset, byte_offset;
        uint32 bitmask;
        uint32 original;
        uint32 address;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        bit_offset = size == 1 ? (int8)a :
                     size == 2 ? (int16)a : (int32)a;

        if (m[1].type == OP_REG) {
            original = s->r[m[1].gen];
            bitmask = 1u << ((uint32)bit_offset & 31);
        } else {
            status = effective_address(s, read_byte, &m[1], &address);
            if (status != SCPE_OK)
                return status;

            byte_offset = bit_offset / 8;
            if (bit_offset < 0 && bit_offset % 8)
                --byte_offset;

            address = (address + (uint32)byte_offset) & ADDRESS_MASK;

            if (!rmw_read)
                return STOP_NOCPU;

            status = rmw_read_scalar(rmw_read, address, 1, &original);
            if (status != SCPE_OK)
                return status;
            bitmask = 1u << ((uint32)bit_offset & 7);
        }

        if (original & bitmask)
            s->psr |= PSR_F;
        else
            s->psr &= ~PSR_F;

        switch (operation) {
        case 2:     /* CBIT */
        case 3:     /* CBITI */
            result = original & ~bitmask;
            break;
        case 6:     /* SBIT */
        case 7:     /* SBITI */
            result = original | bitmask;
            break;
        default:
            result = original ^ bitmask;
            break;
        }

        if (m[1].type == OP_REG)
            s->r[m[1].gen] = result;
        else {
            status = write_byte(address, (uint8)result);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }


    /* Format 7: signed floor division and modulus. */
    if (prefix == 0xce && operation >= 12 && operation <= 15) {
        t_int64 dividend, divisor, quotient, remainder;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                  rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        divisor = size == 1 ? (int8)a :
                  size == 2 ? (int16)a : (int32)a;

        dividend = size == 1 ? (int8)b :
                   size == 2 ? (int16)b : (int32)b;

        /*
         * NS32016 DVZ exception, vector 6.
         * ns32016_step discards the tentative CPU state,
         * restoring the original PC, PSR and stack pointer
         * before entering the architectural exception handler.
         */
        if (divisor == 0) {
            *trap_vector = 6;
            return SCPE_OK;
        }

        quotient = dividend / divisor;
        remainder = dividend % divisor;

        /* C truncates toward zero; NS32000 DIV rounds downward. */
        if (operation >= 14 && remainder &&
            ((remainder < 0) != (divisor < 0))) {
            --quotient;
            remainder += divisor;
        }

        result = (uint32)((operation == 12 || operation == 15) ? quotient : remainder);

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 6: arithmetic and logical shifts. */
    if (prefix == 0x4e && (operation == 1 || operation == 5)) {
        int32 count;
        uint32 mask;
        t_bool negative;

        m[0].size = 1;
        m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                  rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        count = (int8)a;
        bits = size * 8;
        mask = mask_for(size);
        b &= mask;

        negative = operation == 1 &&
                   (b & (1u << (bits - 1))) != 0;

        if (count < 0) {
            shift = (unsigned)-count;

            if (shift >= bits)
                result = negative ? mask : 0;
            else {
                result = b >> shift;
                if (negative)
                    result |= mask ^ (mask >> shift);
            }
        } else {
            shift = (unsigned)count;
            result = shift >= bits ? 0 : (b << shift) & mask;
        }

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }


    /*
     * Format 6: packed decimal arithmetic.
     *
     * ADDPB, ADDPW, ADDPD.
     * SUBPB, SUBPW, SUBPD.
     *
     * Two decimal digits per byte. Carry and borrow
     * propagate between digits and through PSR_C.
     * PSR_F is cleared; other flags are preserved.
     */
    if (prefix == 0x4e &&
        (operation == 11 || operation == 15)) {
        unsigned i, carry;
        t_bool subtract = operation == 11;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                  rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        carry = (s->psr & PSR_C) != 0;
        result = 0;

        for (i = 0; i < size * 2; ++i) {
            unsigned src_digit = (a >> (i * 4)) & 15u;
            unsigned dst_digit = (b >> (i * 4)) & 15u;
            int digit;

            /*
             * Nondecimal digit behavior is not yet
             * verified against original hardware.
             */
            if (src_digit > 9 || dst_digit > 9)
                return STOP_NOCPU;

            if (subtract) {
                digit = (int)dst_digit -
                        (int)src_digit - (int)carry;

                carry = digit < 0;

                if (carry)
                    digit += 10;
            } else {
                digit = (int)(src_digit +
                              dst_digit + carry);

                carry = digit >= 10;

                if (carry)
                    digit -= 10;
            }

            result |= (uint32)digit << (i * 4);
        }

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->psr &= ~(PSR_C | PSR_F);

        if (carry)
            s->psr |= PSR_C;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 6: rotate byte, word or doubleword. */
    if (prefix == 0x4e && operation == 0) {
        m[0].size = 1;
        m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                  rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        bits = size * 8;
        shift = a & (bits - 1);

        if (shift)
            result = ((b << shift) |
                      (b >> (bits - shift))) & mask_for(size);
        else
            result = b;

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }


    /*
     * Format 7: compare multiple consecutive memory elements.
     *
     * CMPMB, CMPMW, CMPMD.
     * Encoded displacement is (element count - 1) * size.
     * Maximum documented block size is 16 bytes.
     *
     * Compare in ascending address order, stopping at the
     * first unequal element. Only N, L and Z are modified.
     */
    if (prefix == 0xce && operation == 1) {
        uint32 src, dst;
        int32 length;
        unsigned count, i;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[0], &src);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[1], &dst);
        if (status != SCPE_OK)
            return status;

        status = displacement(s, read_byte, &offset, &length);
        if (status != SCPE_OK)
            return status;

        if ((size != 1 && size != 2 && size != 4) ||
            length < 0 || length >= 16)
            return STOP_NOCPU;

        /*
         * Canonical displacement is (count - 1) * size.
         * Retain previously accepted noncanonical lengths.
         */
        count = (unsigned)length / size + 1;

        for (i = 0; i < count; ++i) {
            status = read_le(read_byte, src, size, &a);
            if (status != SCPE_OK)
                return status;

            status = read_le(read_byte, dst, size, &b);
            if (status != SCPE_OK)
                return status;

            compare(s, size, a, b);

            if (a != b)
                break;

            src += size;
            dst += size;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /*
     * Format 7: move multiple consecutive memory elements.
     *
     * MOVMB, MOVMW, MOVMD.
     *
     * Unlike string instructions, MOVM restarts from the
     * beginning after an abort. No progress registers exist.
     *
     * The documented maximum block size is 16 bytes.
     * Overlapping source and destination blocks have
     * undefined architectural results.
     */
    if (prefix == 0xce && operation == 0) {
        uint32 src, dst;
        int32 length;
        unsigned count, bytes, i;
        uint8 data[16];
        t_uint64 unused;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[0], &src);
        if (status != SCPE_OK)
            return status;

        status = effective_address(s, read_byte, &m[1], &dst);
        if (status != SCPE_OK)
            return status;

        status = displacement(s, read_byte, &offset, &length);
        if (status != SCPE_OK)
            return status;

        if ((size != 1 && size != 2 && size != 4) ||
            length < 0 || length >= 16)
            return STOP_NOCPU;

        count = (unsigned)length / size + 1;
        bytes = count * size;

        /*
         * Complete all source reads before modifying the
         * destination. An unavailable source page cannot
         * leave a partially copied block.
         */
        for (i = 0; i < bytes; ++i) {
            status = read_byte((src + i) & ADDRESS_MASK,
                               &data[i]);
            if (status != SCPE_OK)
                return status;
        }

        /*
         * Validate every destination element before writing.
         * A zero read size requests write validation only.
         */
        if (!rmw_read)
            return STOP_NOCPU;

        for (i = 0; i < bytes; i += size) {
            status = rmw_read((dst + i) & ADDRESS_MASK,
                              0, size, &unused);

            if (status != SCPE_OK)
                return status;
        }

        /*
         * All source accesses and destination translations
         * have completed successfully.
         */
        for (i = 0; i < bytes; ++i) {
            status = write_byte((dst + i) & ADDRESS_MASK,
                                data[i]);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 7: EXTS, short bit-field extraction. */
    if (prefix == 0xce && operation == 3) {
        uint8 imm;
        unsigned length;
        uint32 mask;

        m[0].size = 4;
        m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        if (m[0].type == OP_IMM)
            return STOP_NOCPU;

        status = fetch(s, read_byte, &offset, &imm);
        if (status != SCPE_OK)
            return status;

        length = (imm & 31) + 1;
        mask = length == 32 ? 0xffffffffu :
                              (1u << length) - 1;

        status = operand_read(s, read_byte, &m[0], FALSE, &a);
        if (status != SCPE_OK)
            return status;

        result = (a >> (imm >> 5)) & mask;

        status = operand_write(s, read_byte, write_byte,
                               &m[1], TRUE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 7: zero-extending and sign-extending moves. */
    /* Format 7: insert a short bit field (INSS). */
    if (prefix == 0xce && operation == 2) {
        uint8 field;
        unsigned bit_offset, bit_length;
        uint32 mask;

        m[0].size = size;
        m[1].size = 4;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = fetch(s, read_byte, &offset, &field);
        if (status != SCPE_OK)
            return status;

        bit_offset = field >> 5;
        bit_length = (field & 31) + 1;

        mask = (uint32)(
            ((1ULL << bit_length) - 1ULL) << bit_offset);

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                      rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        result = (b & ~mask) | ((a << bit_offset) & mask);

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 7: integer multiplication. */
    if (prefix == 0xce && operation == 8) {
        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_rmw_read(s, read_byte,
                                  rmw_read, &m[1], &b);
        if (status != SCPE_OK)
            return status;

        result = (a * b) & mask_for(size);

        status = operand_write(s, read_byte, write_byte,
                               &m[1], FALSE, result);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }


    /*
     * Format 7: unsigned extended multiplication.
     *
     * MEIB, MEIW, MEID.
     *
     * Multiply two unsigned integers, producing a result
     * twice the operand width.
     *
     * Register destinations use an even/odd register pair.
     * Memory destinations contain the low-order half first.
     * TOS destinations require preallocated result space.
     */
    if (prefix == 0xce && operation == 9) {
        unsigned reg;
        uint32 mask, low, high, addr;
        t_uint64 product, multiplicand;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        if (m[1].type == OP_IMM)
            return STOP_NOCPU;

        if (m[1].type == OP_REG && (m[1].gen & 1))
            return STOP_NOCPU;

        mask = mask_for(size);

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        if (m[1].type == OP_REG) {
            reg = m[1].gen;
            b = s->r[reg] & mask;
        } else {
            status = effective_address(s, read_byte,
                                       &m[1], &addr);
            if (status != SCPE_OK)
                return status;

            if (!rmw_read)
                return STOP_NOCPU;

            status = rmw_read(addr, size, size * 2,
                              &multiplicand);
            if (status != SCPE_OK)
                return status;

            b = (uint32)multiplicand;
        }

        product = (t_uint64)a * (t_uint64)b;

        low = (uint32)product & mask;
        high = (uint32)(product >> (size * 8)) & mask;

        if (m[1].type == OP_REG) {
            s->r[reg] = (s->r[reg] & ~mask) | low;

            s->r[reg + 1] =
                (s->r[reg + 1] & ~mask) | high;
        } else {
            status = write_le(write_byte,
                              addr + size, size, high);
            if (status != SCPE_OK)
                return status;

            status = write_le(write_byte, addr, size, low);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /*
     * Format 7: unsigned extended division.
     *
     * Divide an extended-width dividend by a single-width
     * divisor. The lower destination half receives the
     * remainder; the upper half receives the quotient.
     */
    if (prefix == 0xce && operation == 11) {
        unsigned reg = 0;
        uint32 mask, addr = 0;
        t_uint64 dividend, quotient, remainder;

        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        if (m[1].type == OP_IMM)
            return STOP_NOCPU;

        if (m[1].type == OP_REG &&
            ((m[1].gen & 1) || m[1].gen > 6))
            return STOP_NOCPU;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        mask = mask_for(size);

        if (m[1].type == OP_REG) {
            reg = m[1].gen;

            dividend =
                ((t_uint64)(s->r[reg + 1] & mask)
                 << (size * 8)) |
                (s->r[reg] & mask);
        } else {
            status = effective_address(s, read_byte,
                                       &m[1], &addr);
            if (status != SCPE_OK)
                return status;

            if (!rmw_read)
                return STOP_NOCPU;

            status = rmw_read(addr, size * 2, size * 2,
                              &dividend);
            if (status != SCPE_OK)
                return status;
        }

        if (!a) {
            *trap_vector = 6;
            return SCPE_OK;
        }

        quotient = dividend / a;
        remainder = dividend % a;

        /*
         * Preserve the existing handling of an oversized
         * quotient until overflow behavior is audited.
         */
        if (quotient > mask)
            return STOP_NOCPU;

        if (m[1].type == OP_REG) {
            s->r[reg] =
                (s->r[reg] & ~mask) |
                ((uint32)remainder & mask);

            s->r[reg + 1] =
                (s->r[reg + 1] & ~mask) |
                ((uint32)quotient & mask);
        } else {
            status = write_le(write_byte, addr, size,
                              (uint32)remainder);
            if (status != SCPE_OK)
                return status;

            status = write_le(write_byte, addr + size,
                              size, (uint32)quotient);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    if (prefix == 0xce &&
        (((operation == 4 || operation == 5) && size == 1) ||
         ((operation == 6 || operation == 7) &&
          (size == 1 || size == 2)))) {
        m[0].size = size;
        m[1].size = operation < 6 ? 2 : 4;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        if (operation == 4 || operation == 7)
            a = size == 1 ? (uint32)(int32)(int8)a :
                            (uint32)(int32)(int16)a;

        status = operand_write(s, read_byte, write_byte,
                               &m[1], TRUE, a);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    return STOP_NOCPU;
}

/* Read a little-endian value from the processor address space. */
static t_stat module_read(NS32016_READ read_byte, uint32 address,
                          unsigned size, uint32 *result)
{
    unsigned i;
    uint8 byte;
    t_stat status;

    *result = 0;

    for (i = 0; i < size; ++i) {
        status = read_byte((address + i) & ADDRESS_MASK, &byte);
        if (status != SCPE_OK)
            return status;

        *result |= (uint32)byte << (i * 8);
    }

    return SCPE_OK;
}

/*
 * Validate the complete stack destination of a procedure
 * call before writing any part of its return frame.
 *
 * Local calls push a four-byte return address.
 *
 * External calls additionally reserve a four-byte MOD
 * slot. CXP writes two bytes of that slot; CXPD retains
 * its existing four-byte write behavior.
 */
static t_stat validate_call_stack(NS32016_STATE *s,
                                  NS32016_RMW_READ rmw_read,
                                  unsigned mod_bytes)
{
    uint32 sp = *stack_pointer(s);
    t_uint64 unused;
    t_stat status;

    if (!rmw_read)
        return STOP_NOCPU;

    if (mod_bytes != 0) {
        sp -= 4;

        status = rmw_read(sp & ADDRESS_MASK,
                          0, mod_bytes, &unused);

        if (status != SCPE_OK)
            return status;
    }

    sp -= 4;

    return rmw_read(sp & ADDRESS_MASK,
                    0, 4, &unused);
}


static t_stat execute(NS32016_STATE *s, NS32016_READ read_byte,
                      NS32016_WRITE write_byte, NS32016_VALIDATE validate,
                      NS32016_READ user_read,
                      NS32016_WRITE user_write,
                      NS32016_RMW_READ rmw_read,
                      unsigned *trap_vector,
                                  t_bool *string_progress)
{
    unsigned offset = 0;
    uint8 op, byte;
    uint16 word;
    unsigned size, operation;
    uint32 a, b, result;
    t_stat status;

    status = fetch(s, read_byte, &offset, &op);
    if (status != SCPE_OK)
        return status;

    /*
     * Floating-point instructions with CFG.F clear cause UND.
     * UNIX uses this exception to activate and restore the FPU
     * lazily when a process first executes an FP instruction.
     */
    if ((op == 0x3e || op == 0xbe) && !(s->cfg & 2u)) {
        *trap_vector = 10;
        return SCPE_OK;
    }



    /*
     * Format 1: breakpoint trap, architectural vector 8.
     *
     * Preserve the address of the BPT instruction itself.
     */
    if (op == 0xf2) {
        *trap_vector = 8;
        return SCPE_OK;
    }

    /*
     * Format 1: conditional flag trap, vector 7.
     *
     * Trap when F is set. Otherwise continue execution
     * at the following instruction.
     */
    if (op == 0xd2) {
        if (s->psr & PSR_F)
            *trap_vector = 7;
        else
            s->pc += offset;

        return SCPE_OK;
    }

    /*
     * Format 1: diagnostic instruction.
     *
     * DIA repeatedly executes at the same PC.
     * Unlike WAIT, it does not advance the PC or suspend
     * normal instruction execution.
     *
     * Interrupt arbitration remains in the CPU run loop.
     */
    if (op == 0xc2)
        return SCPE_OK;

    /* Format 1: supervisor call, architectural vector 5. */
    if (op == 0xe2) {
        *trap_vector = 5;

        /* Save the address of the SVC instruction itself.
           The original UNIX trap handler advances the PC. */
        return SCPE_OK;
    }

    if ((op & 0x0f) == 0x0a) {
        int32 disp;

        status = displacement(s, read_byte, &offset, &disp);
        if (status != SCPE_OK)
            return status;

        s->pc += condition(s->psr, op >> 4)
                 ? (uint32)disp : offset;

        return SCPE_OK;
    }

    /* Format 1: suspend execution until interrupt. */
    if (op == 0xb2) {
        s->waiting = TRUE;
        s->pc += offset;
        return SCPE_OK;
    }

    /*
     * Format 1: RETT and RETI.
     * RETI board-level end-of-interrupt cycles remain
     * provisional; the current timer source is level sensitive.
     */
    if (op == 0x42 || op == 0x52) {
        uint32 *sp = stack_pointer(s);
        uint32 return_pc, return_psr, return_mod, return_sb;
        int32 adjustment = 0;

        if (s->psr & PSR_U) {
            *trap_vector = 4;
            return SCPE_OK;
        }

        if (op == 0x42) {
            status = displacement(s, read_byte,
                                  &offset, &adjustment);
            if (status != SCPE_OK)
                return status;
        }

        status = read_le(read_byte, *sp, 4, &return_pc);
        if (status != SCPE_OK)
            return status;

        status = read_le(read_byte, *sp + 4, 2, &return_mod);
        if (status != SCPE_OK)
            return status;

        status = read_le(read_byte, *sp + 6, 2, &return_psr);
        if (status != SCPE_OK)
            return status;

        status = read_le(read_byte, return_mod, 4, &return_sb);
        if (status != SCPE_OK)
            return status;

        *sp += 8;

        s->mod = (uint16)return_mod;
        s->sb = return_sb;
        s->pc = return_pc;
        s->psr = (uint16)return_psr & PSR_MASK;

        /* RETT adjustment applies to the restored stack. */
        if (op == 0x42)
            *stack_pointer(s) += (uint32)adjustment;

        return SCPE_OK;
    }

    /* Format 1: inter-module procedure call and return. */
    if (op == 0x22 || op == 0x32) {
        OPERAND stack = { 0 };
        uint32 *sp = (s->psr & PSR_S) ? &s->sp1 : &s->sp0;
        uint32 link, desc, mod, sb, pc;
        int32 index;

        stack.type = OP_TOS;
        stack.size = 4;

        status = displacement(s, read_byte, &offset, &index);
        if (status != SCPE_OK)
            return status;

        if (op == 0x22) {
            status = module_read(read_byte, s->mod + 4, 4, &link);
            if (status != SCPE_OK)
                return status;

            status = module_read(read_byte,
                                 link + (uint32)index * 4u, 4, &desc);
            if (status != SCPE_OK)
                return status;

            mod = desc & 0xffffu;

            status = module_read(read_byte, mod, 4, &sb);
            if (status != SCPE_OK)
                return status;

            status = module_read(read_byte, mod + 8, 4, &pc);
            if (status != SCPE_OK)
                return status;

            pc += desc >> 16;

            status = validate_call_stack(s, rmw_read, 2);
            if (status != SCPE_OK)
                return status;

            /* MOD occupies a word in a four-byte stack slot. */
            *sp -= 4;

            status = write_byte(*sp & ADDRESS_MASK, (uint8)s->mod);
            if (status != SCPE_OK)
                return status;

            status = write_byte((*sp + 1) & ADDRESS_MASK,
                                (uint8)(s->mod >> 8));
            if (status != SCPE_OK)
                return status;

            status = operand_write(s, read_byte, write_byte,
                                   &stack, TRUE, s->pc + offset);
            if (status != SCPE_OK)
                return status;
        } else {
            status = operand_read(s, read_byte, &stack, TRUE, &pc);
            if (status != SCPE_OK)
                return status;

            status = module_read(read_byte, *sp, 2, &mod);
            if (status != SCPE_OK)
                return status;

            status = module_read(read_byte, mod, 4, &sb);
            if (status != SCPE_OK)
                return status;

            *sp += 4 + (uint32)index;
        }

        s->mod = (uint16)mod;
        s->sb = sb;
        s->pc = pc;
        return SCPE_OK;
    }

    /* Format 1: register save, restore and procedure frames. */
    if (op == 0x62 || op == 0x72 || op == 0x82 || op == 0x92) {
        OPERAND stack = { 0 };
        uint8 list;
        unsigned i;
        uint32 *sp = (s->psr & PSR_S) ? &s->sp1 : &s->sp0;
        uint32 new_fp = 0;
        int32 locals = 0;
        uint32 check_sp;
        t_uint64 unused;

        stack.type = OP_TOS;
        stack.size = 4;

        status = fetch(s, read_byte, &offset, &list);
        if (status != SCPE_OK)
            return status;

        if (op == 0x82) {
            status = displacement(s, read_byte, &offset, &locals);
            if (status != SCPE_OK)
                return status;
        }

        /*
         * SAVE and ENTER may perform multiple stack writes.
         * Validate every actual destination before beginning
         * the instruction's memory modifications.
         *
         * ENTER reserves local storage without accessing it.
         * Do not validate or touch the reserved area.
         */
        if (op == 0x62 || op == 0x82) {
            check_sp = *sp;

            if ((op == 0x82 || list != 0) && !rmw_read)
                return STOP_NOCPU;

            if (op == 0x82) {
                check_sp -= 4;

                status = rmw_read(check_sp & ADDRESS_MASK,
                                  0, 4, &unused);
                if (status != SCPE_OK)
                    return status;

                check_sp -= (uint32)locals;
            }

            for (i = 0; i < 8; ++i) {
                if (!(list & (1u << i)))
                    continue;

                check_sp -= 4;

                status = rmw_read(check_sp & ADDRESS_MASK,
                                  0, 4, &unused);
                if (status != SCPE_OK)
                    return status;
            }
        }

        /*
         * All SAVE/ENTER stack destinations are now valid.
         * RESTORE and EXIT need only the existing tentative
         * processor-state rollback on a failed stack read.
         */
        if (op == 0x82) {
            status = operand_write(s, read_byte, write_byte,
                                   &stack, TRUE, s->fp);
            if (status != SCPE_OK)
                return status;

            new_fp = *sp;
            *sp -= (uint32)locals;
        }

        for (i = 0; i < 8; ++i) {
            if (!(list & (1u << i)))
                continue;

            if (op == 0x62 || op == 0x82)
                status = operand_write(s, read_byte, write_byte,
                                       &stack, TRUE, s->r[i]);
            else
                status = operand_read(s, read_byte, &stack,
                                      TRUE, &s->r[7 - i]);

            if (status != SCPE_OK)
                return status;
        }

        if (op == 0x82)
            s->fp = new_fp;

        if (op == 0x92) {
            *sp = s->fp;

            status = operand_read(s, read_byte, &stack, TRUE, &s->fp);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 1: branch to subroutine and return. */
    if (op == 0x02 || op == 0x12) {
        OPERAND stack = { 0 };
        int32 disp;
        uint32 *sp = (s->psr & PSR_S) ? &s->sp1 : &s->sp0;

        stack.type = OP_TOS;
        stack.size = 4;

        status = displacement(s, read_byte, &offset, &disp);
        if (status != SCPE_OK)
            return status;

        if (op == 0x02) {
            status = validate_call_stack(s, rmw_read, 0);
            if (status != SCPE_OK)
                return status;

            status = operand_write(s, read_byte, write_byte,
                                   &stack, TRUE, s->pc + offset);
            if (status != SCPE_OK)
                return status;

            s->pc += (uint32)disp;
        } else {
            status = operand_read(s, read_byte, &stack, TRUE, &a);
            if (status != SCPE_OK)
                return status;

            *sp += (uint32)disp;
            s->pc = a;
        }

        return SCPE_OK;
    }

    if (op == 0xa2) {
        ++s->pc;
        return SCPE_OK;
    }

    if (op == 0x3e || op == 0xbe)
        return extended_instruction(s, read_byte, write_byte, validate, user_read, user_write,
                                    rmw_read, op, offset, trap_vector,
                                    string_progress);

    if (op == 0x0e || op == 0x4e || op == 0xce || op == 0x1e || op == 0xee || op == 0x6e || op == 0xae || op == 0x2e)
        return extended_instruction(s, read_byte, write_byte, validate, user_read, user_write,
                                    rmw_read, op, offset, trap_vector,
                                    string_progress);

    if ((op & 3) == 2)
        return STOP_NOCPU;

    status = fetch(s, read_byte, &offset, &byte);
    if (status != SCPE_OK)
        return status;

    word = op | ((uint16)byte << 8);
    size = (word & 3) + 1;

    /* Formats 2 and 3. */
    if ((op & 0x0f) >= 0x0c) {
        OPERAND m = { 0 };
        unsigned quick = (word >> 7) & 15;
        int32 disp;

        operation = (word >> 4) & 7;

        /* Format 2: conditional Boolean assignment. */
        if (operation == 3) {
            m.gen = word >> 11;
            m.size = size;

            status = decode_operands(s, read_byte, &offset, &m, 1);
            if (status != SCPE_OK)
                return status;

            result = condition(s->psr, quick) ? 1u : 0u;

            status = operand_write(s, read_byte, write_byte,
                                   &m, TRUE, result);
            if (status != SCPE_OK)
                return status;

            s->pc += offset;
            return SCPE_OK;
        }

        /* Format 3: BISPSR, set processor status bits. */
        if (operation == 7 && quick == 6) {
            if (size != 1 && size != 2)
                return STOP_NOCPU;

            if (size == 2 && (s->psr & PSR_U)) {
                *trap_vector = 4;
                return SCPE_OK;
            }

            m.gen = word >> 11;
            m.size = size;

            status = decode_operands(s, read_byte, &offset, &m, 1);
            if (status != SCPE_OK)
                return status;

            status = operand_read(s, read_byte, &m, TRUE, &a);
            if (status != SCPE_OK)
                return status;

            /* NS32016 implemented PSR bits. */
            s->psr |= a & mask_for(size) & 0x0fe7u;

            s->pc += offset;
            return SCPE_OK;
        }

        /* Format 3: indirect control transfers. */
        if (operation == 7 &&
            (quick == 0 || quick == 4 || quick == 12 || quick == 14)) {
            OPERAND stack = { 0 };
            uint32 destination;

            m.gen = word >> 11;
            m.size = size;

            if (quick != 14 && (size != 4 && !((quick == 4 || quick == 12) && size == 1 && getenv("S375_TEST_ADDR_SIZE") && strcmp(getenv("S375_TEST_ADDR_SIZE"), "1") == 0)))
                return STOP_NOCPU;

            status = decode_operands(s, read_byte, &offset, &m, 1);
            if (status != SCPE_OK)
                return status;

            /* CASE: signed displacement relative to instruction PC. */
            if (quick == 14) {
                int32 adjustment;

                status = operand_read(s, read_byte, &m, TRUE, &a);
                if (status != SCPE_OK)
                    return status;

                adjustment = size == 1 ? (int8)a :
                             size == 2 ? (int16)a : (int32)a;

                s->pc += (uint32)adjustment;
                return SCPE_OK;
            }

            status = effective_address(s, read_byte, &m, &destination);
            if (status != SCPE_OK)
                return status;

            stack.type = OP_TOS;
            stack.size = 4;

            /* JUMP: transfer directly to the effective address. */
            if (quick == 4) {
                s->pc = destination;
                return SCPE_OK;
            }

            /* JSR: ordinary indirect subroutine call. */
            if (quick == 12) {
                status = validate_call_stack(s, rmw_read, 0);
                if (status != SCPE_OK)
                    return status;

                status = operand_write(s, read_byte, write_byte,
                                       &stack, TRUE, s->pc + offset);
                if (status != SCPE_OK)
                    return status;

                s->pc = destination;
                return SCPE_OK;
            }

            /* CXPD: call through an external procedure descriptor. */
            {
                uint32 descriptor = 0;
                uint32 new_sb = 0;
                uint32 new_pc = 0;
                uint16 new_mod;
                unsigned i;
                uint8 data;

                for (i = 0; i < 4; ++i) {
                    status = read_byte(
                        (destination + i) & ADDRESS_MASK, &data);
                    if (status != SCPE_OK)
                        return status;
                    descriptor |= (uint32)data << (i * 8);
                }

                new_mod = (uint16)descriptor;

                for (i = 0; i < 4; ++i) {
                    status = read_byte(new_mod + i, &data);
                    if (status != SCPE_OK)
                        return status;
                    new_sb |= (uint32)data << (i * 8);

                    status = read_byte(new_mod + 8 + i, &data);
                    if (status != SCPE_OK)
                        return status;
                    new_pc |= (uint32)data << (i * 8);
                }

                status = validate_call_stack(s, rmw_read, 4);
                if (status != SCPE_OK)
                    return status;

                status = operand_write(s, read_byte, write_byte,
                                       &stack, TRUE, s->mod);
                if (status != SCPE_OK)
                    return status;

                status = operand_write(s, read_byte, write_byte,
                                       &stack, TRUE, s->pc + offset);
                if (status != SCPE_OK)
                    return status;

                s->mod = new_mod;
                s->sb = new_sb;
                s->pc = new_pc + (descriptor >> 16);

                return SCPE_OK;
            }
        }


        if (operation != 0 && operation != 1 &&
            operation != 2 && operation != 4 && operation != 5 &&
            operation != 6 && operation != 7)
            return STOP_NOCPU;

        if (operation == 7 &&
            !((quick == 4 && size == 4) || quick == 10 ||
              (quick == 2 && size <= 2)))
            return STOP_NOCPU;

        /*
         * Protected processor registers and word-sized PSR
         * modification generate ILL in user mode.
         * Check before evaluating the general operand.
         */
        if (s->psr & PSR_U) {
            if (((operation == 2 || operation == 6) &&
                 (quick == 0xd || quick == 0xe)) ||
                (operation == 7 && quick == 2 && size == 2)) {
                *trap_vector = 4;
                return SCPE_OK;
            }
        }

        m.gen = word >> 11;
        m.size = size;

        status = decode_operands(s, read_byte, &offset, &m, 1);
        if (status != SCPE_OK)
            return status;

        a = (uint32)(quick < 8 ? (int32)quick :
                     (int32)quick - 16) & mask_for(size);

        switch (operation) {
        case 0:
        case 1:
        case 4:
            if (operation == 1)
                status = operand_read(s, read_byte, &m,
                                      TRUE, &b);
            else
                status = operand_rmw_read(s, read_byte,
                                          rmw_read, &m, &b);
            if (status != SCPE_OK)
                return status;

            if (operation == 1) {
                compare(s, size, a, b);
                break;
            }

            if (operation == 4) {
                status = displacement(s, read_byte, &offset, &disp);
                if (status != SCPE_OK)
                    return status;

                result = (a + b) & mask_for(size);
            } else {
                result = arithmetic(s, size, a, b, FALSE);
            }

            status = operand_write(s, read_byte, write_byte,
                                   &m, FALSE, result);
            if (status != SCPE_OK)
                return status;

            if (operation == 4 && result) {
                s->pc += (uint32)disp;
                return SCPE_OK;
            }
            break;

        case 2:
            /* SPR: store processor register. */
            switch (quick) {
            case 0x0: a = s->psr & 0xffu; break;
            case 0x8: a = s->fp; break;
            case 0x9:
                a = (s->psr & PSR_S) ? s->sp1 : s->sp0;
                break;
            case 0xa: a = s->sb; break;
            case 0xd:
                if (s->psr & PSR_U)
                    return STOP_NOCPU;
                a = s->psr;
                break;
            case 0xe:
                if (s->psr & PSR_U)
                    return STOP_NOCPU;
                a = s->intbase;
                break;
            case 0xf: a = s->mod; break;
            default: return STOP_NOCPU;
            }

            status = operand_write(s, read_byte, write_byte,
                                   &m, TRUE, a);
            if (status != SCPE_OK)
                return status;
            break;

        case 5:
            status = operand_write(s, read_byte, write_byte,
                                   &m, TRUE, a);
            if (status != SCPE_OK)
                return status;
            break;

        case 6:
            status = operand_read(s, read_byte, &m, TRUE, &a);
            if (status != SCPE_OK)
                return status;

            status = lpr(s, quick, size, a);
            if (status != SCPE_OK)
                return status;
            break;

        case 7:
            /* BICPSRB/BICPSRW: clear processor status bits. */
            if (quick == 2) {
                if (size == 2 && (s->psr & PSR_U))
                    return STOP_NOCPU;

                status = operand_read(s, read_byte, &m, TRUE, &a);
                if (status != SCPE_OK)
                    return status;

                s->psr &= (uint16)~(a & mask_for(size));
                break;
            }

            /* Format 3: ADJSP. */
            if (quick == 10) {
                int32 adjustment;
                uint32 *sp = (s->psr & PSR_S)
                             ? &s->sp1 : &s->sp0;

                status = operand_read(s, read_byte, &m, TRUE, &a);
                if (status != SCPE_OK)
                    return status;

                adjustment = size == 1 ? (int8)a :
                             size == 2 ? (int16)a : (int32)a;

                *sp -= (uint32)adjustment;
                break;
            }

            status = effective_address(s, read_byte, &m, &a);
            if (status != SCPE_OK)
                return status;

            s->pc = a;
            return SCPE_OK;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 4: general two-operand instructions. */
    {
        OPERAND m[2] = { { 0 }, { 0 } };

        operation = (word >> 2) & 15;

        if (operation != 0 && operation != 1 &&
            operation != 2 && operation != 4 &&
            operation != 5 && operation != 6 &&
            operation != 8 && operation != 9 &&
            operation != 10 && operation != 12 &&
            operation != 13 && operation != 14)
            return STOP_NOCPU;

        m[0].gen = word >> 11;
        m[1].gen = (word >> 6) & 31;
        m[0].size = m[1].size = size;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        if (operation != 1 && m[1].type == OP_IMM)
            return STOP_NOCPU;

        /* TBIT tests a bit in a register or memory bit string. */
        if (operation == 13) {
            int32 bit_offset;
            int32 byte_offset;
            unsigned bit;
            uint8 data;

            status = operand_read(s, read_byte, &m[0], TRUE, &a);
            if (status != SCPE_OK)
                return status;

            bit_offset = size == 1 ? (int8)a :
                         size == 2 ? (int16)a : (int32)a;

            if (m[1].type == OP_REG) {
                bit = (s->r[m[1].gen] >>
                       ((uint32)bit_offset & 31)) & 1;
            } else {
                status = effective_address(s, read_byte, &m[1], &b);
                if (status != SCPE_OK)
                    return status;

                byte_offset = bit_offset / 8;
                if (bit_offset < 0 && bit_offset % 8)
                    --byte_offset;

                status = read_byte(
                    (b + (uint32)byte_offset) & ADDRESS_MASK,
                    &data);
                if (status != SCPE_OK)
                    return status;

                bit = (data >> ((uint32)bit_offset & 7)) & 1;
            }

            if (bit)
                s->psr |= PSR_F;
            else
                s->psr &= ~PSR_F;

            s->pc += offset;
            return SCPE_OK;
        }

        /* ADDR calculates an address without reading its contents. */
        if (operation == 9) {
            if (size != 4) {
                /*
                 * Experimental NS32016 compatibility investigation.
                 * Noncanonical ADDR size encodings are rejected normally.
                 * Actual silicon behavior has not yet been established.
                 */
                if (!getenv("S375_TEST_ADDR_SIZE"))
                    return STOP_NOCPU;

                m[1].size = 4;
            }

            /*
             * Experimental NS32016 compatibility:
             * the original Symmetric secondary bootstrap uses
             * ADDR with an immediate source to push a monitor
             * return address.
             *
             * Actual silicon behavior needs verification.
             */
            if (m[0].type == OP_IMM) {
                const char *compat = getenv("S375_TEST_ADDR_SIZE");

                if (!compat || strcmp(compat, "1") != 0)
                    return STOP_NOCPU;

                status = operand_read(s, read_byte, &m[0], TRUE, &a);
            } else {
                status = effective_address(s, read_byte, &m[0], &a);
            }
            if (status != SCPE_OK)
                return status;

            status = operand_write(s, read_byte, write_byte,
                                   &m[1], TRUE, a);
            if (status != SCPE_OK)
                return status;

            s->pc += offset;
            return SCPE_OK;
        }

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        if (operation == 5) {
            result = a;
        } else {
            if (operation == 1)
                status = operand_read(s, read_byte, &m[1],
                                      TRUE, &b);
            else
                status = operand_rmw_read(s, read_byte,
                                          rmw_read, &m[1], &b);
            if (status != SCPE_OK)
                return status;

            switch (operation) {
            case 0:
                result = arithmetic(s, size, a, b, FALSE);
                break;
            case 1:
                compare(s, size, a, b);
                s->pc += offset;
                return SCPE_OK;
            case 2:
                result = b & ~a;
                break;
            case 4:
            case 12:
                /* ADDC and SUBC: propagate the incoming carry. */
                {
                    uint32 mask = mask_for(size);
                    uint32 sign = 1u << (size * 8 - 1);
                    uint32 carry_in = (s->psr & PSR_C) ? 1u : 0u;
                    t_uint64 wide;

                    a &= mask;
                    b &= mask;

                    s->psr &= ~(PSR_C | PSR_F);

                    if (operation == 4) {
                        /* ADDC: destination + source + carry. */
                        wide = (t_uint64)b + a + carry_in;
                        result = (uint32)wide & mask;

                        if (wide > mask)
                            s->psr |= PSR_C;

                        if (~(a ^ b) & (b ^ result) & sign)
                            s->psr |= PSR_F;
                    } else {
                        /* SUBC: destination - source - borrow. */
                        wide = (t_uint64)a + carry_in;
                        result = (b - a - carry_in) & mask;

                        if ((t_uint64)b < wide)
                            s->psr |= PSR_C;

                        if ((a ^ b) & (b ^ result) & sign)
                            s->psr |= PSR_F;
                    }
                }
                break;

            case 6:
                result = b | a;
                break;
            case 8:
                result = arithmetic(s, size, a, b, TRUE);
                break;
            case 10:
                result = b & a;
                break;
            case 14:
                result = b ^ a;
                break;
            default:
                return STOP_NOCPU;
            }
        }

        status = operand_write(s, read_byte, write_byte,
                               &m[1], operation == 5, result);
        if (status != SCPE_OK)
            return status;
    }

    s->pc += offset;
    return SCPE_OK;
}

/*
 * External maskable interrupt entry.
 *
 * The board supplies the acknowledged interrupt vector.
 * Stack and descriptor accesses occur in supervisor mode.
 */
/*
 * Enter an interrupt or trap using a validated supervisor
 * stack frame.
 *
 * Resolve all destination translations and handler
 * descriptors before modifying the interrupt stack.
 *
 * Failed entry restores the processor context, but retains
 * the current MMU fault address and status for diagnosis.
 */
static t_stat exception_entry(NS32016_STATE *s,
                        NS32016_READ read_byte,
                        NS32016_WRITE write_byte,
                        NS32016_RMW_READ rmw_read,
                        uint8 vector, t_bool hardware)
{
    NS32016_STATE saved = *s;
    uint16 frame_psr = saved.psr;
    uint32 desc, mod, sb, pc;
    uint32 fault_msr, fault_eia;
    t_uint64 unused;
    t_stat status;

    if (hardware && !(s->psr & PSR_I))
        return SCPE_OK;

    /*
     * ABT and TRC frames clear pending trace state.
     * Other exceptions preserve it so tracing resumes
     * after their service procedures return.
     */
    if (!hardware && (vector == 2 || vector == 9))
        frame_psr &= ~PSR_P;

    /*
     * Exception memory accesses use supervisor translation
     * and the interrupt stack.
     */
    s->psr &= ~(PSR_P | PSR_S | PSR_U | PSR_T);

    if (hardware || vector == 2)
        s->psr &= ~PSR_I;

    /*
     * Validate the complete eight-byte interrupt frame
     * before writing either stack slot.
     */
    if (!rmw_read) {
        status = STOP_NOCPU;
        goto failed;
    }

    status = rmw_read((saved.sp0 - 4) & ADDRESS_MASK,
                      0, 4, &unused);
    if (status != SCPE_OK)
        goto failed;

    status = rmw_read((saved.sp0 - 8) & ADDRESS_MASK,
                      0, 4, &unused);
    if (status != SCPE_OK)
        goto failed;

    if (hardware && !(s->cfg & 1u))
        vector = 0;

    /*
     * Resolve the complete exception handler context
     * before committing any interrupt-frame writes.
     */
    status = read_le(read_byte,
                     s->intbase + 4u * vector, 4, &desc);
    if (status != SCPE_OK)
        goto failed;

    mod = desc & 0xffffu;

    status = read_le(read_byte, mod, 4, &sb);
    if (status != SCPE_OK)
        goto failed;

    status = read_le(read_byte, mod + 8, 4, &pc);
    if (status != SCPE_OK)
        goto failed;

    /*
     * All translations and descriptor reads succeeded.
     * Commit the frame and handler context.
     */
    s->sp0 = saved.sp0 - 4;

    status = write_le(write_byte, s->sp0, 4,
                      ((uint32)frame_psr << 16) | saved.mod);
    if (status != SCPE_OK)
        goto failed;

    s->sp0 = saved.sp0 - 8;

    status = write_le(write_byte, s->sp0, 4, saved.pc);
    if (status != SCPE_OK)
        goto failed;

    s->mod = (uint16)mod;
    s->sb = sb;
    s->pc = pc + (desc >> 16);
    s->waiting = FALSE;

    return SCPE_OK;

failed:
    /*
     * The memory callbacks may have recorded a new MMU
     * fault directly in the live processor state.
     * Do not discard those diagnostic registers.
     */
    fault_msr = s->msr;
    fault_eia = s->eia;

    *s = saved;

    s->msr = fault_msr;
    s->eia = fault_eia;

    return status;
}


t_stat ns32016_interrupt(NS32016_STATE *s,
                        NS32016_READ read_byte,
                        NS32016_WRITE write_byte,
                        NS32016_RMW_READ rmw_read,
                        uint8 vector)
{
    return exception_entry(s, read_byte, write_byte,
                               rmw_read, vector, TRUE);
}

t_stat ns32016_abort(NS32016_STATE *s,
                    NS32016_READ read_byte,
                    NS32016_WRITE write_byte,
                        NS32016_RMW_READ rmw_read)
{
    /* NS32016 architectural abort exception: vector 2. */
    return exception_entry(s, read_byte, write_byte,
                               rmw_read, 2, FALSE);
}

t_stat ns32016_step(NS32016_STATE *s, NS32016_READ read_byte,
                    NS32016_WRITE write_byte, NS32016_VALIDATE validate,
                    NS32016_READ user_read,
                    NS32016_WRITE user_write,
                    NS32016_RMW_READ rmw_read)
{
    NS32016_STATE next = *s;
    unsigned trap_vector = 0;
    t_bool string_progress = FALSE;
    uint16 original_psr = s->psr;
    t_stat status;

    /*
     * A pending trace is serviced before the next instruction.
     * The board has already arbitrated hardware interrupts,
     * which take priority over the trace exception.
     *
     * The live PC is now the next instruction's address.
     */
    if (s->psr & PSR_P)
        return exception_entry(s, read_byte, write_byte,
                               rmw_read, 9, FALSE);

    /*
     * At instruction start, copy T into P.
     * Instructions that modify the PSR may subsequently
     * change either bit, including RETT and RETI.
     */
    next.psr &= ~PSR_P;

    if (next.psr & PSR_T)
        next.psr |= PSR_P;

    status = execute(&next, read_byte, write_byte,
                     validate, user_read, user_write,
                     rmw_read, &trap_vector, &string_progress);

    /*
     * Synchronous exceptions retain the original instruction
     * address and register state, but preserve the pending
     * trace generated at instruction start.
     */
    if (status == SCPE_OK && trap_vector) {
        if (original_psr & PSR_T)
            s->psr |= PSR_P;

        status = exception_entry(s, read_byte, write_byte,
                               rmw_read, (uint8)trap_vector, FALSE);

        if (status != SCPE_OK)
            s->psr = original_psr;

        return status;
    }

    /*
     * Successfully completed instructions commit their
     * state, including P. A following instruction boundary
     * delivers TRC unless a higher-priority interrupt occurs.
     *
     * Ordinary aborted instructions discard their
     * tentative state.
     *
     * String instructions preserve completed-element
     * progress so RETT resumes at the uncompleted element.
     */
    if (status == SCPE_OK) {
        *s = next;
    } else if (string_progress) {
        s->r[0] = next.r[0];
        s->r[1] = next.r[1];
        s->r[2] = next.r[2];
    }

    return status;
}
