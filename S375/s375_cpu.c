/* SPDX-License-Identifier: MIT */
/* Symmetric 375 simulator: initial CPU framework */

#include "s375_defs.h"
#include "ns32016_core.h"
#include "s375_io.h"
#include "s375_en.h"

static NS32016_STATE cpu;
static uint32 cpu_bootmap;
static uint8 cpu_ipl;
static t_bool cpu_softnet_pending;
static t_bool cpu_softnet_legacy;

static t_bool cpu_mmu_fault_pending;
static unsigned cpu_mmu_fault_count;

static t_stat cpu_reset(DEVICE *dptr);
static t_stat cpu_boot(int32 unit, DEVICE *dptr);

UNIT cpu_unit = {
    UDATA(NULL, UNIT_FIX | UNIT_BINK, S375_RAM_SIZE)
};

static t_stat cpu_examine(t_value *value, t_addr addr,
                          UNIT *uptr, int32 sw)
{
    uint8 byte;
    t_stat status = s375_read_byte(addr, &byte);

    if (status == SCPE_OK)
        *value = byte;

    return status;
}

static t_stat cpu_deposit(t_value value, t_addr addr,
                          UNIT *uptr, int32 sw)
{
    if (value > 0xff)
        return SCPE_ARG;

    return s375_write_byte(addr, (uint8)value);
}

REG cpu_reg[] = {
    { HRDATAD(PC, cpu.pc, 32, "Program counter") },
    { HRDATAD(WAITING, cpu.waiting, 1, "CPU waiting for interrupt") },
    { HRDATAD(R0, cpu.r[0], 32, "General-purpose register 0") },
    { HRDATAD(R1, cpu.r[1], 32, "General-purpose register 1") },
    { HRDATAD(R2, cpu.r[2], 32, "General-purpose register 2") },
    { HRDATAD(R3, cpu.r[3], 32, "General-purpose register 3") },
    { HRDATAD(R4, cpu.r[4], 32, "General-purpose register 4") },
    { HRDATAD(R5, cpu.r[5], 32, "General-purpose register 5") },
    { HRDATAD(R6, cpu.r[6], 32, "General-purpose register 6") },
    { HRDATAD(R7, cpu.r[7], 32, "General-purpose register 7") },
    { HRDATAD(F0, cpu.f[0], 32, "Floating-point register 0") },
    { HRDATAD(F1, cpu.f[1], 32, "Floating-point register 1") },
    { HRDATAD(F2, cpu.f[2], 32, "Floating-point register 2") },
    { HRDATAD(F3, cpu.f[3], 32, "Floating-point register 3") },
    { HRDATAD(F4, cpu.f[4], 32, "Floating-point register 4") },
    { HRDATAD(F5, cpu.f[5], 32, "Floating-point register 5") },
    { HRDATAD(F6, cpu.f[6], 32, "Floating-point register 6") },
    { HRDATAD(F7, cpu.f[7], 32, "Floating-point register 7") },
    { HRDATAD(FSR, cpu.fsr, 16, "Floating-point status register") },
    { HRDATAD(SB, cpu.sb, 32, "Static base") },
    { HRDATAD(FP, cpu.fp, 32, "Frame pointer") },
    { HRDATAD(SP0, cpu.sp0, 32, "Interrupt stack pointer") },
    { HRDATAD(SP1, cpu.sp1, 32, "User stack pointer") },
    { HRDATAD(INTBASE, cpu.intbase, 32, "Interrupt base") },
    { HRDATAD(PSR, cpu.psr, 16, "Processor status") },
    { HRDATAD(MOD, cpu.mod, 16, "Module register") },
    { HRDATAD(CFG, cpu.cfg, 32, "Configuration register") },
    { HRDATAD(MSR, cpu.msr, 32, "MMU status register") },
    { HRDATAD(EIA, cpu.eia, 32, "MMU exception address") },
    { HRDATAD(BPR0, cpu.bpr[0], 32, "MMU breakpoint register 0") },
    { HRDATAD(BPR1, cpu.bpr[1], 32, "MMU breakpoint register 1") },
    { HRDATAD(BCNT, cpu.bcnt, 24, "MMU breakpoint counter") },
    { HRDATAD(PTB0, cpu.ptb[0], 32, "MMU page table base 0") },
    { HRDATAD(PTB1, cpu.ptb[1], 32, "MMU page table base 1") },
    { HRDATAD(BOOTMAP, cpu_bootmap, 1, "Provisional boot ROM overlay") },
    { HRDATAD(IPL, cpu_ipl, 8, "Hardware diagnostic display") },
    { NULL }
};

