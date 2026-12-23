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


typedef enum {
    OP_REG, OP_IMM, OP_MEM, OP_REL, OP_EXT, OP_TOS
} OPERAND_TYPE;

typedef struct {
    unsigned gen;
    unsigned size;
    OPERAND_TYPE type;
    uint32 base;
    uint32 disp;
    uint32 imm;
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



static t_stat extended_instruction(NS32016_STATE *s,
                                  NS32016_READ read_byte,
                                  NS32016_WRITE write_byte,
                                  uint8 prefix, unsigned offset)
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
    operation = (word >> 2) & 15;
    size = (word & 3) + 1;

    /* Format 14: external NS32082 MMU register access.
     *
     * Initially support MSR access with translation disabled.
     * Other MMU functions must not silently succeed.
     */
    if (prefix == 0x1e) {
        unsigned mmureg = (word >> 7) & 15;

        if ((s->psr & PSR_U) || !(s->cfg & 4) ||
            size != 4 || mmureg != 0xa)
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

            /* Only the currently supported disabled-MMU states. */
            if (a & ~2u)
                return STOP_NOCPU;

            s->msr = a;
        } else {
            status = operand_write(s, read_byte, write_byte,
                                   &m[0], TRUE, s->msr);
            if (status != SCPE_OK)
                return status;
        }

        s->pc += offset;
        return SCPE_OK;
    }

    /* Format 5: SETCFG, NS32016 configuration register. */
    if (prefix == 0x0e) {
        if (operation != 2 || (s->psr & PSR_U))
            return STOP_NOCPU;

        s->cfg = (word >> 7) & 15;
        s->pc += offset;
        return SCPE_OK;
    }

    if (size == 3)
        return STOP_NOCPU;

    m[0].gen = word >> 11;
    m[1].gen = (word >> 6) & 31;

    /* Format 6: arithmetic shift. */
    if (prefix == 0x4e && operation == 1) {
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

        status = operand_read(s, read_byte, &m[1], FALSE, &b);
        if (status != SCPE_OK)
            return status;

        count = (int8)a;
        bits = size * 8;
        mask = mask_for(size);
        b &= mask;

        negative = (b & (1u << (bits - 1))) != 0;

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

        status = operand_read(s, read_byte, &m[1], FALSE, &b);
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

    /* Format 7: move multiple consecutive memory elements. */
    if (prefix == 0xce && operation == 0) {
        uint32 src, dst;
        int32 length;
        unsigned count, i, j;
        uint8 data[4];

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

        if (length < 0)
            return STOP_NOCPU;

        count = (uint32)length / size + 1;

        for (i = 0; i < count; ++i) {
            for (j = 0; j < size; ++j) {
                status = read_byte((src + j) & ADDRESS_MASK,
                                   &data[j]);
                if (status != SCPE_OK)
                    return status;
            }

            for (j = 0; j < size; ++j) {
                status = write_byte((dst + j) & ADDRESS_MASK,
                                    data[j]);
                if (status != SCPE_OK)
                    return status;
            }

            src += size;
            dst += size;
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

    /* Format 7: MOVZBD and MOVZWD. */
    if (prefix == 0xce && operation == 6 &&
        (size == 1 || size == 2)) {
        m[0].size = size;
        m[1].size = 4;

        status = decode_operands(s, read_byte, &offset, m, 2);
        if (status != SCPE_OK)
            return status;

        status = operand_read(s, read_byte, &m[0], TRUE, &a);
        if (status != SCPE_OK)
            return status;

        status = operand_write(s, read_byte, write_byte,
                               &m[1], TRUE, a);
        if (status != SCPE_OK)
            return status;

        s->pc += offset;
        return SCPE_OK;
    }

    return STOP_NOCPU;
}

static t_stat execute(NS32016_STATE *s, NS32016_READ read_byte,
                      NS32016_WRITE write_byte)
{
    unsigned offset = 0;
    uint8 op, byte;
    uint16 word;
    unsigned size, operation;
    uint32 a, b, result;
    t_stat status;

    if (s->psr & PSR_T)
        return STOP_NOCPU;

    status = fetch(s, read_byte, &offset, &op);
    if (status != SCPE_OK)
        return status;

    if ((op & 0x0f) == 0x0a) {
        int32 disp;

        status = displacement(s, read_byte, &offset, &disp);
        if (status != SCPE_OK)
            return status;

        s->pc += condition(s->psr, op >> 4)
                 ? (uint32)disp : offset;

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

    if (op == 0x0e || op == 0x4e || op == 0xce || op == 0x1e)
        return extended_instruction(s, read_byte, write_byte,
                                    op, offset);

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

        if (operation != 0 && operation != 1 &&
            operation != 2 && operation != 4 && operation != 5 &&
            operation != 6 && operation != 7)
            return STOP_NOCPU;

        if (operation == 7 &&
            !((quick == 4 && size == 4) || quick == 10))
            return STOP_NOCPU;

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
            status = operand_read(s, read_byte, &m,
                                  operation == 1, &b);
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
            operation != 2 && operation != 5 &&
            operation != 6 && operation != 8 &&
            operation != 9 && operation != 13)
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
            if (size != 4)
                return STOP_NOCPU;

            status = effective_address(s, read_byte, &m[0], &a);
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
            status = operand_read(s, read_byte, &m[1],
                                  operation == 1, &b);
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
            case 6:
                result = b | a;
                break;
            case 8:
                result = arithmetic(s, size, a, b, TRUE);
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

t_stat ns32016_step(NS32016_STATE *s, NS32016_READ read_byte,
                    NS32016_WRITE write_byte)
{
    NS32016_STATE next = *s;
    t_stat status = execute(&next, read_byte, write_byte);

    if (status == SCPE_OK)
        *s = next;

    return status;
}
