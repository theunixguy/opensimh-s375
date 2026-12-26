/* SPDX-License-Identifier: BSD-3-Clause */
/* Copyright (c) Patrick Mackinlay */
/* Copyright (c) 2026 Garrett S. Meiers */
/* See LICENSE.ns32016. */

#ifndef NS32016_CORE_H
#define NS32016_CORE_H

#include "sim_defs.h"

typedef struct {
    uint32 pc;
    uint32 r[8];
    uint32 f[8];
    uint32 fsr;
    uint32 sb;
    uint32 fp;
    uint32 sp0;
    uint32 sp1;
    uint32 intbase;
    uint16 psr;
    uint16 mod;
    uint32 cfg;
    uint32 msr;
    uint32 eia;
    uint32 ptb[2];
    uint32 bpr[2];
    uint32 bcnt;
    uint32 waiting;
} NS32016_STATE;

typedef t_stat (*NS32016_READ)(t_addr, uint8 *);

typedef t_stat (*NS32016_WRITE)(t_addr, uint8);
typedef t_stat (*NS32016_VALIDATE)(uint32, t_bool, t_bool *);
typedef t_stat (*NS32016_RMW_READ)(t_addr, unsigned,
                                     unsigned, t_uint64 *);

t_stat ns32016_abort(NS32016_STATE *s,
                    NS32016_READ read_byte,
                    NS32016_WRITE write_byte,
                        NS32016_RMW_READ rmw_read);

t_stat ns32016_interrupt(NS32016_STATE *s,
                        NS32016_READ read_byte,
                        NS32016_WRITE write_byte,
                        NS32016_RMW_READ rmw_read,
                        uint8 vector);

t_stat ns32016_step(NS32016_STATE *s, NS32016_READ read_byte,
                    NS32016_WRITE write_byte, NS32016_VALIDATE validate,
                    NS32016_READ user_read,
                    NS32016_WRITE user_write,
                    NS32016_RMW_READ rmw_read);

#endif