DEVICE cpu_dev = {
    .name = "CPU",
    .units = &cpu_unit,
    .registers = cpu_reg,
    .numunits = 1,
    .aradix = 16,
    .awidth = 24,
    .aincr = 1,
    .dradix = 16,
    .dwidth = 8,
    .examine = cpu_examine,
    .deposit = cpu_deposit,
    .reset = cpu_reset,
    .boot = cpu_boot
};

static t_stat cpu_reset(DEVICE *dptr)
{
    sim_brk_types = sim_brk_dflt = SWMASK('E');
    memset(&cpu, 0, sizeof(cpu));
    cpu_bootmap = 0;
    cpu_ipl = 0;
    cpu_softnet_pending = FALSE;
    cpu_softnet_legacy =
        getenv("S375_LEGACY_SOFTNET") != NULL &&
        strcmp(getenv("S375_LEGACY_SOFTNET"), "1") == 0;

    cpu_mmu_fault_pending = FALSE;
    cpu_mmu_fault_count = 0;
    s375_io_reset();
    return SCPE_OK;
}


static t_stat cpu_boot(int32 unit, DEVICE *dptr)
{
    uint8 byte;
    t_stat status;

    if (unit != 0)
        return SCPE_ARG;

    status = s375_read_byte(S375_ROM_BASE, &byte);
    if (status != SCPE_OK)
        return status;

    cpu_reset(dptr);
    cpu_bootmap = 1;

    return SCPE_OK;
}


/*
 * Historical software network interrupt controller.
 *
 * July 1986 kernel:
 *   Bit 3 requests a software interrupt.
 *   Bit 0 masks software interrupts.
 *
 * June 1987 kernel:
 *   Write 0x09 to request.
 *   Write 0x08 to acknowledge.
 *   Normal priority writes preserve the request latch.
 *
 * Later-kernel command semantics are derived from the
 * original _setsoftnet and vnet machine instructions.
 */
static t_bool softnet_irq_pending(void)
{
    if (cpu_softnet_legacy)
        return (cpu_ipl & 0x09u) == 0x08u;

    return cpu_softnet_pending &&
           ((cpu_ipl & 7u) == 0);
}

static t_stat cpu_phys_read(t_addr addr, uint8 *value)
{
    /*
     * Interrupt vector status register.
     * The 1986 kernel's PSR_CRUSH workaround reads this
     * register and interprets 0x1f as no active interrupt.
     *
     * Use the current interrupt arbitration model without
     * acknowledging or clearing any pending interrupts.
     */
    if (addr == 0xfffe00u) {
        unsigned priority = cpu_ipl & 7u;

        *value = 0x1f;

        if (priority < 6 && s375_clock_irq_pending())
            *value = 0x11;
        else if (priority < 5 && s375_en_irq_pending())
            *value = 0x12;
        else if (priority < 4 && s375_wd_irq_pending())
            *value = 0x13;
        else if (priority < 3 && s375_console_rx_irq_pending())
            *value = 0x16;
        else if (priority < 2 && s375_console_tx_irq_pending())
            *value = 0x17;
        /* Deferred BSD network interrupt. */
        else if (softnet_irq_pending())
            *value = 0x15;

        return SCPE_OK;
    }

    if (addr == 0x7ffe00u)
        return STOP_HW;

    if (cpu_bootmap && addr < S375_ROM_SIZE)
        return s375_read_byte(S375_ROM_BASE + addr, value);

    if (s375_io_mapped(addr))
        return s375_io_read(addr, value);

    return s375_read_byte(addr, value);
}

