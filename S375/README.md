# Symmetric 375 Simulator

An OpenSIMH implementation of the Symmetric Computer Systems
s/375 UNIX workstation.

Part of the BitHistory.org Symmetric 375 preservation project.

## Development status

Initial CPU instruction execution and physical memory subsystem.

Implemented:
- OpenSIMH console integration.
- Eight 32-bit general-purpose registers.
- Program counter.
- Placeholder CPU reset.
- 8 MiB provisional RAM configuration.
- 8 KiB read-only monitor ROM at physical address 0x800000.
- Byte-addressable physical memory examination and deposit.
- External ROM loading with exact image-size validation.
- Nonexistent-memory handling.
- Explicit stop for unimplemented instruction execution.

Not yet implemented:
- Remaining NS32000 instruction execution and disassembly.
- Processor status and control registers.
- Remaining physical address decoding and MMU.
- Reset-time ROM mapping and hardware reset semantics.
- Interrupt controller, timers and serial console.
- WD1002 disk controller.
- SCSI and Ethernet interfaces.

## Development goals

1. Establish a working OpenSIMH simulator.
2. Implement and test NS32000 CPU execution.
3. Execute the original Symmetric monitor ROM.
4. Boot historical standalone utilities.
5. Boot recovered Symmetrix UNIX.
6. Support additional original hardware peripherals.

## Provenance and attribution

OpenSIMH baseline commit:
87eb7d5e96f9ce0ee6ac183e20160e5c486b0712

The MAME NS32000 implementation by Patrick Mackinlay,
licensed under BSD-3-Clause, is a planned reference for CPU
development. Selected instruction decoding and execution logic
has now been adapted from MAME into native C.

Third-party code will retain its original copyright notices,
license terms and source attribution.

Historical ROMs, disk images and recovered proprietary software
are maintained separately from the emulator source repository.

New S375 framework code is provided under the MIT license.
The adapted NS32016 core is licensed under BSD-3-Clause.

## Physical memory

| Address range | Implementation |
|---|---|
| 000000-7FFFFF | Provisional 8 MiB RAM aperture |
| 800000-801FFF | External monitor ROM |
| 802000-FFFFFF | Currently unimplemented |

The monitor ROM base is corroborated by recovered Symmetric
devvm.h source and original monitor disassembly.

The RAM population is provisional. Reset-time address decoding,
device aliases and controller registers remain to be investigated.

Load an externally supplied assembled monitor ROM using:

    sim> load -r /path/to/monitor.bin
    sim> examine 800000-80000f

Only raw 8192-byte ROM images are accepted. Invalid image sizes
do not replace a previously loaded ROM. Normal memory deposits
cannot modify the ROM. Simulator reset preserves RAM and ROM.

### Memory regression testing

    make s375
    python3 S375/test_memory.py

The regression test uses a generated synthetic ROM and requires
no historical firmware.

Both preserved historical monitor revisions were also tested
on 2026-12-23 by reading all 8192 bytes through the simulator
and comparing them against the original assembled ROM images.

| Monitor | Verified bytes | SHA-256 |
|---|---:|---|
| 1.9 | 8192/8192 | 5c64913c5fe8778475734e0a7060e917f79db69fe391c807edd7e129055924e7 |
| 1.11 | 8192/8192 | c32ddd6cbdbe4a65a559c555bb1d681992ef2519d2dba3f95d3a31d55a647cfa |

Both original firmware images remained unchanged.
No historical firmware is distributed in this repository.

## NS32016 processor development

Original hardware: National Semiconductor NS32016D-10,
with an external NS32082 memory management unit.

The initial CPU implementation adapts selected logic from
Patrick Mackinlay's MAME NS32000 implementation:

- Source: src/devices/cpu/ns32000/ns32000.cpp
- Upstream commit: cc6ee26353d36ed2342548d78da24f8e84e22adf
- License: BSD-3-Clause (see LICENSE.ns32016).

Implemented:
- General-purpose and processor register state.
- Single-instruction stepping.
- Instruction fetch using the physical memory interface.
- All 16 conditional branch conditions.
- Signed 7-, 14- and 30-bit displacements.
- LPR with immediate and general-register operands.
- NOP.
- Controlled stop at unsupported instructions.

Testing:

    python3 S375/test_cpu.py
    python3 S375/test_memory.py

On 2026-12-23 the first three instructions of both original
monitor ROM revisions were successfully executed:

| Register or address | Monitor 1.9 | Monitor 1.11 |
|---|---|---|
| MOD | 0010 | 0010 |
| SB | 800FF0 | 80131C |
| Branch destination | 800030 | 800030 |

Execution began at the documented high ROM address 800000.
This was an instruction-execution test, not a hardware reset
or a complete monitor boot.

