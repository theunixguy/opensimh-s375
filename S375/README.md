# Symmetric 375 Simulator

An OpenSIMH implementation of the Symmetric Computer Systems
s/375 UNIX workstation.

Part of the BitHistory.org Symmetric 375 preservation project.

## Development status

Initial simulator framework only.

Implemented:
- OpenSIMH console integration.
- Eight 32-bit general-purpose registers.
- Program counter.
- Placeholder CPU reset.
- Explicit stop for unimplemented instruction execution.

Not yet implemented:
- NS32000 instruction execution and disassembly.
- Processor status and control registers.
- Physical memory map and MMU.
- ROM loading and hardware reset semantics.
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
development. No MAME source code has been incorporated into
this initial framework.

Third-party code will retain its original copyright notices,
license terms and source attribution.

Historical ROMs, disk images and recovered proprietary software
are maintained separately from the emulator source repository.

New S375 framework code is provided under the MIT license.