static t_stat cpu_phys_write(t_addr addr, uint8 value)
{

    /*
     * The later interrupt controller uses separate
     * set/reset commands for the software interrupt latch.
     * These commands do not change the hardware IPL.
     */
    if (!cpu_bootmap && !cpu_softnet_legacy &&
        addr == 0xfffe00u &&
        (value == 0x08u || value == 0x09u)) {
        cpu_softnet_pending = (value & 1u) != 0;
        return SCPE_OK;
    }

    if (addr == 0x7ffe00u && !cpu_bootmap)
        return STOP_HW;

    if (addr == 0xfffe00u ||
        (cpu_bootmap && addr == 0x7ffe00u)) {
        if (cpu_ipl == value)
            return SCPE_OK;

        if (cpu_ipl == value)
            return SCPE_OK;

        cpu_ipl = value;

        /*
         * During UNIX operation this register changes frequently
         * as the kernel raises and lowers interrupt priority.
         * Keep the register updated without disrupting the console.
         */
        if (cpu.msr & 0x00020000u)
            return SCPE_OK;

        if (getenv("S375_QUIET"))
            return SCPE_OK;

        return sim_messagef(SCPE_OK,
                            "S375 IPL display: %02X\n", value);
    }

    if (cpu_bootmap && addr < S375_ROM_SIZE)
        return SCPE_RO;

    if (s375_io_mapped(addr))
        return s375_io_write(addr, value);

    return s375_write_byte(addr, value);
}

/*
 * NS32082 uncached two-level page-table walker.
 *
 * Reference: Patrick Mackinlay's BSD-3-Clause NS32082
 * implementation and the original NSC/Symmetric MMU definitions.
 *
 * CPU memory accesses are virtual; page-table accesses are physical.
 */

#define MMU_TU       0x00010000u
#define MMU_TS       0x00020000u
#define MMU_DS       0x00040000u
#define MMU_AO       0x00080000u

#define MMU_PTE_V    0x00000001u
#define MMU_PTE_PL   0x00000006u
#define MMU_PTE_R    0x00000008u
#define MMU_PTE_M    0x00000010u

static t_stat mmu_read_pte(t_addr address, uint32 *pte)
{
    unsigned i;
    uint8 byte;
    t_stat status;

    *pte = 0;

    for (i = 0; i < 4; ++i) {
        status = s375_read_byte(address + i, &byte);
        if (status != SCPE_OK)
            return status;

        *pte |= (uint32)byte << (i * 8);
    }

    return SCPE_OK;
}

static t_stat mmu_fault(uint32 va, t_bool user_space,
                        t_bool write, uint32 reason)
{
    cpu.eia = va | (user_space ? 0x80000000u : 0);

    cpu.msr &= ~0x00001d39u;
    cpu.msr |= 1u | reason | (write ? 0 : 0x100u);

    cpu_mmu_fault_pending = TRUE;

    if (cpu_mmu_fault_count++ <
        (getenv("S375_TRACE_ABORT") ? 128u : 16u) &&
        (!getenv("S375_QUIET") || getenv("S375_TRACE_ABORT")))
        sim_messagef(SCPE_OK,
            "MMU abort: VA=%06X MSR=%08X EIA=%08X PC=%08X\n",
            va, cpu.msr, cpu.eia, cpu.pc);

    /*
     * Unwind the faulting instruction to sim_instr().
     * Register changes are rolled back by ns32016_step().
     */
    return STOP_NOCPU;
}