Instruction timing, interrupt delivery, exception semantics,
MMU translation and reset-time ROM mapping remain incomplete.

## General operand engine

Implemented operand forms include registers, immediates, absolute
addresses, register-relative addresses, frame-relative addresses,
stack-relative addresses, static-base-relative addresses,
PC-relative addresses, memory-indirect operands, external linkage,
scaled indexing and top-of-stack transfers.

Additional instructions: MOV, MOVQ, ADD, ADDQ, SUB, CMP, CMPQ,
ACB, BIC, OR and JUMP.

The operand engine separates instruction immediates from
little-endian memory data and preserves unaffected register bits
during byte and word writes.

Regression testing:

    python3 S375/test_operands.py

Monitor 1.11 now reaches its first diagnostic hardware access
at address 800030. CPU accesses to the confirmed IPL register
at FFFE00 and the inferred early alias at 7FFE00 deliberately
stop until hardware decoding is implemented.

The CPU preserves its register state on failed instructions.
Memory writes that fail partway through a transfer are not yet
transactional. Bus-cycle behavior and hardware exception
semantics remain incomplete.

### Initial power-on diagnostics

Implemented and regression-tested:

- Provisional reset-time ROM overlay and transition to normal memory mapping.
- IPL diagnostic display register.
- NS32016 SETCFG, MOVZBD, MOVZWD and rotation instructions.
- Preservation of underlying RAM during ROM overlay.
- Execution of original Monitor 1.11 RAM sizing and stack initialization.
- Successful progression through IPL diagnostic stages 01, 02 and 03.

Original firmware currently stops at address 0x800104,
at an unimplemented MOVMD instruction.

The reset overlay remains a provisional hardware model.
Complete POST, MMU operation and serial console initialization
have not yet been implemented.

### Firmware execution and subroutine support

Implemented MOVM, SPR, BSR, RET and ADDR instructions,
with dedicated regression tests.

Enabled SIMH execution breakpoints.

Monitor 1.11 now successfully executes its initial POST,
copies its module table into RAM, selects the cold-start
path, and enters console initialization at 0x80122B.

Peripheral emulation is the next development milestone.

### First original firmware console output

Monitor 1.11 successfully executes its startup routines,
initializes the emulated console, transmits its original
monitor banner, and advances the IPL diagnostic display to 4.

This milestone includes:

- NS32016 EXTS, ADJSP and TBIT instructions.
- Preliminary SCN2681A polled serial output.
- Minimal AM7990 LANCE register-selection and CSR3 support.
- Regression tests verifying original ROM output and IPL 4.

The peripheral models remain preliminary. Serial input,
timer timing, interrupts, Ethernet packet processing,
disk controllers and complete MMU operation remain outstanding.

### Original floppy bootstrap

Implemented preliminary read-only WD1010-compatible floppy
support through SIMH device WD3.

Supported geometry:

- 80 cylinders, two heads.
- Five 1024-byte sectors per track.
- 819200-byte raw sector images.

Verified that the original Monitor 1.11 firmware reads the
complete original boot sector through the emulated controller.

All 1024 transferred bytes were independently compared against
the reconstructed rescue floppy. The source image remained
unchanged.

Execution successfully transferred to address zero and began
executing the original bootstrap instructions.

Current limitations include single-sector reads, no writes,
no complete hard disk model, and temporary debugger-assisted
selection of floppy drive 3.

### Original UNIX secondary bootstrap

On December 23, 2026, the simulator reproduced the original
boot messages observed on Jeremiah Bogner's physical
Symmetric 375 the previous day:

    loading /boot
    7784+1908+29890

    Boot: /vmunix
    151552+22528+63588

The original Monitor 1.11 ROM and reconstructed rescue floppy
were used without modification.

This demonstrates execution of both original bootstrap stages
and reproduction of the UNIX kernel loading values. Complete
kernel payload verification, kernel entry and initialization
remain outstanding.

The development configuration currently depends on provisional
legacy peripheral address aliases, debugger-assisted selection
of floppy drive 3, and experimental noncanonical ADDR handling.
These require further hardware verification.

### Original UNIX kernel initialization

The unmodified Monitor 1.11 ROM and original rescue floppy
successfully load and execute the RELEASE 4 SYMMETRIX kernel.

Verified milestones include:

- Original 4.2BSD UNIX #461 kernel banner.
- NS32082 two-level virtual memory translation.
- Memory sizing matching the original physical machine.
- WD disk and SCSI controller discovery.
- Swap initialization message.
- Secondary DUART clock initialization.
- Initial NS32081 floating-point conversion.
- Execution reaching the UNIX idle WAIT instruction.

Clock timing, SCSI transfers, floating-point support and
MMU exception delivery remain incomplete.