static t_stat mmu_translate_access(t_addr address, t_bool write,
                            t_bool user, t_addr *physical,
                            t_bool *denied)
{
    uint32 va = (uint32)address & 0x00ffffffu;
    t_bool user_space;
    uint32 access, ptb, pte1, pte2, reason;
    t_addr pte1_address, pte2_address;
    t_stat status;

    *physical = va;

    if (denied)
        *denied = FALSE;

    if (!(cpu.msr & (user ? MMU_TU : MMU_TS)))
        return SCPE_OK;

    user_space = user && (cpu.msr & MMU_DS);

    if (user && !(cpu.msr & MMU_AO))
        access = write ? 6 : 4;
    else
        access = write ? 2 : 0;

    ptb = cpu.ptb[user_space ? 1 : 0];

    /* First-level table: 256 entries spanning 16 MB. */
    pte1_address = ((ptb & 0x80000000u) >> 7) |
                   (ptb & 0x00fffc00u) |
                   ((va & 0x00ff0000u) >> 14);

    status = mmu_read_pte(pte1_address, &pte1);
    if (status != SCPE_OK)
        return status;

    reason = 0;

    if (!(pte1 & MMU_PTE_V))
        reason |= 0x10u;

    if (access > (pte1 & MMU_PTE_PL))
        reason |= 0x08u;

    if (reason) {
        if (denied && (pte1 & MMU_PTE_V)) {
            *denied = TRUE;
            return SCPE_OK;
        }

        return mmu_fault(va, user_space, write, reason);
    }

    if (!(pte1 & MMU_PTE_R)) {
        status = s375_write_byte(pte1_address,
                                (uint8)(pte1 | MMU_PTE_R));
        if (status != SCPE_OK)
            return status;
    }

    /* Second-level table: 128 entries spanning 64 KB. */
    pte2_address = ((pte1 & 0x80000000u) >> 7) |
                   (pte1 & 0x00fffe00u) |
                   ((va & 0x0000fe00u) >> 7);

    status = mmu_read_pte(pte2_address, &pte2);
    if (status != SCPE_OK)
        return status;

    reason = 0;

    if (!(pte2 & MMU_PTE_V))
        reason |= 0x20u;

    if (access > (pte2 & MMU_PTE_PL))
        reason |= 0x08u;

    if (reason) {
        /* Reference NS32082 validation semantics. */
        if (denied) {
            *denied = (pte2 & MMU_PTE_V) != 0;
            return SCPE_OK;
        }

        return mmu_fault(va, user_space, write, reason);
    }

    if (!(pte2 & MMU_PTE_R) ||
        (write && !(pte2 & MMU_PTE_M))) {

        status = s375_write_byte(pte2_address,
            (uint8)(pte2 | MMU_PTE_R |
                    (write ? MMU_PTE_M : 0)));

        if (status != SCPE_OK)
            return status;
    }

    *physical = ((pte2 & 0x80000000u) >> 7) |
                (pte2 & 0x00fffe00u) |
                (va & 0x1ffu);

    return SCPE_OK;
}

static t_stat mmu_translate(t_addr address, t_bool write,
                            t_addr *physical)
{
    return mmu_translate_access(address, write,
                    (cpu.psr & 0x0100u) != 0, physical, NULL);
}

static t_stat cpu_mmu_validate(uint32 address, t_bool write,
                              t_bool *denied)
{
    t_addr physical;

    return mmu_translate_access(address, write, TRUE,
                                &physical, denied);
}

static t_stat cpu_bus_read(t_addr addr, uint8 *value)
{
    t_addr physical;
    t_stat status = mmu_translate(addr, FALSE, &physical);

    if (status != SCPE_OK)
        return status;

    status = cpu_phys_read(physical, value);

    if (status != SCPE_OK)
        sim_messagef(status,
            "Bus read failed: VA=%08X PA=%08X PC=%08X\n",
            (uint32)addr, (uint32)physical, cpu.pc);

    return status;
}

/*
 * Read the destination of a read-modify-write instruction.
 *
 * Check write access across the complete operand before
 * reading any bytes. An MMU protection fault must occur
 * before the instruction can modify its destination.
 */
static t_stat cpu_rmw_read(t_addr addr,
                           unsigned read_size,
                           unsigned write_size,
                           t_uint64 *value)
{
    t_addr physical[8];
    t_stat status;
    unsigned i;
    uint8 byte;

    if ((read_size != 0 && read_size != 1 &&
         read_size != 2 && read_size != 4 &&
         read_size != 8) ||
        (write_size != 1 && write_size != 2 &&
         write_size != 4 && write_size != 8) ||
        read_size > write_size)
        return STOP_NOCPU;

    /*
     * Validate write permissions for the entire destination,
     * including any portion that is not read by the CPU.
     */
    for (i = 0; i < write_size; ++i) {
        status = mmu_translate(
            (addr + i) & 0x00ffffffu,
            TRUE, &physical[i]);

        if (status != SCPE_OK)
            return status;
    }

    *value = 0;

    /*
     * Read only the bytes needed by the instruction.
     */
    for (i = 0; i < read_size; ++i) {
        status = cpu_phys_read(physical[i], &byte);

        if (status != SCPE_OK)
            return status;

        *value |= (t_uint64)byte << (8 * i);
    }

    return SCPE_OK;
}

static t_stat cpu_bus_write(t_addr addr, uint8 value)
{
    t_addr physical;
    t_stat status = mmu_translate(addr, TRUE, &physical);

    if (status != SCPE_OK)
        return status;

    status = cpu_phys_write(physical, value);

    if (status != SCPE_OK)
        sim_messagef(status,
            "Bus write failed: VA=%08X PA=%08X PC=%08X data=%02X\n",
            (uint32)addr, (uint32)physical, cpu.pc, value);

    return status;
}

static t_stat cpu_user_read(t_addr addr, uint8 *value)
{
    t_addr physical;
    t_stat status = mmu_translate_access(
        addr, FALSE, TRUE, &physical, NULL);

    if (status != SCPE_OK)
        return status;

    return cpu_phys_read(physical, value);
}

static t_stat cpu_user_write(t_addr addr, uint8 value)
{
    t_addr physical;
    t_stat status = mmu_translate_access(
        addr, TRUE, TRUE, &physical, NULL);

    if (status != SCPE_OK)
        return status;

    return cpu_phys_write(physical, value);
}

t_stat sim_instr(void)
{
    t_stat status;
    struct {
        uint32 pc, sp0, sp1, fp, msr;
        uint16 psr, mod;
        unsigned ipl;
    } history[64];

    unsigned history_index = 0;
    unsigned history_count = 0;
    t_bool trace_abort = getenv("S375_TRACE_ABORT") != NULL;

    for (;;) {
        if (sim_interval <= 0) {
            status = sim_process_event();
            if (status != SCPE_OK)
                return status;
        }

        if (sim_brk_summ && sim_brk_test(cpu.pc, SWMASK('E')))
            return STOP_IBKPT;

        /*
         * The Symmetric timer is wired to interrupt vector 1.
         * Hardware vectors occupy entries 16 through 31.
         */
        /*
         * Clock interrupts execute at priority 6.
         * The RELEASE 4 handler re-enables CPU interrupts
         * while its hardware priority remains raised.
         * Do not allow the clock to interrupt itself.
         */
        status = s375_console_poll();
        if (status != SCPE_OK)
            return status;

        if (cpu.psr & 0x0800u) {
            uint8 vector = 0;
            unsigned priority = cpu_ipl & 7u;

            if (priority < 6 && s375_clock_irq_pending())
                vector = 0x11;
            else if (priority < 5 && s375_en_irq_pending())
                vector = 0x12;
            else if (priority < 4 && s375_wd_irq_pending())
                vector = 0x13;
            /*
             * RELEASE 4 receive handler raises hardware IPL
             * to 3 before re-enabling CPU interrupts.
             */
            else if (priority < 3 &&
                     s375_console_rx_irq_pending())
                vector = 0x16;
            /*
             * RELEASE 4's serial transmitter handler raises
             * hardware IPL to 2 before enabling interrupts.
             * Prevent recursive transmitter interrupt entry.
             */
            else if (priority < 2 &&
                     s375_console_tx_irq_pending())
                vector = 0x17;
            /* Deferred BSD network interrupt. */
            else if (softnet_irq_pending())
                vector = 0x15;

            if (vector) {
                status = ns32016_interrupt(&cpu,
                            cpu_bus_read, cpu_bus_write, cpu_rmw_read,
                            vector);

                if (status != SCPE_OK)
                    return status;

                --sim_interval;
                continue;
            }
        }

        /* Continue advancing device time while CPU is idle. */
        if (cpu.waiting) {
            s375_clock_tick();
            --sim_interval;
            continue;
        }

        if (trace_abort) {
            unsigned i = history_index++ & 63;

            history[i].pc = cpu.pc;
            history[i].sp0 = cpu.sp0;
            history[i].sp1 = cpu.sp1;
            history[i].fp = cpu.fp;
            history[i].msr = cpu.msr;
            history[i].psr = cpu.psr;
            history[i].mod = cpu.mod;
            history[i].ipl = cpu_ipl & 7;

            if (history_count < 64)
                ++history_count;
        }

        cpu_mmu_fault_pending = FALSE;

        status = ns32016_step(&cpu, cpu_bus_read, cpu_bus_write,
                             cpu_mmu_validate, cpu_user_read,
                             cpu_user_write, cpu_rmw_read);

        if (status != SCPE_OK) {
            if (!cpu_mmu_fault_pending) {
                if (status == STOP_NOCPU) {
                    t_addr physical;
                    uint32 saved_msr = cpu.msr;
                    uint32 saved_eia = cpu.eia;
                    unsigned i;
                    uint8 byte;

                    if (mmu_translate(cpu.pc, FALSE,
                                      &physical) == SCPE_OK) {
                        printf("Unsupported instruction: "
                               "VA=%08X PA=%08X PSR=%04X bytes:",
                               cpu.pc, (uint32)physical,
                               cpu.psr);

                        for (i = 0; i < 8 &&
                             ((cpu.pc & 0x3ffu) + i) < 0x400u;
                             ++i) {

                            if (cpu_phys_read(physical + i,
                                              &byte) != SCPE_OK)
                                break;

                            printf(" %02X", byte);
                        }

                        printf("\n");
                    }

                    cpu.msr = saved_msr;
                    cpu.eia = saved_eia;
                    cpu_mmu_fault_pending = FALSE;
                }

                return status;
            }

            /*
             * Deliver the original faulting PC and preserved
             * MMU fault registers to the kernel's abort handler.
             */
            cpu_mmu_fault_pending = FALSE;

            status = ns32016_abort(&cpu,
                                   cpu_bus_read, cpu_bus_write, cpu_rmw_read);

            if (status != SCPE_OK) {
                if (trace_abort) {
                    unsigned j;

                    printf("\nLast %u instructions before abort failure:\n",
                           history_count);

                    for (j = 0; j < history_count; ++j) {
                        unsigned i =
                            (history_index - history_count + j) & 63;

                        printf("PC=%08X SP0=%08X SP1=%08X "
                               "FP=%08X PSR=%04X MOD=%04X "
                               "IPL=%u MSR=%08X\n",
                               history[i].pc,
                               history[i].sp0,
                               history[i].sp1,
                               history[i].fp,
                               history[i].psr,
                               history[i].mod,
                               history[i].ipl,
                               history[i].msr);
                    }

                    printf("Final EIA=%08X MSR=%08X\n",
                           cpu.eia, cpu.msr);
                }

                return sim_messagef(status,
                    "Fault during MMU abort entry\n");
            }
        }

        /*
         * Provisional board model: release the reset overlay
         * when execution transfers into the high monitor ROM.
         */
        if (cpu_bootmap &&
            cpu.pc >= S375_ROM_BASE &&
            cpu.pc < S375_ROM_BASE + S375_ROM_SIZE)
            cpu_bootmap = 0;

        s375_clock_tick();
        --sim_interval;
    }
}
